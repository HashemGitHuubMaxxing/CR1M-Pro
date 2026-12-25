// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/auth.hpp"
#include "cr1m/auth_proof.hpp"
#include "cr1m/build_config.hpp"
#include "cr1m/hwid.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cr1m {

struct ModSessionState;
struct Kernel32Iat;

inline constexpr uint64_t TRIAL_BUDGET_SECONDS = 15ULL * 60ULL;

struct ServerTrialStatus {
    bool        networkOk = false;
    DWORD       httpCode = 0;
    uint64_t    usedSeconds = 0;
    uint64_t    remainingSeconds = 0;
    uint64_t    serverUtc = 0;
    bool        expired = false;
    bool        settledUnclean = false;
    bool        blockedByIpLimit = false;
    bool        blockedByRevokedLicense = false;
    bool        updateRequired = false;
    std::string sessionId;
};

uint64_t          GetUnixUtcSeconds();
ServerTrialStatus QueryServerTrialPeek(const HwidBundle& hb);
ServerTrialStatus BeginServerTrialSession(const HwidBundle& hb, PersistentHttpsClient* client = nullptr);
ServerTrialStatus QueryServerTrialStart(const HwidBundle& hb);
ServerTrialStatus SyncServerTrialUsageEx(const HwidBundle& hb,
                                         const std::string& sessionId,
                                         uint64_t usedSeconds,
                                         bool endSession = false,
                                         PersistentHttpsClient* client = nullptr,
                                         DWORD connectMs = 2500,
                                         DWORD rwMs = 3000);
bool              SyncServerTrialUsage(const HwidBundle& hb, uint64_t usedSeconds,
                                       DWORD connectMs = 2500, DWORD rwMs = 3000);
uint64_t          LoadLocalTrialUsedSeconds(const std::string& trialKeyId);
void              SaveLocalTrialUsedSeconds(const std::string& trialKeyId, uint64_t usedSeconds);

std::optional<AuthProof> ActivateTrialTokenFromPub();

PersistentHttpsClient& GetWatchdogHttpClient();
void InitWatchdogCtrlLock();
void ArmTrialCloseRevert(ModSessionState* sess, AuthSession* auth, AuthProof* proof);
void DisarmTrialCloseRevert();
void EmergencyRevertActiveTrialOnExit();
BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType);

struct TrialTickResult {
    bool gameExited = false;
    bool expired = false;
    bool offlinePaused = false;
    uint64_t remainingSec = 0;
    uint64_t usedSec = 0;
};

class TrialWatchdogController {
public:
    TrialWatchdogController() = default;
    ~TrialWatchdogController() { stopAndRevert(true); }

    TrialWatchdogController(const TrialWatchdogController&) = delete;
    TrialWatchdogController& operator=(const TrialWatchdogController&) = delete;

    void start(AuthSession* auth, ModSessionState* sess, AuthProof* proof, uint32_t targetFps);
    TrialTickResult tick();
    void renewLeaseNow();
    bool upgradeLiveAfterActivation(const std::string& activeKey, AuthProof newProof);
    void stopAndRevert(bool fastShutdown = false, bool forceExpiredBudget = false);
    bool isActive() const { return active_; }
    uint64_t remainingSec() const { return lastRemSec_; }
    uint64_t usedSec() const { return lastUsedSec_; }

private:
    bool             active_ = false;
    AuthSession*     auth_ = nullptr;
    ModSessionState* sess_ = nullptr;
    AuthProof*       proof_ = nullptr;
    uint32_t         targetFps_ = 60;
    uint64_t         qpcFreq_ = 1;
    LARGE_INTEGER    startQpc_{};
    uint64_t         startWall_ = 0;
    uint64_t         startMs_ = 0;
    uint64_t         lastServerOkMs_ = 0;
    uint64_t         serverFloorUsed_ = 0;
    uint64_t         lastLocalSaveElapsed_ = 0;
    uint64_t         nextServerSyncElapsed_ = 15;
    uint64_t         lastLeaseElapsed_ = 0;
    uint64_t         lastUsedSec_ = 0;
    uint64_t         lastRemSec_ = TRIAL_BUDGET_SECONDS;
};

// Returns true when the 15-minute Free Test Drive expired and the caller should cleanly restart the terminal.
bool RunLiveTrialWatchdog(AuthSession& auth,
                          ModSessionState& sess,
                          AuthProof& proof,
                          const std::vector<uint8_t>& txtBuf,
                          uint32_t textRva,
                          const Kernel32Iat& iat,
                          uint32_t targetFps,
                          bool nonInteractive,
                          const RdataSlice* rdata = nullptr,
                          bool allowSwapEffectUpgrade = false);

} // namespace cr1m
