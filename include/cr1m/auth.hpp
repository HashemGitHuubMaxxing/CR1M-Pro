// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/aob.hpp"
#include "cr1m/auth_proof.hpp"
#include "cr1m/build_config.hpp"
#include "cr1m/hwid.hpp"
#include "cr1m/install_identity.hpp"
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace cr1m {

struct AuthSession {
    bool licensed = false;
    bool trialActive = false;
    bool otaLaunched = false;
    bool hasSavedPaidKey = false;
    uint64_t trialUsedSec = 0;
    uint64_t trialRemainingSec = 0;
    uint64_t maxWallSec = 0;
    uint64_t firstWallSec = 0;
    std::string licenseKey;
    std::string installId;
    std::string paidSessionId;
    std::string paidNextNonce;
    uint64_t paidSeatEpoch = 0;
    uint64_t paidLeaseTtlSec = 360;
    uint64_t paidHeartbeatSec = 120;
    uint64_t cooldownRetryAfterSec = 0;
    std::string trialKeyId;
    std::string trialSessionId;
    HwidBundle hb;
    InstallIdentity identity;
};

enum class ActivateStatus {
    Ok = 0,
    InvalidFormat,
    NotFound,
    HwidMismatch,
    SwitchCooldown,
    TransfersLocked,
    Revoked,
    RateLimited,
    NetworkError,
    ServerError,
    BadSignature
};

enum class AuthProbeState {
    Licensed = 0,
    PaidCooldown,
    PaidTransfersLocked,
    PaidOffline,
    TrialAvailable,
    TrialExpired,
    TrialOffline,
    TrialRateLimited,
    TrialServerError,
    TrialIpLimit,
    TrialRevokedHw,
    TrialSpoofBlocked,
    UpdateRequired,
    LicenseRevoked
};

struct AuthProbeResult {
    AuthProbeState state = AuthProbeState::TrialOffline;
    DWORD httpCode = 0;
    uint64_t trialRemainingSec = 0;
    uint64_t cooldownRetryAfterSec = 0;
    SignedReleaseManifest requiredOta{};
    bool hasRequiredOta = false;
    bool pendingPortableSpooferKey = false;
    std::string portableRawKey;
    bool storageSaveBlockedWarning = false;
};

struct OnlineLeaseResponse {
    bool networkOk = false;
    DWORD httpCode = 0;
    std::string errorCode;
    std::string verdict;        // ready | active | seat_superseded | revoked
    std::string sessionId;
    std::string nextNonce;
    uint64_t seatEpoch = 0;
    uint64_t ttlSec = 360;
    uint64_t heartbeatSec = 120;
    uint64_t retryAfterSec = 0;
    bool transferred = false;
    bool signatureVerified = false;
};

enum class UiActivateOutcome {
    Ok = 0,
    NeedsSpooferConfirm,
    Error
};

// Reusable warm WinHTTP HTTPS Keep-Alive connection for fast (<50ms) Trial heartbeats and CTRL_CLOSE syncs
class PersistentHttpsClient final {
public:
    PersistentHttpsClient() = default;
    ~PersistentHttpsClient();
    PersistentHttpsClient(const PersistentHttpsClient&) = delete;
    PersistentHttpsClient& operator=(const PersistentHttpsClient&) = delete;

    bool postJson(const std::wstring& host, const std::wstring& path,
                  const std::string& jsonBody, DWORD connectMs, DWORD rwMs,
                  DWORD& outHttpCode, std::string& outRespBody);
    void close();

private:
    bool ensureConnectedLocked(const std::wstring& host, DWORD connectMs, DWORD rwMs);
    void closeLocked();

    std::mutex mu_;
    void* hSess_ = nullptr;
    void* hConn_ = nullptr;
    std::wstring connectedHost_;
};

bool ComputeSha256(BCRYPT_ALG_HANDLE hShaAlg, const void* data, size_t len, BYTE* outHash);
bool ComputeSha256Bytes(const void* data, size_t len, BYTE outHash[32]);
bool ComputeCoreHwidHash(const HwidBundle& hb, std::string& outLowerHex);
bool ComputeLocalSiliconHwidHash(const HwidBundle& hb, std::string& outLowerHex);
void ComputeLegacyHwidHashes(const HwidBundle& hb, std::vector<std::string>& outLowerHexList);

bool HttpsPostJson(const std::wstring& host, const std::wstring& path,
                   const std::string& jsonBody, DWORD connectMs, DWORD rwMs,
                   DWORD& outHttpCode, std::string& outRespBody);

bool HttpsGetText(const std::wstring& host, const std::wstring& path,
                  DWORD connectMs, DWORD rwMs,
                  DWORD& outHttpCode, std::string& outRespBody);

bool HttpsGetBytes(const std::wstring& host, const std::wstring& path,
                   DWORD connectMs, DWORD rwMs, size_t maxBytes,
                   DWORD& outHttpCode, std::vector<uint8_t>& outBody);

bool VerifyRsaSha256WithEmbeddedPub(const std::string& payload,
                                    const std::string& sigHex,
                                    uint64_t* outPubHash);

bool LoadOrFetchSignedSigManifest(bool is64, bool allowNetwork, SignedSigManifest& outManifest);

void CleanupPreviousOtaBackup();
void StartAsyncOtaUpdateCheck();
void ResetAsyncOtaUpdateCheck();
bool TryConsumeVerifiedOtaUpdate(SignedReleaseManifest& outManifest, DWORD maxWaitMs = 0);
bool PerformVerifiedOtaUpdate(const SignedReleaseManifest& rel, bool launchWithConsole = true);
bool CleanupOtaOldFileAtPathForTest(const std::wstring& exePath);

bool SaveLicenseReceiptAllSlots(const std::string& receipt);
bool SavePaidLicenseKeyAllSlots(const std::string& licenseKey);
void DeleteLicenseReceiptAllSlots(const std::string& extraSourcePath = "");

bool ExtractLicenseKeyFromSavedText(const std::string& rawText, std::string& outKey);
bool FindSavedLicenseKeyAllSlots(std::string& outKey, std::string* outSourcePath = nullptr);

std::string BuildLeaseCanonicalMessage(const std::string& verdict,
                                       const std::string& licenseKey,
                                       const std::string& installId,
                                       const std::string& sessionId,
                                       uint64_t seatEpoch,
                                       uint64_t ttlSec,
                                       const std::string& clientNonce,
                                       const std::string& nextNonce);

ActivateStatus CheckOnlineSeat(const InstallIdentity& id,
                               const std::string& rawKey,
                               OnlineLeaseResponse& outResp,
                               std::optional<AuthProof>& outProof,
                               PersistentHttpsClient* client = nullptr);

ActivateStatus StartOnlineSession(const InstallIdentity& id,
                                  const std::string& rawKey,
                                  OnlineLeaseResponse& outResp,
                                  std::optional<AuthProof>& outProof,
                                  PersistentHttpsClient* client = nullptr);

OnlineLeaseResponse HeartbeatOnlineSession(const InstallIdentity& id,
                                           const std::string& licenseKey,
                                           const std::string& sessionId,
                                           const std::string& nonce,
                                           std::optional<AuthProof>& outProof,
                                           PersistentHttpsClient* client = nullptr,
                                           DWORD connectMs = 3000,
                                           DWORD rwMs = 4000);

bool EndOnlineSession(const InstallIdentity& id,
                      const std::string& licenseKey,
                      const std::string& sessionId,
                      const std::string& nonce,
                      PersistentHttpsClient* client = nullptr,
                      DWORD connectMs = 700,
                      DWORD rwMs = 800);

std::optional<AuthProof> VerifySignedReceiptEx(const HwidBundle& hb,
                                               const std::string& receiptText,
                                               std::string& outLicenseKey,
                                               std::string* outIssuedAt,
                                               ReceiptVerifyStatus& outStatus);

std::optional<AuthProof> VerifySignedReceipt(const HwidBundle& hb,
                                             const std::string& receiptText,
                                             std::string& outLicenseKey,
                                             std::string* outIssuedAt);

bool CheckLicenseRevocationFailOpen(const HwidBundle& hb,
                                    const std::string& licenseKey,
                                    const std::string& receiptIssuedAt,
                                    const std::string& licDir,
                                    const std::string& cachedLicPath,
                                    const std::string& sourceFilePath,
                                    bool* outUpgradedReceipt = nullptr,
                                    bool needsReceiptUpgrade = false);

ActivateStatus ActivateLicenseKeyOnline(const HwidBundle& hb,
                                        const std::string& rawInput,
                                        const std::string& licDir,
                                        const std::string& licPath,
                                        std::string& outLicenseKey,
                                        std::optional<AuthProof>& outProof,
                                        bool* outSavedAny = nullptr);

void PrintActivationError(ActivateStatus st);

AuthProbeResult ProbeAuthAndTrialStatus(AuthSession& outAuth,
                                        std::optional<AuthProof>& outProof);

UiActivateOutcome ActivateLicenseKeyFromUi(const HwidBundle& hb,
                                           const std::string& rawInput,
                                           bool spooferConfirmed,
                                           AuthSession& ioAuth,
                                           std::optional<AuthProof>& outProof,
                                           ActivateStatus& outErr,
                                           bool* outSavedAny = nullptr);

std::optional<AuthProof> EnsureAuthOrTrial(bool nonInteractive, AuthSession& outAuth,
                                           bool trialJustEnded = false,
                                           const std::string& trialStoreHint = "",
                                           HANDLE* singleInstMutex = nullptr);

} // namespace cr1m
