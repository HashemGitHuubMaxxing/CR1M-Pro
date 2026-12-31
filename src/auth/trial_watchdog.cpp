// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/trial.hpp"
#include "cr1m/aob.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/pacer.hpp"
#include "cr1m/patcher.hpp"
#include "cr1m/util.hpp"
#include "cr1m/win_runtime.hpp"
#include <mmsystem.h>
#include <algorithm>
#include <atomic>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace cr1m {

namespace {

CRITICAL_SECTION gCtrlCs{};
CRITICAL_SECTION gHttpCs{};
bool             gCtrlCsInit = false;
ModSessionState* gWatchSess  = nullptr;
AuthSession*     gWatchAuth  = nullptr;
AuthProof*       gWatchProof = nullptr;
volatile bool    gWatchActive = false;
volatile bool    gPendingRevertOnClose = false;
uint64_t         gWatchStartMs = 0;
LARGE_INTEGER    gWatchStartQpc{};
uint64_t         gWatchQpcFreq = 1;
uint64_t         gWatchStartWall = 0;

PersistentHttpsClient gWatchHttp;
std::atomic<bool>     gCtrlAbortRequested{ false };
std::atomic<uint64_t> gWatchServerFloorUsed{ 0 };

std::atomic<bool>     gBgSyncInFlight{ false };
std::atomic<bool>     gBgSyncHasResult{ false };
std::atomic<bool>     gBgSyncOk{ false };
std::atomic<bool>     gBgSyncExpired{ false };
std::atomic<uint64_t> gBgSyncUsed{ 0 };

// Paid online seat watchdog emergency & background heartbeat state
ModSessionState* gPaidSess = nullptr;
AuthSession*     gPaidAuth = nullptr;
AuthProof*       gPaidProof = nullptr;
volatile bool    gPaidWatchActive = false;

std::atomic<bool>     gPaidHbInFlight{ false };
std::atomic<bool>     gPaidHbHasResult{ false };
std::atomic<uint64_t> gPaidHbGen{ 0 };
CRITICAL_SECTION      gPaidHbResCs{};
OnlineLeaseResponse   gPaidHbResult{};
std::optional<AuthProof> gPaidHbProof;
bool                  gPaidHbWasResync = false;
uint64_t              gPaidHbResultGen = 0;

struct BgPaidHbPayload {
    InstallIdentity identity;
    std::string     licenseKey;
    std::string     sessionId;
    std::string     nonce;
    bool            resyncStart = false;
    uint64_t        gen = 0;
};

DWORD WINAPI BgPaidHeartbeatThreadProc(LPVOID param) {
    auto* payload = static_cast<BgPaidHbPayload*>(param);
    if (payload) {
        OnlineLeaseResponse resp{};
        std::optional<AuthProof> newProof;
        bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
        PersistentHttpsClient* cli = lockedHttp ? &gWatchHttp : nullptr;
        if (payload->resyncStart) {
            StartOnlineSession(payload->identity, payload->licenseKey, resp, newProof, cli);
        } else {
            resp = HeartbeatOnlineSession(payload->identity, payload->licenseKey,
                                          payload->sessionId, payload->nonce, newProof,
                                          cli, 3000, 4000);
        }
        if (lockedHttp) LeaveCriticalSection(&gHttpCs);

        if (payload->gen == gPaidHbGen.load(std::memory_order_acquire)) {
            if (gCtrlCsInit) EnterCriticalSection(&gPaidHbResCs);
            bool publish = (payload->gen == gPaidHbGen.load(std::memory_order_acquire));
            if (publish) {
                gPaidHbResult = std::move(resp);
                gPaidHbProof = std::move(newProof);
                gPaidHbWasResync = payload->resyncStart;
                gPaidHbResultGen = payload->gen;
            }
            if (gCtrlCsInit) LeaveCriticalSection(&gPaidHbResCs);
            delete payload;
            // Clear in-flight BEFORE exposing result so tick() can immediately trigger a 409 resync without racing.
            gPaidHbInFlight.store(false, std::memory_order_release);
            if (publish) {
                gPaidHbHasResult.store(true, std::memory_order_release);
            }
            return 0;
        }
        delete payload;
    }
    gPaidHbInFlight.store(false, std::memory_order_release);
    return 0;
}

bool TriggerAsyncPaidHeartbeat(const InstallIdentity& identity,
                               const std::string& licenseKey,
                               const std::string& sessionId,
                               const std::string& nonce,
                               bool resyncStart,
                               uint64_t gen) {
    bool expected = false;
    if (!gPaidHbInFlight.compare_exchange_strong(expected, true)) return false;
    auto* payload = new BgPaidHbPayload{ identity, licenseKey, sessionId, nonce, resyncStart, gen };
    HANDLE ht = CreateThread(NULL, 0, BgPaidHeartbeatThreadProc, payload, 0, NULL);
    if (ht) {
        CloseHandle(ht);
        return true;
    }
    delete payload;
    gPaidHbInFlight.store(false, std::memory_order_release);
    return false;
}

void RefreshCaveForPaidLive(const ModSessionState& sess, uint32_t targetFps, uint64_t qpcFreq) {
    if (!sess.hProc || WaitForSingleObject(sess.hProc, 0) != WAIT_TIMEOUT) return;
    if (sess.caveBase) {
        LARGE_INTEGER nowQpc{};
        QueryPerformanceCounter(&nowQpc);
        uint64_t leaseQpc = static_cast<uint64_t>(nowQpc.QuadPart) + 25ULL * qpcFreq;
        uint32_t zeroExp = 0u;
        uint64_t ticks = (targetFps > 0 && qpcFreq > 0) ? ComputePacerTicksPerFrame(qpcFreq, targetFps) : 0ULL;
        uint64_t spinMargin = (targetFps > 0 && qpcFreq > 0) ? ComputeAdaptiveSpinMarginTicks(qpcFreq, targetFps) : 0ULL;
        uint32_t zeroSnap = 0u; // 0.0f
        SIZE_T bw = 0;
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x50), &leaseQpc, 8, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x1C), &zeroExp, 4, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x04), &targetFps, 4, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x08), &ticks, 8, &bw);
        if (spinMargin > 0) {
            WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x10), &spinMargin, 8, &bw);
        }
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x80), &zeroSnap, 4, &bw);
    }
    if (sess.fpsLimRva) {
        SIZE_T bw = 0;
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.baseAddr + sess.fpsLimRva), &targetFps, 4, &bw);
    }
}

struct BgTrialSyncPayload {
    HwidBundle  hb;
    std::string sessionId;
    uint64_t    usedSeconds = 0;
};

DWORD WINAPI BgTrialSyncThreadProc(LPVOID param) {
    auto* payload = static_cast<BgTrialSyncPayload*>(param);
    if (payload) {
        ServerTrialStatus st{};
        bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
        if (lockedHttp) {
            st = SyncServerTrialUsageEx(payload->hb, payload->sessionId, payload->usedSeconds,
                                        false, &gWatchHttp, 2000, 2500);
            LeaveCriticalSection(&gHttpCs);
        } else {
            st = SyncServerTrialUsageEx(payload->hb, payload->sessionId, payload->usedSeconds,
                                        false, nullptr, 2000, 2500);
        }
        gBgSyncOk.store(st.networkOk, std::memory_order_relaxed);
        gBgSyncUsed.store(st.usedSeconds, std::memory_order_relaxed);
        gBgSyncExpired.store(st.expired, std::memory_order_relaxed);
        delete payload;
        gBgSyncInFlight.store(false, std::memory_order_release);
        gBgSyncHasResult.store(true, std::memory_order_release);
        return 0;
    }
    gBgSyncInFlight.store(false, std::memory_order_release);
    return 0;
}

void TriggerAsyncTrialSync(const HwidBundle& hb, const std::string& sessionId, uint64_t usedSeconds) {
    bool expected = false;
    if (!gBgSyncInFlight.compare_exchange_strong(expected, true)) return;
    auto* payload = new BgTrialSyncPayload{ hb, sessionId, usedSeconds };
    HANDLE ht = CreateThread(NULL, 0, BgTrialSyncThreadProc, payload, 0, NULL);
    if (ht) {
        CloseHandle(ht);
    } else {
        delete payload;
        gBgSyncInFlight.store(false, std::memory_order_release);
    }
}

} // namespace

PersistentHttpsClient& GetWatchdogHttpClient() {
    return gWatchHttp;
}

void InitWatchdogCtrlLock() {
    if (!gCtrlCsInit) {
        InitializeCriticalSection(&gCtrlCs);
        InitializeCriticalSection(&gHttpCs);
        InitializeCriticalSection(&gPaidHbResCs);
        gCtrlCsInit = true;
    }
}

void ArmTrialCloseRevert(ModSessionState* sess, AuthSession* auth, AuthProof* proof) {
    if (gCtrlCsInit) EnterCriticalSection(&gCtrlCs);
    gWatchSess = sess;
    gWatchAuth = auth;
    gWatchProof = proof;
    gPendingRevertOnClose = (sess != nullptr);
    if (gCtrlCsInit) LeaveCriticalSection(&gCtrlCs);
}

void DisarmTrialCloseRevert() {
    if (gCtrlCsInit) EnterCriticalSection(&gCtrlCs);
    gPendingRevertOnClose = false;
    if (!gWatchActive) {
        gWatchSess = nullptr;
        gWatchAuth = nullptr;
        gWatchProof = nullptr;
    }
    if (gCtrlCsInit) LeaveCriticalSection(&gCtrlCs);
}

void EmergencyRevertActiveTrialOnExit() {
    InitWatchdogCtrlLock();
    EnterCriticalSection(&gCtrlCs);
    if (gWatchActive && gWatchSess && gWatchAuth) {
        uint64_t tickElapsed = (GetTickCount64() - gWatchStartMs) / 1000ULL;
        LARGE_INTEGER nowQpc{};
        QueryPerformanceCounter(&nowQpc);
        uint64_t qpcElapsed = (gWatchQpcFreq > 0 && nowQpc.QuadPart >= gWatchStartQpc.QuadPart)
            ? (static_cast<uint64_t>(nowQpc.QuadPart - gWatchStartQpc.QuadPart) / gWatchQpcFreq)
            : 0ULL;
        uint64_t curWall = GetUnixUtcSeconds();
        uint64_t wallElapsed = (gWatchStartWall > 0 && curWall >= gWatchStartWall) ? (curWall - gWatchStartWall) : 0ULL;
        uint64_t elapsed = std::max<uint64_t>(std::max<uint64_t>(tickElapsed, qpcElapsed), wallElapsed);
        uint64_t floorUsed = gWatchServerFloorUsed.load(std::memory_order_relaxed);
        uint64_t finalUsed = std::min<uint64_t>(TRIAL_BUDGET_SECONDS,
                                                std::max<uint64_t>(gWatchAuth->trialUsedSec + elapsed, floorUsed));

        SaveLocalTrialUsedSeconds(gWatchAuth->trialKeyId, finalUsed);
        if (gWatchProof) gWatchProof->revoke();
        RevertModEffects(*gWatchSess, true);

        bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
        if (lockedHttp) {
            SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, finalUsed,
                                   true, &gWatchHttp, 600, 700);
            gWatchHttp.close();
            LeaveCriticalSection(&gHttpCs);
        } else {
            SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, finalUsed,
                                   true, nullptr, 600, 700);
        }

        gWatchActive = false;
        gPendingRevertOnClose = false;
        gWatchSess = nullptr;
        gWatchAuth = nullptr;
        gWatchProof = nullptr;
    } else if (gPendingRevertOnClose && gWatchSess) {
        if (gWatchProof) gWatchProof->revoke();
        RevertModEffects(*gWatchSess, true);
        if (gWatchAuth && !gWatchAuth->trialSessionId.empty()) {
            bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
            if (lockedHttp) {
                SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, gWatchAuth->trialUsedSec,
                                       true, &gWatchHttp, 600, 700);
                gWatchHttp.close();
                LeaveCriticalSection(&gHttpCs);
            } else {
                SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, gWatchAuth->trialUsedSec,
                                       true, nullptr, 600, 700);
            }
        }
        gPendingRevertOnClose = false;
        gWatchSess = nullptr;
        gWatchAuth = nullptr;
        gWatchProof = nullptr;
    } else if (gPaidWatchActive && gPaidSess && gPaidAuth) {
        if (gPaidProof) gPaidProof->revoke();
        RevertModEffects(*gPaidSess, true);
        if (!gPaidAuth->paidSessionId.empty() && !gPaidAuth->paidNextNonce.empty()) {
            bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
            if (lockedHttp) {
                EndOnlineSession(gPaidAuth->identity, gPaidAuth->licenseKey,
                                 gPaidAuth->paidSessionId, gPaidAuth->paidNextNonce,
                                 &gWatchHttp, 600, 700);
                gWatchHttp.close();
                LeaveCriticalSection(&gHttpCs);
            } else {
                EndOnlineSession(gPaidAuth->identity, gPaidAuth->licenseKey,
                                 gPaidAuth->paidSessionId, gPaidAuth->paidNextNonce,
                                 nullptr, 600, 700);
            }
            gPaidAuth->paidSessionId.clear();
            gPaidAuth->paidNextNonce.clear();
        }
        gPaidWatchActive = false;
    gPaidHbGen.fetch_add(1, std::memory_order_acq_rel);
    gPaidHbHasResult.store(false, std::memory_order_release);
        gPaidSess = nullptr;
        gPaidAuth = nullptr;
        gPaidProof = nullptr;
    }
    LeaveCriticalSection(&gCtrlCs);
    ReleaseHighResTimerPeriod();
}

uint64_t ComputePaidCaveLeaseQpc(uint64_t nowQpc, uint64_t qpcFreq, uint64_t localLeaseDeadlineQpc) {
    if (qpcFreq == 0) qpcFreq = 1;
    if (nowQpc >= localLeaseDeadlineQpc) return localLeaseDeadlineQpc;
    uint64_t step = nowQpc + 25ULL * qpcFreq;
    return (step < localLeaseDeadlineQpc) ? step : localLeaseDeadlineQpc;
}

void ApplyPaidLeaseHeartbeatSuccess(PaidLeaseDeadlineState& st, uint64_t nowQpc, uint64_t ttlSec) {
    if (st.qpcFreq == 0) st.qpcFreq = 1;
    uint64_t safeTtl = (ttlSec >= 30ULL && ttlSec <= 900ULL) ? ttlSec : 360ULL;
    st.lastServerOkQpc = nowQpc;
    st.localLeaseDeadlineQpc = nowQpc + safeTtl * st.qpcFreq;
    st.consecutiveFailCount = 0;
}

void ApplyPaidLeaseServerOutageGrace(PaidLeaseDeadlineState& st, uint64_t nowQpc,
                                     uint64_t graceStepSec, uint64_t maxOutageCapSec) {
    if (st.qpcFreq == 0) st.qpcFreq = 1;
    uint64_t capQpc = st.lastServerOkQpc + maxOutageCapSec * st.qpcFreq;
    uint64_t candidate = nowQpc + graceStepSec * st.qpcFreq;
    if (candidate > capQpc) candidate = capQpc;
    if (candidate > st.localLeaseDeadlineQpc) {
        st.localLeaseDeadlineQpc = candidate;
    }
}

uint64_t ComputePaidLeaseRetryDelaySec(uint32_t consecutiveFailCount) {
    if (consecutiveFailCount <= 1u) return 15ULL;
    if (consecutiveFailCount == 2u) return 30ULL;
    return 60ULL;
}

void PaidLeaseWatchdogController::start(AuthSession* auth, ModSessionState* sess,
                                        AuthProof* proof, uint32_t targetFps) {
    InitWatchdogCtrlLock();
    stopAndRevert(true, false);
    if (!auth || !sess || !proof) return;

    LARGE_INTEGER qf{}, qn{};
    QueryPerformanceFrequency(&qf);
    QueryPerformanceCounter(&qn);
    uint64_t freq = (qf.QuadPart > 0) ? static_cast<uint64_t>(qf.QuadPart) : 1ULL;
    uint64_t nowQpc = static_cast<uint64_t>(qn.QuadPart);

    uint64_t ttl = (auth->paidLeaseTtlSec >= 30ULL && auth->paidLeaseTtlSec <= 900ULL)
        ? auth->paidLeaseTtlSec : 360ULL;
    heartbeatIntervalSec_ = (auth->paidHeartbeatSec >= 15ULL && auth->paidHeartbeatSec <= 300ULL)
        ? auth->paidHeartbeatSec : 120ULL;

    deadline_ = PaidLeaseDeadlineState{};
    deadline_.qpcFreq = freq;
    ApplyPaidLeaseHeartbeatSuccess(deadline_, nowQpc, ttl);
    nextHeartbeatQpc_ = nowQpc + heartbeatIntervalSec_ * freq;
    lastCaveRenewQpc_ = 0;
    triedNonceResync_ = false;
    auth_ = auth;
    sess_ = sess;
    proof_ = proof;
    targetFps_ = targetFps;
    active_ = true;

    EnterCriticalSection(&gCtrlCs);
    gPaidHbGen.fetch_add(1, std::memory_order_acq_rel);
    gPaidSess = sess_;
    gPaidAuth = auth_;
    gPaidProof = proof_;
    gPaidHbHasResult.store(false, std::memory_order_release);
    gPaidWatchActive = true;
    LeaveCriticalSection(&gCtrlCs);

    renewCaveLeaseNow();
}

void PaidLeaseWatchdogController::renewCaveLeaseNow() {
    if (!active_ || !sess_ || !sess_->hProc || !sess_->caveBase) return;
    if (WaitForSingleObject(sess_->hProc, 0) != WAIT_TIMEOUT) return;
    LARGE_INTEGER qn{};
    QueryPerformanceCounter(&qn);
    uint64_t nowQpc = static_cast<uint64_t>(qn.QuadPart);
    uint64_t caveLeaseQpc = ComputePaidCaveLeaseQpc(nowQpc, deadline_.qpcFreq, deadline_.localLeaseDeadlineQpc);
    SIZE_T bw = 0;
    WriteProcessMemory(sess_->hProc, reinterpret_cast<LPVOID>(sess_->caveBase + 0x50), &caveLeaseQpc, 8, &bw);
    lastCaveRenewQpc_ = nowQpc;
}

PaidLeaseTickResult PaidLeaseWatchdogController::tick() {
    PaidLeaseTickResult res{};
    if (!active_ || !auth_ || !sess_) return res;
    if (!sess_->hProc || WaitForSingleObject(sess_->hProc, 0) != WAIT_TIMEOUT) {
        res.gameExited = true;
        return res;
    }

    LARGE_INTEGER qn{};
    QueryPerformanceCounter(&qn);
    uint64_t nowQpc = static_cast<uint64_t>(qn.QuadPart);

    // 1. Consume completed async heartbeat / resync response (generation-checked!)
    const uint64_t curGen = gPaidHbGen.load(std::memory_order_acquire);
    if (gPaidHbHasResult.exchange(false, std::memory_order_acquire)) {
        OnlineLeaseResponse hb{};
        std::optional<AuthProof> newProof;
        bool wasResync = false;
        uint64_t resGen = 0;
        EnterCriticalSection(&gPaidHbResCs);
        hb = std::move(gPaidHbResult);
        newProof = std::move(gPaidHbProof);
        wasResync = gPaidHbWasResync;
        resGen = gPaidHbResultGen;
        LeaveCriticalSection(&gPaidHbResCs);

        bool staleResult = (resGen != curGen) ||
                           (!wasResync && !hb.sessionId.empty() && hb.sessionId != auth_->paidSessionId);
        if (!staleResult) {
            if (hb.signatureVerified && hb.verdict == "active" && newProof) {
                EnterCriticalSection(&gCtrlCs);
                if (proof_) *proof_ = std::move(*newProof);
                if (!hb.sessionId.empty()) auth_->paidSessionId = hb.sessionId;
                if (!hb.nextNonce.empty()) auth_->paidNextNonce = hb.nextNonce;
                auth_->paidSeatEpoch = hb.seatEpoch;
                LeaveCriticalSection(&gCtrlCs);
                if (hb.heartbeatSec >= 15ULL && hb.heartbeatSec <= 300ULL) {
                    heartbeatIntervalSec_ = hb.heartbeatSec;
                }
                ApplyPaidLeaseHeartbeatSuccess(deadline_, nowQpc, hb.ttlSec);
                nextHeartbeatQpc_ = nowQpc + heartbeatIntervalSec_ * deadline_.qpcFreq;
                triedNonceResync_ = false;
                renewCaveLeaseNow();
            } else if (hb.signatureVerified && hb.verdict == "seat_superseded") {
                res.superseded = true;
                res.retryAfterSec = hb.retryAfterSec;
                return res;
            } else if (hb.signatureVerified && hb.verdict == "revoked") {
                res.revoked = true;
                return res;
            } else if (wasResync && hb.httpCode == 403 && hb.errorCode == "SWITCH_COOLDOWN") {
                res.superseded = true;
                res.retryAfterSec = hb.retryAfterSec;
                return res;
            } else if (wasResync && hb.httpCode == 403 && hb.errorCode == "TRANSFERS_LOCKED") {
                res.transfersLocked = true;
                return res;
            } else if (!wasResync && hb.httpCode == 409 && !triedNonceResync_) {
                // Single clean re-sync via /api/session/start if a rare double-retry desynchronized the nonce
                if (TriggerAsyncPaidHeartbeat(auth_->identity, auth_->licenseKey, "", "", true, curGen)) {
                    triedNonceResync_ = true;
                    nextHeartbeatQpc_ = nowQpc + 30ULL * deadline_.qpcFreq;
                }
            } else {
                // Network drop or HTTP 5xx outage: keep playing within local deadline (+ bounded 5xx grace <= 15m)
                ++deadline_.consecutiveFailCount;
                if (hb.httpCode >= 500 && hb.httpCode < 600) {
                    ApplyPaidLeaseServerOutageGrace(deadline_, nowQpc, 180ULL, 900ULL);
                }
                uint64_t retrySec = ComputePaidLeaseRetryDelaySec(deadline_.consecutiveFailCount);
                nextHeartbeatQpc_ = nowQpc + retrySec * deadline_.qpcFreq;
            }
        }
    }

    // 2. Check monotonic QPC lease expiration (6m normal / 15m hard max during server 5xx)
    if (nowQpc >= deadline_.localLeaseDeadlineQpc) {
        res.offlineExpired = true;
        return res;
    }

    // 3. Feed caveBase + 0x50 every ~5s
    if (sess_->caveBase && (lastCaveRenewQpc_ == 0 || nowQpc >= lastCaveRenewQpc_ + 5ULL * deadline_.qpcFreq)) {
        renewCaveLeaseNow();
    }

    // 4. Fire async warm-TLS heartbeat when scheduled
    if (nowQpc >= nextHeartbeatQpc_ && !auth_->paidSessionId.empty() && !auth_->paidNextNonce.empty()) {
        if (TriggerAsyncPaidHeartbeat(auth_->identity, auth_->licenseKey,
                                      auth_->paidSessionId, auth_->paidNextNonce, false, curGen)) {
            nextHeartbeatQpc_ = nowQpc + 30ULL * deadline_.qpcFreq;
        }
    }

    return res;
}

void PaidLeaseWatchdogController::stopAndRevert(bool fastShutdown, bool sendEndSession) {
    if (!active_) return;
    InitWatchdogCtrlLock();
    EnterCriticalSection(&gCtrlCs);
    if (!active_) {
        LeaveCriticalSection(&gCtrlCs);
        return;
    }

    gPaidWatchActive = false;
    gPaidHbGen.fetch_add(1, std::memory_order_acq_rel);
    gPaidHbHasResult.store(false, std::memory_order_release);
    if (sess_ && sess_->hProc && WaitForSingleObject(sess_->hProc, 0) == WAIT_TIMEOUT) {
        RevertModEffects(*sess_, fastShutdown);
    }
    if (auth_) {
        if (sendEndSession && !auth_->paidSessionId.empty() && !auth_->paidNextNonce.empty()) {
            DWORD connMs = fastShutdown ? 600u : 1000u;
            DWORD rwMs = fastShutdown ? 700u : 1200u;
            bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
            if (lockedHttp) {
                EndOnlineSession(auth_->identity, auth_->licenseKey,
                                 auth_->paidSessionId, auth_->paidNextNonce,
                                 &gWatchHttp, connMs, rwMs);
                gWatchHttp.close();
                LeaveCriticalSection(&gHttpCs);
            } else {
                EndOnlineSession(auth_->identity, auth_->licenseKey,
                                 auth_->paidSessionId, auth_->paidNextNonce,
                                 nullptr, connMs, rwMs);
            }
        }
        // Always clear terminated session tokens so subsequent cleanup never sends a doomed /end
        // after seat_superseded, revoked, or offline expiry.
        auth_->paidSessionId.clear();
        auth_->paidNextNonce.clear();
    }

    gPaidSess = nullptr;
    gPaidAuth = nullptr;
    gPaidProof = nullptr;
    active_ = false;
    auth_ = nullptr;
    sess_ = nullptr;
    proof_ = nullptr;
    LeaveCriticalSection(&gCtrlCs);
}

void TrialWatchdogController::start(AuthSession* auth, ModSessionState* sess, AuthProof* proof, uint32_t targetFps) {
    InitWatchdogCtrlLock();
    stopAndRevert(true, false);
    if (!auth || !sess || !proof) return;

    LARGE_INTEGER leaseQf{};
    QueryPerformanceFrequency(&leaseQf);
    qpcFreq_ = (leaseQf.QuadPart > 0) ? static_cast<uint64_t>(leaseQf.QuadPart) : 1ULL;
    QueryPerformanceCounter(&startQpc_);
    startWall_ = GetUnixUtcSeconds();
    startMs_ = GetTickCount64();
    lastServerOkMs_ = startMs_;
    serverFloorUsed_ = auth->trialUsedSec;
    lastLocalSaveElapsed_ = 0;
    nextServerSyncElapsed_ = 15ULL;
    lastLeaseElapsed_ = 0;
    lastUsedSec_ = auth->trialUsedSec;
    lastRemSec_ = (auth->trialUsedSec >= TRIAL_BUDGET_SECONDS) ? 0ULL : (TRIAL_BUDGET_SECONDS - auth->trialUsedSec);
    auth_ = auth;
    sess_ = sess;
    proof_ = proof;
    targetFps_ = targetFps;
    active_ = true;

    EnterCriticalSection(&gCtrlCs);
    gWatchSess = sess_;
    gWatchAuth = auth_;
    gWatchProof = proof_;
    gWatchStartMs = startMs_;
    gWatchStartQpc = startQpc_;
    gWatchQpcFreq = qpcFreq_;
    gWatchStartWall = startWall_;
    gWatchServerFloorUsed.store(serverFloorUsed_, std::memory_order_relaxed);
    gBgSyncHasResult.store(false, std::memory_order_relaxed);
    gWatchActive = true;
    gPendingRevertOnClose = false;
    LeaveCriticalSection(&gCtrlCs);
}

void TrialWatchdogController::renewLeaseNow() {
    if (!active_ || !sess_ || !sess_->hProc || !sess_->caveBase) return;
    if (WaitForSingleObject(sess_->hProc, 0) != WAIT_TIMEOUT) return;
    uint64_t rem = lastRemSec_;
    LARGE_INTEGER leaseQn{};
    QueryPerformanceCounter(&leaseQn);
    uint64_t leaseSec = std::min<uint64_t>(12ULL, rem + 1ULL);
    uint64_t leaseQpc = static_cast<uint64_t>(leaseQn.QuadPart) + leaseSec * qpcFreq_;
    SIZE_T bw = 0;
    WriteProcessMemory(sess_->hProc, reinterpret_cast<LPVOID>(sess_->caveBase + 0x50), &leaseQpc, 8, &bw);
}

TrialTickResult TrialWatchdogController::tick() {
    TrialTickResult res{};
    if (!active_ || !auth_ || !sess_) {
        res.remainingSec = lastRemSec_;
        res.usedSec = lastUsedSec_;
        return res;
    }
    if (!sess_->hProc || WaitForSingleObject(sess_->hProc, 0) != WAIT_TIMEOUT) {
        res.gameExited = true;
        res.remainingSec = lastRemSec_;
        res.usedSec = lastUsedSec_;
        return res;
    }

    uint64_t nowMs = GetTickCount64();
    uint64_t tickElapsed = (nowMs >= startMs_) ? ((nowMs - startMs_) / 1000ULL) : 0ULL;
    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    uint64_t qpcElapsed = (nowQpc.QuadPart >= startQpc_.QuadPart)
        ? (static_cast<uint64_t>(nowQpc.QuadPart - startQpc_.QuadPart) / qpcFreq_)
        : 0ULL;
    uint64_t curWall = GetUnixUtcSeconds();
    uint64_t wallElapsed = (curWall >= startWall_) ? (curWall - startWall_) : 0ULL;
    uint64_t elapsed = std::max<uint64_t>(std::max<uint64_t>(tickElapsed, qpcElapsed), wallElapsed);

    if (gBgSyncHasResult.exchange(false, std::memory_order_acquire)) {
        if (gBgSyncOk.load(std::memory_order_relaxed)) {
            lastServerOkMs_ = nowMs;
            uint64_t srvUsed = gBgSyncUsed.load(std::memory_order_relaxed);
            if (srvUsed > serverFloorUsed_) {
                serverFloorUsed_ = srvUsed;
                gWatchServerFloorUsed.store(serverFloorUsed_, std::memory_order_relaxed);
            }
            if (gBgSyncExpired.load(std::memory_order_relaxed) || serverFloorUsed_ >= TRIAL_BUDGET_SECONDS) {
                lastUsedSec_ = TRIAL_BUDGET_SECONDS;
                lastRemSec_ = 0;
                res.expired = true;
                res.usedSec = lastUsedSec_;
                res.remainingSec = 0;
                return res;
            }
        } else {
            nextServerSyncElapsed_ = std::min<uint64_t>(nextServerSyncElapsed_, elapsed + 30ULL);
        }
    }

    if (nowMs >= lastServerOkMs_ && (nowMs - lastServerOkMs_) >= 180000ULL) {
        res.offlinePaused = true;
        res.usedSec = lastUsedSec_;
        res.remainingSec = lastRemSec_;
        return res;
    }

    uint64_t usedNow = std::max<uint64_t>(auth_->trialUsedSec + elapsed, serverFloorUsed_);
    if (usedNow >= TRIAL_BUDGET_SECONDS) {
        lastUsedSec_ = TRIAL_BUDGET_SECONDS;
        lastRemSec_ = 0;
        res.expired = true;
        res.usedSec = lastUsedSec_;
        res.remainingSec = 0;
        return res;
    }

    lastUsedSec_ = usedNow;
    lastRemSec_ = TRIAL_BUDGET_SECONDS - usedNow;
    auth_->trialRemainingSec = lastRemSec_;

    if (sess_->caveBase && (elapsed >= lastLeaseElapsed_ + 1ULL || lastRemSec_ <= 12ULL)) {
        lastLeaseElapsed_ = elapsed;
        renewLeaseNow();
    }

    if (elapsed >= lastLocalSaveElapsed_ + 5ULL) {
        lastLocalSaveElapsed_ = elapsed;
        SaveLocalTrialUsedSeconds(auth_->trialKeyId, usedNow);
    }
    if (elapsed >= nextServerSyncElapsed_) {
        nextServerSyncElapsed_ = elapsed + 45ULL;
        TriggerAsyncTrialSync(auth_->hb, auth_->trialSessionId, usedNow);
    }

    res.usedSec = lastUsedSec_;
    res.remainingSec = lastRemSec_;
    return res;
}

bool TrialWatchdogController::upgradeLiveAfterActivation(const std::string& activeKey, AuthProof newProof,
                                                         const OnlineLeaseResponse* liveLease) {
    if (!active_ || !auth_ || !sess_ || !proof_) return false;

    EnterCriticalSection(&gCtrlCs);
    gWatchActive = false;
    gPendingRevertOnClose = false;
    gWatchSess = nullptr;
    gWatchAuth = nullptr;
    gWatchProof = nullptr;
    LeaveCriticalSection(&gCtrlCs);

    // Keep caveBase + 0x50 armed with a fresh 25s paid lease window (fed by PaidLeaseWatchdogController)
    RefreshCaveForPaidLive(*sess_, targetFps_, qpcFreq_);
    SaveLocalTrialUsedSeconds(auth_->trialKeyId, lastUsedSec_);
    if (!auth_->trialSessionId.empty()) {
        bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
        if (lockedHttp) {
            SyncServerTrialUsageEx(auth_->hb, auth_->trialSessionId, lastUsedSec_,
                                   true, &gWatchHttp, 1000, 1200);
            gWatchHttp.close();
            LeaveCriticalSection(&gHttpCs);
        } else {
            SyncServerTrialUsageEx(auth_->hb, auth_->trialSessionId, lastUsedSec_,
                                   true, nullptr, 1000, 1200);
        }
        auth_->trialSessionId.clear();
    }

    *proof_ = std::move(newProof);
    auth_->trialActive = false;
    auth_->licensed = true;
    auth_->hasSavedPaidKey = true;
    auth_->licenseKey = activeKey;
    if (liveLease) {
        auth_->paidSessionId = liveLease->sessionId;
        auth_->paidNextNonce = liveLease->nextNonce;
        auth_->paidSeatEpoch = liveLease->seatEpoch;
        auth_->paidLeaseTtlSec = liveLease->ttlSec;
        auth_->paidHeartbeatSec = liveLease->heartbeatSec;
    }
    sess_->isTrialSession = false;
    active_ = false;
    auth_ = nullptr;
    sess_ = nullptr;
    proof_ = nullptr;
    return true;
}

void TrialWatchdogController::stopAndRevert(bool fastShutdown, bool forceExpiredBudget) {
    if (!active_) return;
    InitWatchdogCtrlLock();
    EnterCriticalSection(&gCtrlCs);
    if (!active_) {
        LeaveCriticalSection(&gCtrlCs);
        return;
    }

    uint64_t finalTickElapsed = (GetTickCount64() >= startMs_) ? ((GetTickCount64() - startMs_) / 1000ULL) : 0ULL;
    LARGE_INTEGER finalQpc{};
    QueryPerformanceCounter(&finalQpc);
    uint64_t finalQpcElapsed = (finalQpc.QuadPart >= startQpc_.QuadPart)
        ? (static_cast<uint64_t>(finalQpc.QuadPart - startQpc_.QuadPart) / qpcFreq_)
        : 0ULL;
    uint64_t finalWallNow = GetUnixUtcSeconds();
    uint64_t finalWallElapsed = (finalWallNow >= startWall_) ? (finalWallNow - startWall_) : 0ULL;
    uint64_t finalElapsed = std::max<uint64_t>(std::max<uint64_t>(finalTickElapsed, finalQpcElapsed), finalWallElapsed);
    uint64_t finalUsed = forceExpiredBudget
        ? TRIAL_BUDGET_SECONDS
        : std::min<uint64_t>(TRIAL_BUDGET_SECONDS, std::max<uint64_t>(auth_->trialUsedSec + finalElapsed, serverFloorUsed_));

    lastUsedSec_ = finalUsed;
    lastRemSec_ = (finalUsed >= TRIAL_BUDGET_SECONDS) ? 0ULL : (TRIAL_BUDGET_SECONDS - finalUsed);

    if (proof_) proof_->revoke();
    gWatchActive = false;
    gPendingRevertOnClose = false;
    if (sess_) RevertModEffects(*sess_, fastShutdown);
    gWatchSess = nullptr;
    gWatchAuth = nullptr;
    gWatchProof = nullptr;

    if (auth_) {
        auth_->trialUsedSec = finalUsed;
        auth_->trialRemainingSec = lastRemSec_;
        SaveLocalTrialUsedSeconds(auth_->trialKeyId, finalUsed);
        if (!auth_->trialSessionId.empty()) {
            DWORD connMs = fastShutdown ? 600u : 1500u;
            DWORD rwMs = fastShutdown ? 700u : 2000u;
            bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
            if (lockedHttp) {
                SyncServerTrialUsageEx(auth_->hb, auth_->trialSessionId, finalUsed,
                                       true, &gWatchHttp, connMs, rwMs);
                gWatchHttp.close();
                LeaveCriticalSection(&gHttpCs);
            } else {
                SyncServerTrialUsageEx(auth_->hb, auth_->trialSessionId, finalUsed,
                                       true, nullptr, connMs, rwMs);
            }
            auth_->trialSessionId.clear();
        }
    }

    active_ = false;
    auth_ = nullptr;
    sess_ = nullptr;
    proof_ = nullptr;
    LeaveCriticalSection(&gCtrlCs);
}

BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT ||
        ctrlType == CTRL_CLOSE_EVENT || ctrlType == CTRL_SHUTDOWN_EVENT) {
        gCtrlAbortRequested.store(true, std::memory_order_release);
        if (gCtrlCsInit) EnterCriticalSection(&gCtrlCs);
        if (gWatchActive && gWatchSess && gWatchAuth) {
            uint64_t tickElapsed = (GetTickCount64() - gWatchStartMs) / 1000ULL;
            LARGE_INTEGER nowQpc{};
            QueryPerformanceCounter(&nowQpc);
            uint64_t qpcElapsed = (gWatchQpcFreq > 0 && nowQpc.QuadPart >= gWatchStartQpc.QuadPart)
                ? (static_cast<uint64_t>(nowQpc.QuadPart - gWatchStartQpc.QuadPart) / gWatchQpcFreq)
                : 0ULL;
            uint64_t curWall = GetUnixUtcSeconds();
            uint64_t wallElapsed = (gWatchStartWall > 0 && curWall >= gWatchStartWall) ? (curWall - gWatchStartWall) : 0ULL;
            uint64_t elapsed = std::max<uint64_t>(std::max<uint64_t>(tickElapsed, qpcElapsed), wallElapsed);
            uint64_t floorUsed = gWatchServerFloorUsed.load(std::memory_order_relaxed);
            uint64_t finalUsed = std::min<uint64_t>(TRIAL_BUDGET_SECONDS,
                                                    std::max<uint64_t>(gWatchAuth->trialUsedSec + elapsed, floorUsed));

            // Strict sub-second shutdown sequence inside Windows' 5s CTRL_CLOSE_EVENT budget:
            // (1) <1ms local save, (2) <5ms fast patch/cave revert, (3) ~50ms warm-TLS clean close (`end: true`).
            SaveLocalTrialUsedSeconds(gWatchAuth->trialKeyId, finalUsed);
            if (gWatchProof) gWatchProof->revoke();
            RevertModEffects(*gWatchSess, true);

            bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
            if (lockedHttp) {
                SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, finalUsed,
                                       true, &gWatchHttp, 600, 700);
                gWatchHttp.close();
                LeaveCriticalSection(&gHttpCs);
            } else {
                SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, finalUsed,
                                       true, nullptr, 600, 700);
            }

            gWatchActive = false;
            gPendingRevertOnClose = false;
        } else if (gPendingRevertOnClose && gWatchSess) {
            if (gWatchProof) gWatchProof->revoke();
            RevertModEffects(*gWatchSess, true);
            if (gWatchAuth && !gWatchAuth->trialSessionId.empty()) {
                bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
                if (lockedHttp) {
                    SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, gWatchAuth->trialUsedSec,
                                           true, &gWatchHttp, 600, 700);
                    gWatchHttp.close();
                    LeaveCriticalSection(&gHttpCs);
                } else {
                    SyncServerTrialUsageEx(gWatchAuth->hb, gWatchAuth->trialSessionId, gWatchAuth->trialUsedSec,
                                           true, nullptr, 600, 700);
                }
            }
            gPendingRevertOnClose = false;
        } else if (gPaidWatchActive && gPaidSess && gPaidAuth) {
            if (gPaidProof) gPaidProof->revoke();
            RevertModEffects(*gPaidSess, true);
            if (!gPaidAuth->paidSessionId.empty() && !gPaidAuth->paidNextNonce.empty()) {
                bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
                if (lockedHttp) {
                    EndOnlineSession(gPaidAuth->identity, gPaidAuth->licenseKey,
                                     gPaidAuth->paidSessionId, gPaidAuth->paidNextNonce,
                                     &gWatchHttp, 600, 700);
                    gWatchHttp.close();
                    LeaveCriticalSection(&gHttpCs);
                } else {
                    EndOnlineSession(gPaidAuth->identity, gPaidAuth->licenseKey,
                                     gPaidAuth->paidSessionId, gPaidAuth->paidNextNonce,
                                     nullptr, 600, 700);
                }
            }
            gPaidWatchActive = false;
    gPaidHbGen.fetch_add(1, std::memory_order_acq_rel);
    gPaidHbHasResult.store(false, std::memory_order_release);
        }
        if (gCtrlCsInit) LeaveCriticalSection(&gCtrlCs);
        ReleaseHighResTimerPeriod();
        SetThreadExecutionState(ES_CONTINUOUS);
        ExitProcess(0);
        return TRUE;
    }
    return FALSE;
}

bool RunLiveTrialWatchdog(AuthSession& auth,
                          ModSessionState& sess,
                          AuthProof& proof,
                          const std::vector<uint8_t>& txtBuf,
                          uint32_t textRva,
                          const Kernel32Iat& iat,
                          uint32_t targetFps,
                          bool nonInteractive,
                          const RdataSlice* rdata,
                          bool allowSwapEffectUpgrade) {
    LARGE_INTEGER leaseQf{};
    QueryPerformanceFrequency(&leaseQf);
    uint64_t qpcFreq = (leaseQf.QuadPart > 0) ? static_cast<uint64_t>(leaseQf.QuadPart) : 1ULL;
    LARGE_INTEGER watchStartQpc{};
    QueryPerformanceCounter(&watchStartQpc);
    uint64_t watchStartWall = GetUnixUtcSeconds();
    uint64_t startMs = GetTickCount64();

    EnterCriticalSection(&gCtrlCs);
    gWatchSess      = &sess;
    gWatchAuth      = &auth;
    gWatchProof     = &proof;
    gWatchStartMs   = startMs;
    gWatchStartQpc  = watchStartQpc;
    gWatchQpcFreq   = qpcFreq;
    gWatchStartWall = watchStartWall;
    gWatchServerFloorUsed.store(auth.trialUsedSec, std::memory_order_relaxed);
    gBgSyncHasResult.store(false, std::memory_order_relaxed);
    gWatchActive    = true;
    LeaveCriticalSection(&gCtrlCs);

    uint64_t lastLocalSaveElapsed = 0;
    uint64_t nextServerSyncElapsed = 15ULL;
    uint64_t lastLeaseElapsed = 0;
    uint64_t lastShownRem = UINT64_MAX;
    uint64_t lastServerOkMs = startMs;
    uint64_t serverFloorUsed = auth.trialUsedSec;
    bool expiredOrTampered = false;
    bool offlinePaused = false;
    bool keyPromptOpen = false;
    std::string typedKeyBuf;
    HANDLE hStdin = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    COORD timerOrigin{};
    bool hasTimerOrigin = false;
    std::string licDir = GetAppDataBaseDir();
    std::string licPath = licDir + "\\license.key";

    while (true) {
        if (gCtrlAbortRequested.load(std::memory_order_acquire)) {
            // ConsoleCtrlHandler owns revert, end:true sync, and ExitProcess(0).
            // Park cleanly so main() cannot close hProc or destroy sess/auth/gWatchHttp prematurely.
            for (;;) Sleep(100);
        }
        if (WaitForSingleObject(sess.hProc, 0) != WAIT_TIMEOUT) {
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            ConPrint(TR("\n\n  [!] Game process exited. Saving Test Drive progress...\n",
                        "\n\n  [!] \xD0\x9F\xD1\x80\xD0\xBE\xD1\x86\xD0\xB5\xD1\x81\xD1\x81 \xD0\xB8\xD0\xB3\xD1\x80\xD1\x8B \xD0\xB7\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD1\x91\xD0\xBD. \xD0\xA1\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB3\xD1\x80\xD0\xB5\xD1\x81\xD1\x81\xD0\xB0 \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0...\n"));
            break;
        }

        uint64_t nowMs = GetTickCount64();
        uint64_t tickElapsed = (nowMs - startMs) / 1000ULL;
        LARGE_INTEGER nowQpc{};
        QueryPerformanceCounter(&nowQpc);
        uint64_t qpcElapsed = (nowQpc.QuadPart >= watchStartQpc.QuadPart)
            ? (static_cast<uint64_t>(nowQpc.QuadPart - watchStartQpc.QuadPart) / qpcFreq)
            : 0ULL;

        // Monotonic hardware timers (GetTickCount64 + QPC) cannot be rolled back via system clock.
        uint64_t curWall = GetUnixUtcSeconds();
        uint64_t wallElapsed = (curWall >= watchStartWall) ? (curWall - watchStartWall) : 0ULL;
        uint64_t elapsed = std::max<uint64_t>(std::max<uint64_t>(tickElapsed, qpcElapsed), wallElapsed);

        if (gBgSyncHasResult.exchange(false, std::memory_order_acquire)) {
            if (gBgSyncOk.load(std::memory_order_relaxed)) {
                lastServerOkMs = nowMs;
                uint64_t srvUsed = gBgSyncUsed.load(std::memory_order_relaxed);
                if (srvUsed > serverFloorUsed) {
                    serverFloorUsed = srvUsed;
                    gWatchServerFloorUsed.store(serverFloorUsed, std::memory_order_relaxed);
                }
                if (gBgSyncExpired.load(std::memory_order_relaxed) || serverFloorUsed >= TRIAL_BUDGET_SECONDS) {
                    expiredOrTampered = true;
                    break;
                }
            } else {
                // Retry faster (30s) when a heartbeat fails
                nextServerSyncElapsed = std::min<uint64_t>(nextServerSyncElapsed, elapsed + 30ULL);
            }
        }

        if (nowMs >= lastServerOkMs && (nowMs - lastServerOkMs) >= 180000ULL) {
            offlinePaused = true;
            break;
        }

        uint64_t usedNow = std::max<uint64_t>(auth.trialUsedSec + elapsed, serverFloorUsed);
        if (usedNow >= TRIAL_BUDGET_SECONDS) {
            usedNow = TRIAL_BUDGET_SECONDS;
            expiredOrTampered = true;
            break;
        }

        uint64_t rem = TRIAL_BUDGET_SECONDS - usedNow;
        if (sess.caveBase && (elapsed >= lastLeaseElapsed + 1ULL || rem <= 12ULL)) {
            lastLeaseElapsed = elapsed;
            LARGE_INTEGER leaseQn{};
            QueryPerformanceCounter(&leaseQn);
            uint64_t leaseSec = std::min<uint64_t>(12ULL, rem + 1ULL);
            uint64_t leaseQpc = static_cast<uint64_t>(leaseQn.QuadPart) + leaseSec * qpcFreq;
            SIZE_T bw = 0;
            WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x50), &leaseQpc, 8, &bw);
        }

        if (elapsed >= lastLocalSaveElapsed + 5ULL) {
            lastLocalSaveElapsed = elapsed;
            SaveLocalTrialUsedSeconds(auth.trialKeyId, usedNow);
        }
        if (elapsed >= nextServerSyncElapsed) {
            nextServerSyncElapsed = elapsed + 45ULL;
            TriggerAsyncTrialSync(auth.hb, auth.trialSessionId, usedNow);
        }

        if (rem != lastShownRem && !keyPromptOpen && typedKeyBuf.empty()) {
            std::ostringstream os;
            os << TR("  Time remaining for your trial : ", "  \xD0\x9E\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x88\xD0\xB5\xD0\xB5\xD1\x81\xD1\x8F \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD1\x8F \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0 : ")
               << std::setw(2) << std::setfill('0') << (rem / 60) << ":"
               << std::setw(2) << std::setfill('0') << (rem % 60)
               << TR(" OR paste your license key here to unlock instantly",
                     " \xD0\x98\xD0\x9B\xD0\x98 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD1\x81\xD1\x8E\xD0\xB4\xD0\xB0 \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBC\xD0\xB3\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xB5\xD0\xBD\xD0\xBD\xD0\xBE\xD0\xB9 \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD0\xB8");
            std::string msg = os.str();

            if (IsInteractiveStdout()) {
                CONSOLE_SCREEN_BUFFER_INFO csbi{};
                if (!hasTimerOrigin && GetConsoleScreenBufferInfo(hOut, &csbi)) {
                    timerOrigin = csbi.dwCursorPosition;
                    hasTimerOrigin = true;
                } else if (hasTimerOrigin) {
                    SetConsoleCursorPosition(hOut, timerOrigin);
                }
                SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
                ConPrint(msg + "   ");
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                if (lastShownRem == UINT64_MAX && hasTimerOrigin && GetConsoleScreenBufferInfo(hOut, &csbi)) {
                    SHORT cols = std::max<SHORT>(csbi.dwSize.X, 1);
                    size_t wlen = Utf8ToWide(msg).size() + 3;
                    SHORT rows = static_cast<SHORT>(wlen / static_cast<size_t>(cols));
                    if (timerOrigin.Y + rows >= csbi.dwSize.Y) {
                        timerOrigin.Y = std::max<SHORT>(0, static_cast<SHORT>(csbi.dwCursorPosition.Y - rows));
                    }
                }
            } else {
                SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
                ConPrint("\r" + msg + "   ");
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            }
            lastShownRem = rem;
        }

        // Non-pausing inline key entry: timer, lease renewal, and heartbeats NEVER stop while typing!
        if (!nonInteractive && hStdin != INVALID_HANDLE_VALUE) {
            bool submitInlineKey = false;
            DWORD evCount = 0;
            while (GetNumberOfConsoleInputEvents(hStdin, &evCount) && evCount > 0) {
                INPUT_RECORD ir{};
                DWORD rd = 0;
                if (!ReadConsoleInputW(hStdin, &ir, 1, &rd)) break;
                if (ir.EventType != KEY_EVENT || !ir.Event.KeyEvent.bKeyDown) continue;
                wchar_t ch = ir.Event.KeyEvent.uChar.UnicodeChar;
                WORD vk = ir.Event.KeyEvent.wVirtualKeyCode;

                if (ch == L'\r' || ch == L'\n') {
                    if (!typedKeyBuf.empty()) {
                        submitInlineKey = true;
                        break;
                    }
                    if (!keyPromptOpen) {
                        keyPromptOpen = true;
                        ConPrint(TR("\n\n  License Key (ESC to cancel): ",
                                    "\n\n  \xD0\x9A\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 (ESC \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBE\xD1\x82\xD0\xBC\xD0\xB5\xD0\xBD\xD1\x8B): "));
                    }
                    continue;
                }
                if (vk == VK_ESCAPE) {
                    if (keyPromptOpen || !typedKeyBuf.empty()) {
                        typedKeyBuf.clear();
                        keyPromptOpen = false;
                        ConPrint("\n");
                        hasTimerOrigin = false;
                        lastShownRem = UINT64_MAX;
                    }
                    continue;
                }
                if (ch == L'\b') {
                    if (!typedKeyBuf.empty()) {
                        typedKeyBuf.pop_back();
                        ConPrint("\b \b");
                    }
                    continue;
                }
                bool morePrintable = false;
                {
                    INPUT_RECORD peekBuf[16]{};
                    DWORD peekN = 0;
                    if (PeekConsoleInputW(hStdin, peekBuf, 16, &peekN)) {
                        for (DWORD q = 0; q < peekN; ++q) {
                            if (peekBuf[q].EventType == KEY_EVENT &&
                                peekBuf[q].Event.KeyEvent.bKeyDown &&
                                peekBuf[q].Event.KeyEvent.uChar.UnicodeChar >= 0x20) {
                                morePrintable = true;
                                break;
                            }
                        }
                    }
                }
                if (!keyPromptOpen && typedKeyBuf.empty() && !morePrintable &&
                    (vk == 'K' || ch == L'k' || ch == L'K' || ch == L'\x041B' || ch == L'\x043B')) {
                    keyPromptOpen = true;
                    ConPrint(TR("\n\n  License Key (ESC to cancel): ",
                                "\n\n  \xD0\x9A\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 (ESC \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBE\xD1\x82\xD0\xBC\xD0\xB5\xD0\xBD\xD1\x8B): "));
                    continue;
                }
                if ((ch >= 0x20 && ch <= 0x7E) ||
                    (ch >= 0x2010 && ch <= 0x2015) || ch == 0x2212) {
                    char outCh = (ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : '-';
                    if (!keyPromptOpen && typedKeyBuf.empty()) {
                        keyPromptOpen = true;
                        ConPrint(TR("\n\n  License Key: ", "\n\n  \xD0\x9A\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8: "));
                    }
                    if (typedKeyBuf.size() < 96) {
                        typedKeyBuf.push_back(outCh);
                        ConPrint(std::string(1, outCh));
                    }
                }
            }

            if (submitInlineKey) {
                ConPrint("\n");
                std::string rawCand = Trim(typedKeyBuf);
                typedKeyBuf.clear();
                keyPromptOpen = false;
                FlushConsoleInputBuffer(hStdin);

                std::string up = ToUpperAscii(rawCand);
                if (!rawCand.empty() && up != "EXIT" &&
                    rawCand != "\xD0\x92\xD0\xAB\xD0\xA5\xD0\x9E\xD0\x94" &&
                    rawCand != "\xD0\xB2\xD1\x8B\xD1\x85\xD0\xBE\xD0\xB4") {
                    std::string normKey = NormalizeLicenseKeyPaste(rawCand);
                    if (!IsValidLicenseKeyFormat(normKey)) {
                        PrintActivationError(ActivateStatus::InvalidFormat);
                    } else {
                        ConPrint(TR("  [*] Verifying license seat online...\n",
                                    "  [*] \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBE\xD0\xBD\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD...\n"));
                        std::string activeKey;
                        std::optional<AuthProof> newProof;
                        ActivateStatus st = ActivateLicenseKeyOnline(auth.hb, normKey, licDir, licPath, activeKey, newProof);
                        if (st == ActivateStatus::Ok && newProof) {
                            OnlineLeaseResponse startLease{};
                            std::optional<AuthProof> startProof;
                            if (!auth.identity.isValid()) {
                                LoadOrCreateInstallIdentity(auth.identity);
                                auth.installId = auth.identity.installId;
                            }
                            ActivateStatus startSt = StartOnlineSession(auth.identity, activeKey, startLease, startProof);
                            if (startSt == ActivateStatus::Ok && startProof) {
                                EnterCriticalSection(&gCtrlCs);
                                gWatchActive = false;
                                gPendingRevertOnClose = false;
                                gWatchSess  = nullptr;
                                gWatchAuth  = nullptr;
                                gWatchProof = nullptr;
                                LeaveCriticalSection(&gCtrlCs);

                                RefreshCaveForPaidLive(sess, targetFps, qpcFreq);
                                SaveLocalTrialUsedSeconds(auth.trialKeyId, usedNow);
                                {
                                    bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
                                    if (lockedHttp) {
                                        SyncServerTrialUsageEx(auth.hb, auth.trialSessionId, usedNow,
                                                               true, &gWatchHttp, 1000, 1200);
                                        gWatchHttp.close();
                                        LeaveCriticalSection(&gHttpCs);
                                    } else {
                                        SyncServerTrialUsageEx(auth.hb, auth.trialSessionId, usedNow,
                                                               true, nullptr, 1000, 1200);
                                    }
                                }

                                proof = std::move(*startProof);
                                auth.trialActive = false;
                                auth.licensed = true;
                                auth.hasSavedPaidKey = true;
                                auth.licenseKey = activeKey;
                                auth.paidSessionId = startLease.sessionId;
                                auth.paidNextNonce = startLease.nextNonce;
                                auth.paidSeatEpoch = startLease.seatEpoch;
                                auth.paidLeaseTtlSec = startLease.ttlSec;
                                auth.paidHeartbeatSec = startLease.heartbeatSec;
                                sess.isTrialSession = false;
                                SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                                ConPrint(TR("  [OK] License activated on this PC (",
                                            "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBD\xD0\xB0 \xD1\x8D\xD1\x82\xD0\xBE\xD0\xBC \xD0\x9F\xD0\x9A (") +
                                         MaskLicenseKeyForDisplay(activeKey) + ")!\n");
                                ConPrint(TR("  [OK] Upgraded live to Unlimited License (zero frame interruption).\n\n",
                                            "  [OK] \xD0\x91\xD0\xB5\xD0\xB7\xD0\xBB\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82\xD0\xBD\xD0\xB0\xD1\x8F \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBD\xD0\xB0 \xD0\xBB\xD0\xB5\xD1\x82\xD1\x83 (\xD0\xB1\xD0\xB5\xD0\xB7 \xD1\x80\xD0\xB0\xD0\xB7\xD1\x80\xD1\x8B\xD0\xB2\xD0\xB0 \xD0\xBA\xD0\xB0\xD0\xB4\xD1\x80\xD0\xBE\xD0\xB2).\n\n"));
                                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                                return false;
                            }
                            PrintActivationError(startSt);
                        } else {
                            PrintActivationError(st);
                        }
                    }
                }
                hasTimerOrigin = false;
                lastShownRem = UINT64_MAX;
            }
        }
        Sleep(250);
    }

    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);

    EnterCriticalSection(&gCtrlCs);
    uint64_t finalTickElapsed = (GetTickCount64() - startMs) / 1000ULL;
    LARGE_INTEGER finalQpc{};
    QueryPerformanceCounter(&finalQpc);
    uint64_t finalQpcElapsed = (finalQpc.QuadPart >= watchStartQpc.QuadPart)
        ? (static_cast<uint64_t>(finalQpc.QuadPart - watchStartQpc.QuadPart) / qpcFreq)
        : 0ULL;
    uint64_t finalWallNow = GetUnixUtcSeconds();
    uint64_t finalWallElapsed = (finalWallNow >= watchStartWall) ? (finalWallNow - watchStartWall) : 0ULL;
    uint64_t finalElapsed = std::max<uint64_t>(std::max<uint64_t>(finalTickElapsed, finalQpcElapsed), finalWallElapsed);
    uint64_t finalUsed = expiredOrTampered
        ? TRIAL_BUDGET_SECONDS
        : std::min<uint64_t>(TRIAL_BUDGET_SECONDS, std::max<uint64_t>(auth.trialUsedSec + finalElapsed, serverFloorUsed));

    proof.revoke();
    gWatchActive = false;
    gPendingRevertOnClose = false;
    RevertModEffects(sess);
    gWatchSess  = nullptr;
    gWatchAuth  = nullptr;
    gWatchProof = nullptr;
    SaveLocalTrialUsedSeconds(auth.trialKeyId, finalUsed);
    {
        bool lockedHttp = (gCtrlCsInit && TryEnterCriticalSection(&gHttpCs) != 0);
        if (lockedHttp) {
            SyncServerTrialUsageEx(auth.hb, auth.trialSessionId, finalUsed, true, &gWatchHttp, 1500, 2000);
            gWatchHttp.close();
            LeaveCriticalSection(&gHttpCs);
        } else {
            SyncServerTrialUsageEx(auth.hb, auth.trialSessionId, finalUsed, true, nullptr, 1500, 2000);
        }
    }
    LeaveCriticalSection(&gCtrlCs);

    if (expiredOrTampered) {
        Beep(750, 220);
        if (!nonInteractive) {
            // Caller will close the game handle (never closing Blitz), release the single-instance mutex,
            // spawn a completely fresh terminal showing the Trial Ended + purchase link screen, and exit.
            return true;
        }
        return false;
    }

    if (offlinePaused) {
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        ConPrint(TR("\n\n  [!] Connection to cr1m.net was lost for 3 minutes — Test Drive paused safely.\n"
                    "      All temporary patches were reverted. Reconnect to resume, or paste a license key below.\n",
                    "\n\n  [!] \xD0\xA1\xD0\xB2\xD1\x8F\xD0\xB7\xD1\x8C \xD1\x81 cr1m.net \xD0\xBF\xD0\xBE\xD1\x82\xD0\xB5\xD1\x80\xD1\x8F\xD0\xBD\xD0\xB0 \xD0\xB1\xD0\xBE\xD0\xBB\xD0\xB5\xD0\xB5 3 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82 \xE2\x80\x94 \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD.\n"
                    "      \xD0\x92\xD1\x81\xD0\xB5 \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xBD\xD1\x8B\xD0\xB5 \xD0\xBF\xD0\xB0\xD1\x82\xD1\x87\xD0\xB8 \xD0\xBE\xD1\x82\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB5\xD0\xBD\xD1\x8B. \xD0\x92\xD0\xBE\xD1\x81\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xB8\xD0\xBD\xD1\x82\xD0\xB5\xD1\x80\xD0\xBD\xD0\xB5\xD1\x82 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87.\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);

        if (!nonInteractive) {
            bool gameAlive = (WaitForSingleObject(sess.hProc, 0) == WAIT_TIMEOUT);
            while (true) {
                std::string inKey;
                ConPrint(TR("  Paste your CR1M-XXXX-XXXX-XXXX License Key (or type EXIT): ",
                            "  \xD0\x92\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 CR1M-XXXX-XXXX-XXXX (\xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 EXIT): "));
                if (!std::getline(std::cin, inKey)) break;
                std::string trimmed = Trim(inKey);
                if (trimmed.empty()) continue;
                std::string up = ToUpperAscii(trimmed);
                if (up == "EXIT" || trimmed == "\xD0\x92\xD0\xAB\xD0\xA5\xD0\x9E\xD0\x94" ||
                    trimmed == "\xD0\xB2\xD1\x8B\xD1\x85\xD0\xBE\xD0\xB4") break;

                std::string normKey = NormalizeLicenseKeyPaste(trimmed);
                if (!IsValidLicenseKeyFormat(normKey)) {
                    PrintActivationError(ActivateStatus::InvalidFormat);
                    continue;
                }

                ConPrint(TR("  [*] Verifying license seat online...\n",
                            "  [*] \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBE\xD0\xBD\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD...\n"));
                std::string activeKey;
                std::optional<AuthProof> newProof;
                ActivateStatus st = ActivateLicenseKeyOnline(auth.hb, normKey, licDir, licPath, activeKey, newProof);
                if (st == ActivateStatus::Ok && newProof) {
                    if (!auth.identity.isValid()) {
                        LoadOrCreateInstallIdentity(auth.identity);
                        auth.installId = auth.identity.installId;
                    }
                    OnlineLeaseResponse startLease{};
                    std::optional<AuthProof> startProof;
                    ActivateStatus startSt = StartOnlineSession(auth.identity, activeKey, startLease, startProof);
                    if (startSt != ActivateStatus::Ok || !startProof) {
                        PrintActivationError(startSt);
                        continue;
                    }
                    proof = std::move(*startProof);
                    auth.trialActive = false;
                    auth.licensed = true;
                    auth.hasSavedPaidKey = true;
                    auth.licenseKey = activeKey;
                    auth.paidSessionId = startLease.sessionId;
                    auth.paidNextNonce = startLease.nextNonce;
                    auth.paidSeatEpoch = startLease.seatEpoch;
                    auth.paidLeaseTtlSec = startLease.ttlSec;
                    auth.paidHeartbeatSec = startLease.heartbeatSec;
                    sess.isTrialSession = false;
                    SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                    ConPrint(TR("  [OK] License activated on this PC (",
                                "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBD\xD0\xB0 \xD1\x8D\xD1\x82\xD0\xBE\xD0\xBC \xD0\x9F\xD0\x9A (") +
                             MaskLicenseKeyForDisplay(activeKey) + ")!\n");
                    if (gameAlive && WaitForSingleObject(sess.hProc, 0) == WAIT_TIMEOUT) {
                        AcquireHighResTimerPeriod();
                        ApplySystemPerformanceOptimizations(sess.hProc, sess.pid, &sess, allowSwapEffectUpgrade);
                        PatchReport rep2{};
                        bool reok = sess.is64
                            ? ApplyPatchesX64(sess.hProc, sess.baseAddr, txtBuf, textRva, iat, targetFps, rep2, proof, &sess, rdata, &LoadOrFetchSignedSigManifest)
                            : ApplyPatchesX86(sess.hProc, sess.baseAddr, txtBuf, textRva, iat, targetFps, rep2, proof, &sess, rdata, &LoadOrFetchSignedSigManifest);
                        ConPrint(TR("  [OK] Live Reapply: ", "  [OK] \xD0\x9F\xD0\xBE\xD0\xB2\xD1\x82\xD0\xBE\xD1\x80\xD0\xBD\xD0\xBE\xD0\xB5 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5: ") +
                                 ((reok && rep2.failCount == 0)
                                     ? TR("SUCCESS", "\xD0\xA3\xD0\xA1\xD0\x9F\xD0\x95\xD0\xA5")
                                     : (rep2.okCount > 0 ? TR("PARTIAL", "\xD0\xA7\xD0\x90\xD0\xA1\xD0\xA2\xD0\x98\xD0\xA7\xD0\x9D\xD0\x9E")
                                                         : TR("FAILED", "\xD0\x9E\xD0\xA8\xD0\x98\xD0\x91\xD0\x9A\xD0\x90"))) + "\n");
                        if (!reok || rep2.failCount > 0 || !rep2.newerVersionAvailable.empty()) {
                            SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
                            ConPrint(TR("  -> Check for updates : https://cr1m.net/buy\n",
                                        "  -> \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xB8\xD1\x82\xD1\x8C \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F : https://cr1m.net/buy\n"));
                        }
                    }
                    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                    break;
                }
                PrintActivationError(st);
            }
        }
    }
    return false;
}

} // namespace cr1m
