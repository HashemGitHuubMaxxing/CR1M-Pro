// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/cli_runner.hpp"
#include "cr1m/aob.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/auth_proof.hpp"
#include "cr1m/build_config.hpp"
#include "cr1m/clients.hpp"
#include "cr1m/config.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/patcher.hpp"
#include "cr1m/trial.hpp"
#include "cr1m/util.hpp"
#include "cr1m/vrr.hpp"
#include "cr1m/win_runtime.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace cr1m {

namespace {

bool IsRedirectedHandle(DWORD stdId) {
    HANDLE h = GetStdHandle(stdId);
    if (!h || h == INVALID_HANDLE_VALUE) return false;
    DWORD ft = GetFileType(h);
    return (ft == FILE_TYPE_PIPE || ft == FILE_TYPE_DISK);
}

void EnsureCliConsoleAttached(bool nonInteractive) {
    SetHeadlessSilentConsole(false);
    bool outRedir = IsRedirectedHandle(STD_OUTPUT_HANDLE);
    bool inRedir = IsRedirectedHandle(STD_INPUT_HANDLE);
    bool errRedir = IsRedirectedHandle(STD_ERROR_HANDLE);

    if (GetConsoleWindow() == NULL) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
            if (!nonInteractive && !outRedir) {
                AllocConsole();
            }
        }
    }
    if (GetConsoleWindow() != NULL) {
        FILE* f = nullptr;
        if (!outRedir) freopen_s(&f, "CONOUT$", "w", stdout);
        if (!errRedir) freopen_s(&f, "CONOUT$", "w", stderr);
        if (!inRedir)  freopen_s(&f, "CONIN$", "r", stdin);
        std::ios::sync_with_stdio(true);
    }
    ResetStdoutInteractiveCache();
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
}

} // namespace

int RunLegacyCliMode(int argc, char* argv[]) {
    bool nonInteractive = false;
    bool noOta = false;
    bool resetLang = false;
    bool trialJustEnded = false;
    std::string trialStoreHint;
    std::string cliLang;
    std::string cliPipeline;
    std::string cliPacer;
    std::string cliStore;

    for (int i = 1; i < argc; ++i) {
        if (_stricmp(argv[i], "--noprompt") == 0 || _stricmp(argv[i], "--no-prompt") == 0) {
            nonInteractive = true;
        } else if (_stricmp(argv[i], "--no-ota") == 0) {
            noOta = true;
        } else if (_stricmp(argv[i], "--trial-ended") == 0) {
            trialJustEnded = true;
        } else if (_stricmp(argv[i], "--trial-store=MSSTORE") == 0) {
            trialStoreHint = "MSSTORE";
        } else if (_stricmp(argv[i], "--trial-store=STEAM") == 0) {
            trialStoreHint = "STEAM";
        } else if (_stricmp(argv[i], "--trial-store=WGC") == 0) {
            trialStoreHint = "WGC";
        } else if (_stricmp(argv[i], "--store=MSSTORE") == 0) {
            cliStore = "MSSTORE";
        } else if (_stricmp(argv[i], "--store=STEAM") == 0) {
            cliStore = "STEAM";
        } else if (_stricmp(argv[i], "--store=WGC") == 0) {
            cliStore = "WGC";
        } else if (_stricmp(argv[i], "--reset-lang") == 0) {
            resetLang = true;
        } else if (_stricmp(argv[i], "--lang=ru") == 0) {
            cliLang = "RU";
        } else if (_stricmp(argv[i], "--lang=en") == 0) {
            cliLang = "EN";
        } else if (_stricmp(argv[i], "--lang=fr") == 0) {
            cliLang = "FR";
        } else if (_stricmp(argv[i], "--lang=tr") == 0) {
            cliLang = "TR";
        } else if (_stricmp(argv[i], "--lang=ar") == 0) {
            cliLang = "AR";
        } else if (_stricmp(argv[i], "--lang=pl") == 0) {
            cliLang = "PL";
        } else if (_stricmp(argv[i], "--pipeline=auto") == 0) {
            cliPipeline = "AUTO";
        } else if (_stricmp(argv[i], "--pipeline=flip") == 0) {
            cliPipeline = "FLIP";
        } else if (_stricmp(argv[i], "--pipeline=os") == 0 || _stricmp(argv[i], "--pipeline=os_upgrade") == 0) {
            cliPipeline = "OS_UPGRADE";
        } else if (_stricmp(argv[i], "--pacer=auto") == 0) {
            cliPacer = "AUTO";
        } else if (_stricmp(argv[i], "--pacer=hybrid") == 0) {
            cliPacer = "HYBRID";
        } else if (_stricmp(argv[i], "--pacer=spin") == 0) {
            cliPacer = "SPIN";
        }
    }

    EnsureCliConsoleAttached(nonInteractive);
    if (!runtime::InitWinApis()) {
        return 1;
    }

    PurgeLegacyDebugLogs();
    CleanupPreviousOtaBackup();
    if constexpr (kBuildChannelId == 1u) {
        SetConsoleTitleA("CR1M Pro Mod");
    } else {
        std::string title = std::string("CR1M Pro Mod [") + kBuildChannelLabel + "]";
        SetConsoleTitleA(title.c_str());
    }
    InitWatchdogCtrlLock();
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

    HANDLE hSingleInstMutex = NULL;
    bool duplicateInstance = false;
    for (int attempt = 0; attempt < 5; ++attempt) {
        hSingleInstMutex = CreateMutexW(NULL, FALSE, L"Local\\CR1M_Pro_Mod_Instance_v1");
        if (hSingleInstMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(hSingleInstMutex);
            hSingleInstMutex = NULL;
            if (attempt < 4) {
                Sleep(150);
                continue;
            }
            duplicateInstance = true;
        }
        break;
    }
    auto releaseSingleInstMutex = [&]() {
        if (hSingleInstMutex) {
            CloseHandle(hSingleInstMutex);
            hSingleInstMutex = NULL;
        }
    };
    if (duplicateInstance) {
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        ConPrint("\n  [!] CR1M Pro Mod is already running.\n");
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        if (!nonInteractive) Sleep(1800);
        ReleaseHighResTimerPeriod();
        return 0;
    }

    if (!noOta && !trialJustEnded) {
        StartAsyncOtaUpdateCheck();
    }

    ModConfig cfg = LoadEffectiveConfig();
    if (!cliStore.empty()) cfg.store = cliStore;
    if (!cliPipeline.empty()) cfg.displayPipeline = cliPipeline;
    if (!cliPacer.empty()) cfg.pacerMode = cliPacer;
    ResolveUiLanguage(cfg.language, cliLang, resetLang, nonInteractive);

    SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    ConPrint("============================================================================\n");
    ConPrint("                         CR1M Pro Mod v2.8.1 (Classic CMD)\n");
    ConPrint(TR(" This modification is delivered by CR1M, and I hope you enjoy your experience.\n",
                "   \xD0\x9C\xD0\xBE\xD0\xB4\xD0\xB8\xD1\x84\xD0\xB8\xD0\xBA\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F \xD0\xBF\xD1\x80\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB0 CR1M \xE2\x80\x94 \xD0\xBF\xD1\x80\xD0\xB8\xD1\x8F\xD1\x82\xD0\xBD\xD0\xBE\xD0\xB9 \xD0\xB8\xD0\xB3\xD1\x80\xD1\x8B \xD0\xB8 \xD0\xBF\xD0\xBB\xD0\xB0\xD0\xB2\xD0\xBD\xD0\xBE\xD0\xB3\xD0\xBE \xD0\xBE\xD1\x82\xD0\xBA\xD0\xBB\xD0\xB8\xD0\xBA\xD0\xB0.\n"));
    ConPrint("============================================================================\n\n");
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);

    if (IsRunningFromTempZipW()) {
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        ConPrint(TR("  [i] Tip: Extract CR1M Pro.zip to a normal folder so your settings are saved.\n\n",
                    "  [i] \xD0\xA1\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x82: \xD1\x80\xD0\xB0\xD1\x81\xD0\xBF\xD0\xB0\xD0\xBA\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 CR1M Pro.zip \xD0\xB2 \xD0\xBE\xD0\xB1\xD1\x8B\xD1\x87\xD0\xBD\xD1\x83\xD1\x8E \xD0\xBF\xD0\xB0\xD0\xBF\xD0\xBA\xD1\x83.\n\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
    }

    AuthSession auth;
    std::optional<AuthProof> proof = EnsureAuthOrTrial(nonInteractive, auth, trialJustEnded, trialStoreHint, &hSingleInstMutex);
    if (!proof || !proof->isValid()) {
        releaseSingleInstMutex();
        ReleaseHighResTimerPeriod();
        return auth.otaLaunched ? 0 : 1;
    }
    if (auth.licensed) {
        ConPrint(TR("  [1/5] License Verified      : Active (",
                    "  [1/5] \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8     : \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xBD\xD0\xB0 (") +
                 MaskLicenseKeyForDisplay(auth.licenseKey) + ")\n");
    } else {
        std::ostringstream os;
        os << TR("  [1/5] Test Drive Mode       : Active (",
                 "  [1/5] \xD0\xA0\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBC \xD1\x82\xD0\xB5\xD1\x81\xD1\x82 \xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0     : \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB5\xD0\xBD (")
           << std::setw(2) << std::setfill('0') << (auth.trialRemainingSec / 60) << ":"
           << std::setw(2) << std::setfill('0') << (auth.trialRemainingSec % 60)
           << TR(" remaining)\n", " \xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C)\n");
        ConPrint(os.str());
    }

    int monitorHz = DetectMaxMonitorHz();
    int targetFps = ComputeSafeTargetFps(cfg, monitorHz);
    VrrAuditResult vrrRes = RunVrrPreflight(cfg, nonInteractive, *proof);
    {
        std::ostringstream os;
        os << TR("        -> Display Refresh    : ",
                 "        -> \xD0\xA7\xD0\xB0\xD1\x81\xD1\x82\xD0\xBE\xD1\x82\xD0\xB0 \xD1\x8D\xD0\xBA\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB0     : ")
           << monitorHz << TR(" Hz -> Target ", " \xD0\x93\xD1\x86 -> \xD0\xA6\xD0\xB5\xD0\xBB\xD1\x8C ")
           << targetFps << TR(" FPS (Smooth VRR Cap, <=225)\n",
                              " FPS (VRR \xD0\xBF\xD0\xBE\xD1\x80\xD0\xBE\xD0\xB3, <=225)\n");
        ConPrint(os.str());
    }

    if (!noOta && !nonInteractive) {
        SignedReleaseManifest startupOta{};
        if (TryConsumeVerifiedOtaUpdate(startupOta, 0)) {
            SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
            ConPrint(TR("\n  [!] Update Available        : CR1M Pro Mod v",
                        "\n  [!] \xD0\x94\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xBD\xD0\xBE \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 : CR1M Pro Mod v") +
                     startupOta.version + "\n");
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            ConPrint(TR("      Press U + ENTER to install now, or ENTER to skip: ",
                        "      \xD0\x9D\xD0\xB0\xD0\xB6\xD0\xBC\xD0\xB8\xD1\x82\xD0\xB5 U + ENTER \xD0\xB4\xD0\xBB\xD1\x8F \xD1\x83\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBA\xD0\xB8 \xD0\xB8\xD0\xBB\xD0\xB8 ENTER: "));
            std::string ans;
            if (std::getline(std::cin, ans)) {
                std::string t = Trim(ans);
                std::string u = ToUpperAscii(t);
                if (!u.empty() && (u[0] == 'U' || t.find("\xD0\x93") == 0 || t.find("\xD0\xB3") == 0)) {
                    releaseSingleInstMutex();
                    if (PerformVerifiedOtaUpdate(startupOta, true)) {
                        proof->revoke();
                        ReleaseHighResTimerPeriod();
                        return 0;
                    }
                }
            }
            ConPrint("\n");
        }
    }

    auto makePolicyInput = [&](const std::string& sessOverride, SwapTokenState exeSwapBefore, bool osFlipConfirmed,
                               bool isAttached, UmdVendor liveUmd, bool liveWin10AlreadyPatched) -> PipelinePolicyInput {
        PipelinePolicyInput pin{};
        pin.osMajor = vrrRes.osMajor;
        pin.osBuild = vrrRes.osBuild;
        pin.renderVendorId = vrrRes.renderVendorId;
        pin.primaryVendorId = vrrRes.primaryAdapterVendorId;
        pin.hasNvidiaGpu = vrrRes.hasNvidiaGpu;
        pin.hasAmdGpu = vrrRes.hasAmdGpu;
        pin.hasAmdDgpu = vrrRes.hasAmdDgpu;
        pin.isHybridIgpuDisplay = vrrRes.isHybridIgpuDisplay;
        pin.cfgPipeline = cfg.displayPipeline;
        pin.sessionPipelineOverride = sessOverride;
        pin.globalSwapBefore = vrrRes.globalSwapBefore;
        pin.exeSwapBefore = exeSwapBefore;
        pin.osFlipConfirmedActive = osFlipConfirmed;
        pin.isAttached = isAttached;
        pin.liveUmd = liveUmd;
        pin.liveWin10AlreadyPatched = liveWin10AlreadyPatched;
        return pin;
    };

    std::string nextSelectedStore;
    std::string sessionPipelineOverride;
    bool forceRelaunchSelected = false;
    DWORD relaunchOldPid = 0;
    std::wstring relaunchFallbackExe;
    int lastExitCode = 0;

    while (true) {
        ConPrint(TR("  [3/5] Client Selection      : Scanning installed World of Tanks Blitz editions...\n",
                    "  [3/5] \xD0\x92\xD1\x8B\xD0\xB1\xD0\xBE\xD1\x80 \xD0\xBA\xD0\xBB\xD0\xB8\xD0\xB5\xD0\xBD\xD1\x82\xD0\xB0         : \xD0\x9F\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA World of Tanks Blitz...\n"));
        DisplayPipelinePlan prePlan = ResolveDisplayPipelinePolicy(
            makePolicyInput(sessionPipelineOverride, SwapTokenState::Missing, true, false, UmdVendor::Unknown, false));
        ClientInventory inv = DiscoverClients();
        std::string selectedStore = nextSelectedStore.empty()
            ? SelectTargetClient(cfg, inv, nonInteractive)
            : nextSelectedStore;
        nextSelectedStore.clear();
        std::string launchedStore = "ATTACHED";
        DWORD pid = 0;
        DWORD ignorePid = 0;
        bool isAttachedRun = false;
        bool exeSwapCaptured = false;
        SwapTokenState exeSwapBefore = SwapTokenState::Missing;

        if (selectedStore.empty()) {
            SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
            ConPrint(TR("  [!] No supported World of Tanks Blitz client detected.\n",
                        "  [!] \xD0\x9A\xD0\xBB\xD0\xB8\xD0\xB5\xD0\xBD\xD1\x82 World of Tanks Blitz \xD0\xBD\xD0\xB5 \xD0\xBD\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB5\xD0\xBD.\n"));
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            lastExitCode = 1;
            break;
        }

        struct PendingPaidSessionGuard {
            AuthSession* auth = nullptr;
            bool armed = false;
            ~PendingPaidSessionGuard() {
                if (armed && auth && !auth->paidSessionId.empty() && !auth->paidNextNonce.empty()) {
                    EndOnlineSession(auth->identity, auth->licenseKey,
                                     auth->paidSessionId, auth->paidNextNonce,
                                     &GetWatchdogHttpClient(), 800, 1000);
                    auth->paidSessionId.clear();
                    auth->paidNextNonce.clear();
                }
            }
        } pendingPaidGuard{ &auth, false };

        if (auth.licensed) {
            if (!auth.identity.isValid()) {
                LoadOrCreateInstallIdentity(auth.identity);
                auth.installId = auth.identity.installId;
            }
            OnlineLeaseResponse startLease{};
            std::optional<AuthProof> startProof;
            ActivateStatus startSt = StartOnlineSession(
                auth.identity, auth.licenseKey, startLease, startProof, &GetWatchdogHttpClient());
            if (startSt != ActivateStatus::Ok || !startProof) {
                PrintActivationError(startSt);
                if (startSt == ActivateStatus::Revoked && startLease.signatureVerified) {
                    DeleteLicenseReceiptAllSlots();
                }
                lastExitCode = 2;
                break;
            }
            proof = std::move(startProof);
            auth.paidSessionId = startLease.sessionId;
            auth.paidNextNonce = startLease.nextNonce;
            auth.paidSeatEpoch = startLease.seatEpoch;
            auth.paidLeaseTtlSec = startLease.ttlSec;
            auth.paidHeartbeatSec = startLease.heartbeatSec;
            pendingPaidGuard.armed = true;
        }

        if (forceRelaunchSelected) {
            HANDLE dummyH = NULL;
            ignorePid = relaunchOldPid;
            if (TerminateAndRelaunchClient(selectedStore, relaunchOldPid, dummyH, inv,
                                           prePlan.allowSwapEffectUpgradeWrite, nullptr, relaunchFallbackExe)) {
                launchedStore = selectedStore;
                isAttachedRun = false;
                exeSwapBefore = prePlan.allowSwapEffectUpgradeWrite ? SwapTokenState::Enabled : SwapTokenState::Missing;
                exeSwapCaptured = true;
            }
            forceRelaunchSelected = false;
            relaunchOldPid = 0;
            relaunchFallbackExe.clear();
        } else {
            pid = FindWotbPid(selectedStore);
            if (pid != 0) {
                isAttachedRun = true;
                launchedStore = selectedStore + "_ATTACHED";
            } else if (LaunchSpecificStore(selectedStore, inv, prePlan.allowSwapEffectUpgradeWrite)) {
                isAttachedRun = false;
                exeSwapBefore = prePlan.allowSwapEffectUpgradeWrite ? SwapTokenState::Enabled : SwapTokenState::Missing;
                exeSwapCaptured = true;
                launchedStore = selectedStore;
            }
        }

        HANDLE hProc = NULL;
        uintptr_t baseAddr = 0;
        bool is64 = true;
        uint32_t textRva = 0, textSz = 0, rdataRva = 0, rdataSz = 0, impRva = 0, impSz = 0;
        ModSessionState sess{};
        DisplayPipelinePlan activePlan = prePlan;
        std::wstring liveExePath;
        std::vector<uint8_t> txtBuf;
        RdataSlice rdata{};
        Kernel32Iat iat{};
        PatchReport report{};
        bool allOk = false;
        bool trialGuardAborted = false;
        bool trialBudgetAborted = false;
        bool trialSessionExpired = false;
        std::string pidStoreFilter = selectedStore.empty() ? std::string("AUTO") : selectedStore;

        for (int syncPass = 0; syncPass < 2; ++syncPass) {
            ConPrint(TR("  [4/5] Engine Synchronization: Waiting for game code initialization...\n",
                        "  [4/5] \xD0\xA1\xD0\xB8\xD0\xBD\xD1\x85\xD1\x80\xD0\xBE\xD0\xBD\xD0\xB8\xD0\xB7\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F \xD0\xB4\xD0\xB2\xD0\xB8\xD0\xB6\xD0\xBA\xD0\xB0  : \xD0\x9E\xD0\xB6\xD0\xB8\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5...\n"));
            hProc = NULL;
            baseAddr = 0;
            is64 = true;
            textRva = textSz = rdataRva = rdataSz = impRva = impSz = 0;
            rdata = RdataSlice{};
            report = PatchReport{};
            allOk = false;
            trialGuardAborted = trialBudgetAborted = trialSessionExpired = false;
            DWORD lastOpenErr = 0;
            int accessDeniedStreak = 0;

            for (int i = 0; i < 600; ++i) {
                bool foundReady = false;
                bool aborted = false;
                if (pid == 0) pid = FindWotbPid(pidStoreFilter, ignorePid);
                if (pid != 0) {
                    baseAddr = GetWotbModuleBase(pid);
                    if (baseAddr != 0) {
                        hProc = OpenProcess(
                            PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                            PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_DUP_HANDLE |
                            PROCESS_SUSPEND_RESUME | SYNCHRONIZE,
                            FALSE, pid);
                        if (!hProc) {
                            hProc = OpenProcess(
                                PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                                PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_DUP_HANDLE |
                                SYNCHRONIZE,
                                FALSE, pid);
                        }
                        if (!hProc) {
                            lastOpenErr = GetLastError();
                            if (lastOpenErr == ERROR_ACCESS_DENIED && ++accessDeniedStreak >= 5) aborted = true;
                        } else {
                            accessDeniedStreak = 0;
                            PROCESS_MEMORY_COUNTERS pmc{};
                            if (GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc)) && pmc.WorkingSetSize > 50 * 1024 * 1024) {
                                IMAGE_DOS_HEADER dos{};
                                if (ReadMem(hProc, baseAddr, &dos, sizeof(dos)) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                                    IMAGE_FILE_HEADER fh{};
                                    uint32_t sig = 0;
                                    ReadMem(hProc, baseAddr + static_cast<uintptr_t>(dos.e_lfanew), &sig, 4);
                                    ReadMem(hProc, baseAddr + static_cast<uintptr_t>(dos.e_lfanew) + 4, &fh, sizeof(fh));
                                    if (sig == IMAGE_NT_SIGNATURE && (fh.Machine == 0x8664 || fh.Machine == 0x014C)) {
                                        is64 = (fh.Machine == 0x8664);
                                        uint32_t optOff = static_cast<uint32_t>(dos.e_lfanew) + 4u + static_cast<uint32_t>(sizeof(IMAGE_FILE_HEADER));
                                        uint32_t secOff = optOff + fh.SizeOfOptionalHeader;
                                        if (is64) {
                                            IMAGE_OPTIONAL_HEADER64 opt64{};
                                            ReadMem(hProc, baseAddr + optOff, &opt64, sizeof(opt64));
                                            impRva = opt64.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                            impSz  = opt64.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
                                        } else {
                                            IMAGE_OPTIONAL_HEADER32 opt32{};
                                            ReadMem(hProc, baseAddr + optOff, &opt32, sizeof(opt32));
                                            impRva = opt32.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                            impSz  = opt32.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
                                        }
                                        IMAGE_SECTION_HEADER chosenSec{};
                                        bool foundText = false;
                                        WORD maxSecs = std::min<WORD>(fh.NumberOfSections, 16);
                                        for (WORD s = 0; s < maxSecs; ++s) {
                                            IMAGE_SECTION_HEADER sec{};
                                            if (!ReadMem(hProc, baseAddr + secOff + s * sizeof(IMAGE_SECTION_HEADER), &sec, sizeof(sec))) break;
                                            if (s == 0 && !foundText) chosenSec = sec;
                                            if (std::strncmp(reinterpret_cast<const char*>(sec.Name), ".text", 5) == 0) {
                                                chosenSec = sec; foundText = true;
                                            } else if (std::strncmp(reinterpret_cast<const char*>(sec.Name), ".rdata", 6) == 0) {
                                                rdataRva = sec.VirtualAddress;
                                                rdataSz  = is64 ? sec.Misc.VirtualSize : sec.SizeOfRawData;
                                            }
                                        }
                                        textRva = chosenSec.VirtualAddress;
                                        textSz  = is64 ? chosenSec.Misc.VirtualSize : chosenSec.SizeOfRawData;
                                        if (textRva && textSz > 1024 * 1024) foundReady = true;
                                    }
                                }
                            }
                            if (!foundReady) { CloseHandle(hProc); hProc = NULL; }
                        }
                    }
                }
                if (foundReady || aborted) break;
                Sleep(100);
            }

            if (!hProc) {
                SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
                if (accessDeniedStreak >= 5 && lastOpenErr == ERROR_ACCESS_DENIED) {
                    ConPrint(TR("\n  [!] Access denied inspecting wotblitz.exe. Run as administrator.\n",
                                "\n  [!] \xD0\x9E\xD1\x82\xD0\xBA\xD0\xB0\xD0\xB7\xD0\xB0\xD0\xBD\xD0\xBE \xD0\xB2 \xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xB5 \xD0\xBA wotblitz.exe.\n"));
                } else {
                    ConPrint(TR("\n  [!] Timed out waiting for initialized wotblitz.exe.\n",
                                "\n  [!] \xD0\x9F\xD1\x80\xD0\xB5\xD0\xB2\xD1\x8B\xD1\x88\xD0\xB5\xD0\xBD\xD0\xBE \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD1\x8F \xD0\xBE\xD0\xB6\xD0\xB8\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x8F wotblitz.exe.\n"));
                }
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                lastExitCode = 1;
                break;
            }

            sess = ModSessionState{};
            sess.hProc = hProc;
            sess.pid = pid;
            sess.baseAddr = baseAddr;
            sess.is64 = is64;
            sess.forceSpinPacer = (cfg.pacerMode == "SPIN");
            sess.isTrialSession = auth.trialActive;

            UmdVendor liveUmd = DetectProcessLoadedUmdVendor(pid);
            SwapTokenState liveExeSwapBefore = SwapTokenState::Missing;
            bool regOk = false;
            liveExePath.clear();
            {
                wchar_t curExePath[MAX_PATH * 2]{};
                DWORD curExeLen = static_cast<DWORD>(sizeof(curExePath) / sizeof(curExePath[0]));
                if (QueryFullProcessImageNameW(hProc, 0, curExePath, &curExeLen) && curExeLen > 0) {
                    liveExePath = curExePath;
                }
            }

            if (auth.trialActive) {
                SwapTokenState curExeSwapReadOnly = !liveExePath.empty()
                    ? InspectSwapEffectToken(ReadExeGpuPreferences(liveExePath)) : SwapTokenState::Missing;
                if (!exeSwapCaptured) { exeSwapBefore = curExeSwapReadOnly; exeSwapCaptured = true; }
                bool preOsFlipConfirmed = false;
                if (prePlan.allowSwapEffectUpgradeWrite) {
                    preOsFlipConfirmed = IsOsFlipEffectivelyEnabled(curExeSwapReadOnly, InspectSwapEffectToken(ReadWinVrrReg()));
                }
                activePlan = ResolveDisplayPipelinePolicy(
                    makePolicyInput(sessionPipelineOverride, exeSwapBefore, preOsFlipConfirmed, isAttachedRun, liveUmd, false));
                sess.skipWin10Patch = activePlan.skipWin10Patch;

                txtBuf.assign(textSz, 0);
                SIZE_T br = 0;
                if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(baseAddr + textRva), txtBuf.data(), textSz, &br) || br < textSz / 2) {
                    CloseHandle(hProc); hProc = NULL; lastExitCode = 1; break;
                }
                rdata = RdataSlice{};
                if (rdataRva && rdataSz > 0 && rdataSz <= 32u * 1024u * 1024u) {
                    rdata.rva = rdataRva;
                    rdata.bytes.assign(rdataSz, 0);
                    SIZE_T rbr = 0;
                    if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(baseAddr + rdataRva), rdata.bytes.data(), rdataSz, &rbr) || rbr < rdataSz / 2) {
                        rdata = RdataSlice{};
                    }
                }
                iat = ResolveKernel32Iat(hProc, baseAddr, is64, impRva, impSz);

                PatchReport preflightRep{};
                bool preflightOk = is64
                    ? PreflightCheckCoreSignaturesX64(hProc, baseAddr, txtBuf, textRva, iat, sess.skipWin10Patch, preflightRep, *proof, &LoadOrFetchSignedSigManifest)
                    : PreflightCheckCoreSignaturesX86(hProc, baseAddr, txtBuf, textRva, iat, sess.skipWin10Patch, preflightRep, *proof, &LoadOrFetchSignedSigManifest);
                if (!preflightOk) {
                    trialGuardAborted = true;
                    ConPrint(TR("\n  [FAILED] Core engine signatures changed; 0 trial minutes used.\n\n",
                                "\n  [\xD0\x9E\xD0\xA8\xD0\x98\xD0\x91\xD0\x9A\xD0\x90] \xD0\xA1\xD0\xB8\xD0\xB3\xD0\xBD\xD0\xB0\xD1\x82\xD1\x83\xD1\x80\xD1\x8B \xD0\xB8\xD0\xB7\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xBB\xD0\xB8\xD1\x81\xD1\x8C; 0 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82 \xD0\xBF\xD0\xBE\xD1\x82\xD1\x80\xD0\xB0\xD1\x87\xD0\xB5\xD0\xBD\xD0\xBE.\n\n"));
                    lastExitCode = 2;
                    break;
                }

                ServerTrialStatus beginSt = BeginServerTrialSession(auth.hb, &GetWatchdogHttpClient());
                if (!beginSt.networkOk || beginSt.expired || beginSt.updateRequired || beginSt.sessionId.empty()) {
                    trialGuardAborted = true;
                    trialBudgetAborted = true;
                    if (beginSt.expired && !beginSt.blockedByIpLimit && !beginSt.blockedByRevokedLicense) {
                        trialSessionExpired = true;
                        SaveLocalTrialUsedSeconds(auth.trialKeyId, TRIAL_BUDGET_SECONDS);
                    }
                    lastExitCode = 2;
                    break;
                }
                auth.trialUsedSec = std::max(auth.trialUsedSec, beginSt.usedSeconds);
                if (auth.trialUsedSec >= TRIAL_BUDGET_SECONDS) {
                    SyncServerTrialUsageEx(auth.hb, beginSt.sessionId, TRIAL_BUDGET_SECONDS, true, &GetWatchdogHttpClient(), 1000, 1200);
                    trialGuardAborted = trialBudgetAborted = trialSessionExpired = true;
                    SaveLocalTrialUsedSeconds(auth.trialKeyId, TRIAL_BUDGET_SECONDS);
                    lastExitCode = 2;
                    break;
                }
                auth.trialRemainingSec = TRIAL_BUDGET_SECONDS - auth.trialUsedSec;
                auth.trialSessionId = beginSt.sessionId;
                SaveLocalTrialUsedSeconds(auth.trialKeyId, auth.trialUsedSec);
                ArmTrialCloseRevert(&sess, &auth, &(*proof));
            }

            AcquireHighResTimerPeriod();
            ApplySystemPerformanceOptimizations(hProc, pid, &sess, prePlan.allowSwapEffectUpgradeWrite, &liveExeSwapBefore, &regOk);
            if (!exeSwapCaptured) { exeSwapBefore = liveExeSwapBefore; exeSwapCaptured = true; }

            bool osFlipConfirmed = false;
            if (prePlan.allowSwapEffectUpgradeWrite) {
                SwapTokenState curExeSwap = !liveExePath.empty()
                    ? InspectSwapEffectToken(ReadExeGpuPreferences(liveExePath)) : SwapTokenState::Missing;
                osFlipConfirmed = IsOsFlipEffectivelyEnabled(curExeSwap, InspectSwapEffectToken(ReadWinVrrReg()));
            }
            activePlan = ResolveDisplayPipelinePolicy(
                makePolicyInput(sessionPipelineOverride, exeSwapBefore, osFlipConfirmed, isAttachedRun, liveUmd, false));
            sess.skipWin10Patch = activePlan.skipWin10Patch;

            if (!auth.trialActive) {
                txtBuf.assign(textSz, 0);
                SIZE_T br = 0;
                if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(baseAddr + textRva), txtBuf.data(), textSz, &br) || br < textSz / 2) {
                    ReleaseHighResTimerPeriod(); CloseHandle(hProc); hProc = NULL; lastExitCode = 1; break;
                }
                rdata = RdataSlice{};
                if (rdataRva && rdataSz > 0 && rdataSz <= 32u * 1024u * 1024u) {
                    rdata.rva = rdataRva;
                    rdata.bytes.assign(rdataSz, 0);
                    SIZE_T rbr = 0;
                    if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(baseAddr + rdataRva), rdata.bytes.data(), rdataSz, &rbr) || rbr < rdataSz / 2) {
                        rdata = RdataSlice{};
                    }
                }
                iat = ResolveKernel32Iat(hProc, baseAddr, is64, impRva, impSz);
            }

            monitorHz = DetectProcessMonitorHz(pid, monitorHz);
            targetFps = ComputeSafeTargetFps(cfg, monitorHz);

            const RdataSlice* rdataPtr = rdata.bytes.empty() ? nullptr : &rdata;
            allOk = is64
                ? ApplyPatchesX64(hProc, baseAddr, txtBuf, textRva, iat, static_cast<uint32_t>(targetFps), report, *proof, &sess, rdataPtr, &LoadOrFetchSignedSigManifest)
                : ApplyPatchesX86(hProc, baseAddr, txtBuf, textRva, iat, static_cast<uint32_t>(targetFps), report, *proof, &sess, rdataPtr, &LoadOrFetchSignedSigManifest);
            if (report.appliedTargetFps >= static_cast<uint32_t>(kMinTargetFps)) {
                targetFps = static_cast<int>(report.appliedTargetFps);
            }

            if (auth.trialActive) ArmTrialCloseRevert(&sess, &auth, &(*proof));
            activePlan = ResolveDisplayPipelinePolicy(
                makePolicyInput(sessionPipelineOverride, exeSwapBefore, osFlipConfirmed, isAttachedRun, liveUmd, sess.legacyWin10Patched));

            if (auth.trialActive && (!report.fpsCoreOk || !report.pacerOk)) {
                DisarmTrialCloseRevert();
                RevertModEffects(sess);
                if (!auth.trialSessionId.empty()) {
                    SyncServerTrialUsageEx(auth.hb, auth.trialSessionId, auth.trialUsedSec, true, &GetWatchdogHttpClient(), 1000, 1200);
                    auth.trialSessionId.clear();
                }
                trialGuardAborted = true;
                lastExitCode = 2;
                break;
            }

            if (allOk && report.failCount == 0) {
                SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                ConPrint(TR("\n  [SUCCESS] All engine optimizations are applied\n\n",
                            "\n  [\xD0\xA3\xD0\xA1\xD0\x9F\xD0\x95\xD0\xA5] \xD0\x92\xD1\x81\xD0\xB5 \xD0\xBE\xD0\xBF\xD1\x82\xD0\xB8\xD0\xBC\xD0\xB8\xD0\xB7\xD0\xB0\xD1\x86\xD0\xB8\xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB5\xD0\xBD\xD1\x8B\n\n"));
            } else {
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                ConPrint(TR("\n  [PARTIAL/FAILED] Some modules skipped. Check updates at https://cr1m.net/buy\n\n",
                            "\n  [\xD0\xA7\xD0\x90\xD0\xA1\xD0\xA2\xD0\x98\xD0\xA7\xD0\x9D\xD0\x9E] \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F: https://cr1m.net/buy\n\n"));
            }
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            lastExitCode = (allOk && report.failCount == 0) ? 0 : 2;
            break;
        }

        bool restartTerminalForTrialEnd = trialSessionExpired;
        if (hProc && auth.trialActive && !trialGuardAborted) {
            const RdataSlice* rdataPtr = rdata.bytes.empty() ? nullptr : &rdata;
            restartTerminalForTrialEnd = RunLiveTrialWatchdog(auth, sess, *proof, txtBuf, textRva, iat,
                                                              static_cast<uint32_t>(targetFps), nonInteractive, rdataPtr,
                                                              activePlan.allowSwapEffectUpgradeWrite);
        }
        DisarmTrialCloseRevert();

        if (restartTerminalForTrialEnd && !nonInteractive) {
            std::string restartStore = selectedStore.empty() ? (is64 ? "MSSTORE" : "STEAM") : selectedStore;
            if (hProc) { CloseHandle(hProc); hProc = NULL; }
            proof->revoke();
            ReleaseHighResTimerPeriod();
            SetThreadExecutionState(ES_CONTINUOUS);
            releaseSingleInstMutex();
            RelaunchSelfForTrialEnded(cliLang, restartStore, true);
            return 0;
        }

        if (auth.trialActive && (!trialGuardAborted || trialBudgetAborted)) {
            if (hProc) { CloseHandle(hProc); hProc = NULL; }
            break;
        }

        bool hasLiveProc = (hProc != NULL && !trialGuardAborted && WaitForSingleObject(hProc, 0) == WAIT_TIMEOUT);
        PaidLeaseWatchdogController paidWd;
        if (hasLiveProc && auth.licensed) {
            pendingPaidGuard.armed = false;
            paidWd.start(&auth, &sess, &(*proof), static_cast<uint32_t>(targetFps));
        }

        if (nonInteractive) {
            if (hasLiveProc && auth.licensed) {
                uint64_t lastPrioMs = GetTickCount64();
                while (WaitForSingleObject(hProc, 0) == WAIT_TIMEOUT) {
                    PaidLeaseTickResult pr = paidWd.tick();
                    if (pr.gameExited) break;
                    if (pr.superseded || pr.transfersLocked || pr.revoked || pr.offlineExpired) {
                        paidWd.stopAndRevert(false, false);
                        if (pr.revoked) DeleteLicenseReceiptAllSlots();
                        break;
                    }
                    uint64_t nowMs = GetTickCount64();
                    if (nowMs - lastPrioMs >= 5000ULL) {
                        lastPrioMs = nowMs;
                        if (GetPriorityClass(hProc) != HIGH_PRIORITY_CLASS) SetPriorityClass(hProc, HIGH_PRIORITY_CLASS);
                    }
                    Sleep(250);
                }
                paidWd.stopAndRevert(false, true);
            }
            if (hProc) { CloseHandle(hProc); hProc = NULL; }
            break;
        }

        SignedReleaseManifest otaRel{};
        bool otaAvailable = TryConsumeVerifiedOtaUpdate(otaRel, 0u);
        ClientInventory latestInv = DiscoverClients();
        bool showToggleF = hasLiveProc && activePlan.showInteractivePipelineToggle;
        std::atomic<bool> stopPrioGuard{false};
        std::atomic<bool> gameExitedBg{false};
        std::atomic<bool> leaseInterrupted{false};
        struct PrioGuardCtx {
            HANDLE hp;
            std::atomic<bool>* stop;
            PaidLeaseWatchdogController* paidWd;
            std::atomic<bool>* leaseInterrupted;
            std::atomic<bool>* gameExitedBg;
        } pgCtx{ hProc, &stopPrioGuard, &paidWd, &leaseInterrupted, &gameExitedBg };
        HANDLE hGuardThread = NULL;
        if (hasLiveProc) {
            hGuardThread = CreateThread(NULL, 0, [](LPVOID p) -> DWORD {
                auto* ctx = static_cast<PrioGuardCtx*>(p);
                uint64_t lastPrioMs = GetTickCount64();
                while (!ctx->stop->load()) {
                    if (!ctx->hp || WaitForSingleObject(ctx->hp, 0) != WAIT_TIMEOUT) {
                        ctx->gameExitedBg->store(true);
                        break;
                    }
                    if (ctx->paidWd && ctx->paidWd->isActive()) {
                        PaidLeaseTickResult pr = ctx->paidWd->tick();
                        if (pr.gameExited) {
                            ctx->gameExitedBg->store(true);
                            break;
                        }
                        if (pr.superseded || pr.transfersLocked || pr.revoked || pr.offlineExpired) {
                            ctx->paidWd->stopAndRevert(false, false);
                            if (pr.revoked) DeleteLicenseReceiptAllSlots();
                            ctx->leaseInterrupted->store(true);
                            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                            if (pr.superseded) {
                                ConPrint("\n  [!] License moved to another PC. Blitz reverted safely to 60 FPS.\n");
                            } else if (pr.transfersLocked) {
                                ConPrint("\n  [!] Transfers locked on this key (support@cr1m.net). Blitz reverted safely to 60 FPS.\n");
                            } else if (pr.revoked) {
                                ConPrint("\n  [X] License key revoked. Blitz reverted safely to 60 FPS.\n");
                            } else {
                                ConPrint("\n  [!] Lost cr1m.net connection; Blitz reverted safely to 60 FPS.\n");
                            }
                            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                            break;
                        }
                    }
                    uint64_t nowMs = GetTickCount64();
                    if (nowMs - lastPrioMs >= 5000ULL) {
                        lastPrioMs = nowMs;
                        if (GetPriorityClass(ctx->hp) != HIGH_PRIORITY_CLASS) SetPriorityClass(ctx->hp, HIGH_PRIORITY_CLASS);
                    }
                    for (int k = 0; k < 10 && !ctx->stop->load(); ++k) Sleep(100);
                }
                return 0;
            }, &pgCtx, 0, NULL);
        }

        bool wantExit = false;
        HANDLE hStdIn = GetStdHandle(STD_INPUT_HANDLE);
        DWORD conMode = 0;
        bool isRealConsoleIn = (hStdIn && hStdIn != INVALID_HANDLE_VALUE && GetConsoleMode(hStdIn, &conMode) != 0);

        while (true) {
            if (gameExitedBg.load() || leaseInterrupted.load()) {
                wantExit = true;
                break;
            }
            ConPrint(TR("  ENTER / Q = revert & close | M / S / W = switch client | G = Modern UI",
                        "  ENTER / Q = \xD0\xB7\xD0\xB0\xD0\xBA\xD1\x80\xD1\x8B\xD1\x82\xD1\x8C | M / S / W = \xD0\xBA\xD0\xBB\xD0\xB8\xD0\xB5\xD0\xBD\xD1\x82 | G = \xD0\xA1\xD0\xBE\xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xBD\xD1\x8B\xD0\xB9 UI"));
            if (otaAvailable) ConPrint(" | U = update");
            if (showToggleF) ConPrint(" | F = DX11");
            ConPrint(": ");

            std::string cmd;
            if (isRealConsoleIn && hasLiveProc) {
                bool gotLine = false;
                while (!gotLine) {
                    if (gameExitedBg.load() || leaseInterrupted.load()) {
                        wantExit = true;
                        break;
                    }
                    DWORD numEv = 0;
                    if (GetNumberOfConsoleInputEvents(hStdIn, &numEv) && numEv > 0) {
                        INPUT_RECORD ir{};
                        DWORD readEv = 0;
                        if (PeekConsoleInputW(hStdIn, &ir, 1, &readEv) && readEv > 0) {
                            bool isRealCharKey = (ir.EventType == KEY_EVENT &&
                                                  ir.Event.KeyEvent.bKeyDown &&
                                                  ir.Event.KeyEvent.uChar.UnicodeChar != 0);
                            if (isRealCharKey) {
                                if (!std::getline(std::cin, cmd)) { wantExit = true; break; }
                                gotLine = true;
                                break;
                            } else {
                                ReadConsoleInputW(hStdIn, &ir, 1, &readEv);
                            }
                        }
                    }
                    Sleep(150);
                }
                if (wantExit) break;
            } else {
                if (!std::getline(std::cin, cmd)) { wantExit = true; break; }
            }
            std::string t = Trim(cmd);
            if (t.empty()) { wantExit = true; break; }
            std::string u = ToUpperAscii(t);
            if (u[0] == 'Q') { wantExit = true; break; }

            bool pickG = (u[0] == 'G' || t.find("\xD0\x9F") == 0 || t.find("\xD0\xBF") == 0);
            if (pickG) {
                cfg.classicConsoleMode = false;
                SaveUserPrefs(cfg);
                stopPrioGuard.store(true);
                if (hGuardThread) { WaitForSingleObject(hGuardThread, INFINITE); CloseHandle(hGuardThread); hGuardThread = NULL; }
                paidWd.stopAndRevert(false, true);
                if (hProc) { CloseHandle(hProc); hProc = NULL; }
                proof->revoke();
                releaseSingleInstMutex();
                ReleaseHighResTimerPeriod();
                SetThreadExecutionState(ES_CONTINUOUS);
                RelaunchSelfWithArgs(L"--gui", false);
                return 0;
            }
            if ((u[0] == 'U' || t.find("\xD0\x93") == 0 || t.find("\xD0\xB3") == 0) && otaAvailable) {
                stopPrioGuard.store(true);
                if (hGuardThread) { WaitForSingleObject(hGuardThread, INFINITE); CloseHandle(hGuardThread); hGuardThread = NULL; }
                paidWd.stopAndRevert(false, true);
                releaseSingleInstMutex();
                if (PerformVerifiedOtaUpdate(otaRel, true)) {
                    lastExitCode = 0;
                    wantExit = true;
                    break;
                }
                lastExitCode = 1;
                wantExit = true;
                break;
            }
            if (showToggleF && (u[0] == 'F' || t.find("\xD0\x90") == 0 || t.find("\xD0\xB0") == 0)) {
                sessionPipelineOverride = (activePlan.effectivePipeline == PipelineMode::OsFlipUpgrade) ? "FLIP" : "OS_UPGRADE";
                nextSelectedStore = selectedStore.empty() ? (is64 ? "MSSTORE" : "STEAM") : selectedStore;
                forceRelaunchSelected = true;
                relaunchOldPid = pid;
                relaunchFallbackExe = liveExePath;
                break;
            }
            if (u[0] == 'M' && latestInv.hasMs) { nextSelectedStore = "MSSTORE"; break; }
            if (u[0] == 'S' && (!latestInv.steamExe.empty() || latestInv.pidSteam)) { nextSelectedStore = "STEAM"; break; }
            if (u[0] == 'W' && (!latestInv.wgcExe.empty() || latestInv.pidWgc)) { nextSelectedStore = "WGC"; break; }
        }

        stopPrioGuard.store(true);
        if (hGuardThread) { WaitForSingleObject(hGuardThread, INFINITE); CloseHandle(hGuardThread); }
        paidWd.stopAndRevert(false, true);
        if (hProc) { CloseHandle(hProc); hProc = NULL; }
        if (wantExit) break;
    }

    proof->revoke();
    releaseSingleInstMutex();
    ReleaseHighResTimerPeriod();
    SetThreadExecutionState(ES_CONTINUOUS);
    return lastExitCode;
}

} // namespace cr1m
