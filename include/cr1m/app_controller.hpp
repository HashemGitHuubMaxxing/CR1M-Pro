// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/aob.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/auth_proof.hpp"
#include "cr1m/build_config.hpp"
#include "cr1m/clients.hpp"
#include "cr1m/config.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/trial.hpp"
#include "cr1m/vrr.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace cr1m {

enum class AppPhase {
    Initializing = 0,
    Ready,
    Launching,
    Patching,
    Active,
    AttentionRequired,
    Updating
};

enum class BannerKind {
    None = 0,
    Info,
    Warning,
    Error,
    TempZipTip,
    SpooferConfirm,
    RelaunchTip,
    VrrFixPrompt,
    OtaConfirm,
    ClassicCmdConfirm,
    LicenseKeyInfo
};

struct StartupOptions {
    bool noOta = false;
    bool resetLang = false;
    bool startMinimized = false;
    bool quickLaunch = false;
    bool trialJustEnded = false;
    std::string trialStoreHint;
    std::string cliStore;
    std::string cliLang;
    std::string cliPipeline;
    std::string cliPacer;
};

struct ToastEvent {
    uint64_t seq = 0;
    std::string title;
    std::string subtitle;
    bool openWindowOnClick = false;
};

struct UiSnapshot {
    AppPhase phase = AppPhase::Initializing;
    AuthProbeState authState = AuthProbeState::TrialOffline;
    ModConfig cfg{};
    UiLang lang = UiLang::EN;
    std::string channelLabel = kBuildChannelLabel;
    bool isReleaseChannel = (kBuildChannelId == 1u);
    std::string modVersion = kModVersion;

    ClientInventory inv{};
    std::string preferredClient = "AUTO";
    std::string activeClient;
    DWORD activePid = 0;
    int monitorHz = 60;
    int targetFps = 60;
    uint64_t trialRemainingSec = 0;
    uint64_t cooldownRetryAfterSec = 0;
    std::string maskedKey;
    std::string gpuLabel;
    std::string pipelineLabel;
    bool vrrSupported = false;
    bool vrrNeedsFix = false;
    bool vrrManualAppHint = false;
    bool winVrrEnabled = false;
    bool vrrDriverOff = false;
    std::string gpuPanelVendor = "WINDOWS";
    bool showPipelineToggle = false;
    bool needsCleanRelaunch = false;
    bool otaReady = false;
    std::string otaVersion;
    bool keyActivationBusy = false;
    std::string keyErrorText;

    BannerKind bannerKind = BannerKind::None;
    std::string bannerText;
    std::string pendingSpooferKey;
    ToastEvent latestToast{};
    uint64_t showWindowSeq = 0;
    uint64_t appliedPrefsSeq = 0;
    bool blitzRunningVanilla = false;
};

struct ClientResolveResult {
    std::string targetStore;
    bool needsUserChoice = false;
    bool missingSavedPreferred = false;
};

ClientResolveResult ResolvePreferredClientChoice(const std::string& savedPref,
                                                 const ClientInventory& inv);
std::string SerializeSnapshotJson(const UiSnapshot& snap);

class AppController {
public:
    AppController() = default;
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    void start(HWND notifyHwnd, UINT stateMsg, UINT otaExitMsg, UINT relaunchCmdMsg,
               const StartupOptions& opts);
    void stopAndRevertSync();
    void emergencyRevertSync();

    UiSnapshot getSnapshot() const;
    std::string getSnapshotJson() const;

    void setWindowVisible(bool visible);
    void requestActivatePreferred(bool fromTrayClick);
    void requestLaunchOrSwitchClient(const std::string& store, bool forceRelaunch = false);
    void requestSetPreferredClient(const std::string& store);
    void requestSubmitLicenseKey(const std::string& rawKey, bool confirmSpoofer = false);
    void requestUpdatePrefs(const ModConfig& updated, uint64_t prefsSeq = 0);
    void requestApplyVrrFix();
    void requestOpenGpuApp();
    void requestCheckUpdates();
    void requestInstallOta();
    void requestRelaunchVanillaStock();
    void requestRelaunchClassicCmd();
    void requestCancelLaunch();
    void requestDismissBanner();
    void requestRefreshHardwareAndClients();

private:
    enum class CmdType {
        Init,
        ActivatePreferred,
        LaunchClient,
        SetPreferred,
        ApplyPrefs,
        ApplyVrrFix,
        OpenGpuApp,
        CheckUpdates,
        InstallOta,
        RelaunchVanilla,
        RelaunchClassicCmd,
        RefreshAll,
        RefreshPidsOnly,
        GeoCountryResolved,
        KeyActivationDone
    };

    struct Command {
        CmdType type = CmdType::RefreshAll;
        std::string strArg;
        bool boolArg = false;
        ModConfig cfgArg{};
        uint64_t seqArg = 0;
        UiActivateOutcome actOutcome = UiActivateOutcome::Error;
        ActivateStatus actErr = ActivateStatus::ServerError;
        bool actSavedAny = true;
        AuthSession actSession{};
        std::optional<AuthProof> actProof;
    };

    void workerMain();
    void enqueue(Command cmd);
    void publishSnapshot(bool triggerShowWindow = false);
    void emitToast(const std::string& title, const std::string& subtitle, bool openOnClick = false);
    void startAsyncGeoLookup();
    void handleInit();
    void handleActivatePreferred(bool fromTrayClick);
    void handleLaunchOrSwitch(const std::string& store, bool forceRelaunch);
    void handleApplyPrefs(const ModConfig& updated, uint64_t prefsSeq);
    void applyLiveTargetFpsUpdateOnWorker(int newMonitorHz, int newTargetFps, bool forceSpinPacer);
    void handleKeyActivationDone(Command& cmd);
    void handleInstallOta();
    void handleRelaunchVanilla();
    void cleanupActiveSessionOnWorker(bool revertTrial, bool forceExpired = false);
    void pollLiveSessionOnWorker();
    void refreshDisplaySummaryLocked(UiSnapshot& s);

    HWND notifyHwnd_ = NULL;
    UINT stateMsg_ = 0;
    UINT otaExitMsg_ = 0;
    UINT relaunchCmdMsg_ = 0;
    StartupOptions startupOpts_{};

    mutable std::mutex snapMu_;
    UiSnapshot snap_{};
    uint64_t toastSeq_ = 0;
    uint64_t showWindowSeq_ = 0;

    std::mutex queueMu_;
    std::condition_variable queueCv_;
    std::deque<Command> queue_;
    std::atomic<bool> stopRequested_{ false };
    std::atomic<bool> keyThreadRunning_{ false };
    std::atomic<bool> geoThreadRunning_{ false };
    std::atomic<bool> windowVisible_{ true };
    struct LifetimeGuard {
        std::mutex mu;
        bool alive = true;
    };
    std::shared_ptr<LifetimeGuard> lifetime_ = std::make_shared<LifetimeGuard>();
    HANDLE cancelWaitEvent_ = NULL;
    std::thread worker_;

    // Worker-owned state (touched strictly on worker thread)
    AuthSession auth_{};
    std::optional<AuthProof> proof_;
    VrrAuditResult vrr_{};
    DisplayPipelinePlan activePlan_{};
    ModSessionState sess_{};
    std::vector<uint8_t> txtBuf_;
    uint32_t textRva_ = 0;
    RdataSlice rdata_{};
    Kernel32Iat iat_{};
    std::wstring liveExePath_;
    std::string activeStore_;
    std::string sessionPipelineOverride_;
    SignedReleaseManifest otaManifest_{};
    bool hasOtaManifest_ = false;
    bool initialized_ = false;
    bool queuedEarlyTrayLaunch_ = false;
    bool queuedEarlyFromTray_ = false;
    TrialWatchdogController trialWatchdog_;
    PaidLeaseWatchdogController paidWatchdog_;
    uint64_t lastPidPollMs_ = 0;
    uint64_t lastInstallScanMs_ = 0;
    uint64_t lastProcCheckMs_ = 0;
    uint64_t lastPrioGuardMs_ = 0;
    uint64_t lastDisplayPollMs_ = 0;
    uint64_t lastTrialTickMs_ = 0;
};

} // namespace cr1m
