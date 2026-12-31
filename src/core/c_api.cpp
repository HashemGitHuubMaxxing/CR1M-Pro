// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/c_api.h"
#include "cr1m/app_controller.hpp"
#include "cr1m/build_config.hpp"
#include "cr1m/cli_runner.hpp"
#include "cr1m/config.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/util.hpp"
#include "cr1m/win_runtime.hpp"

#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

struct Cr1mEngine {
    cr1m::AppController controller;
};

namespace {

char* DupUtf8(const std::string& s) {
    char* p = static_cast<char*>(std::malloc(s.size() + 1));
    if (!p) return nullptr;
    std::memcpy(p, s.data(), s.size());
    p[s.size()] = '\0';
    return p;
}

cr1m::StartupOptions ParseStartupJson(const char* json) {
    cr1m::StartupOptions o{};
    if (!json || !*json) return o;
    std::string s(json);
    cr1m::JsonExtractBoolField(s, "noOta", o.noOta);
    cr1m::JsonExtractBoolField(s, "resetLang", o.resetLang);
    cr1m::JsonExtractBoolField(s, "startMinimized", o.startMinimized);
    cr1m::JsonExtractBoolField(s, "quickLaunch", o.quickLaunch);
    cr1m::JsonExtractBoolField(s, "trialJustEnded", o.trialJustEnded);
    cr1m::JsonExtractStringField(s, "trialStoreHint", o.trialStoreHint);
    cr1m::JsonExtractStringField(s, "cliStore", o.cliStore);
    cr1m::JsonExtractStringField(s, "cliLang", o.cliLang);
    cr1m::JsonExtractStringField(s, "cliPipeline", o.cliPipeline);
    cr1m::JsonExtractStringField(s, "cliPacer", o.cliPacer);
    return o;
}

cr1m::ModConfig ParsePrefsJson(const char* json, const cr1m::ModConfig& base) {
    cr1m::ModConfig cfg = base;
    if (!json || !*json) return cfg;
    std::string s(json);
    uint64_t fps = 0;
    if (cr1m::JsonExtractUint64Field(s, "targetFpsOverride", fps)) {
        cfg.targetFpsOverride = (fps >= static_cast<uint64_t>(cr1m::kMinTargetFps) &&
                                 fps <= static_cast<uint64_t>(cr1m::kMaxTargetFps))
            ? static_cast<int>(fps) : 0;
    }
    cfg.smoothVrrCap = true;
    std::string v;
    if (cr1m::JsonExtractStringField(s, "store", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "AUTO" || u == "MSSTORE" || u == "STEAM" || u == "WGC") cfg.store = u;
    }
    if (cr1m::JsonExtractStringField(s, "autoVrr", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "ON") u = "YES";
        else if (u == "OFF") u = "NO";
        if (u == "ASK" || u == "YES" || u == "NO") cfg.autoVrr = u;
    }
    if (cr1m::JsonExtractStringField(s, "language", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "AUTO" || cr1m::IsValidExplicitLangCode(u)) cfg.language = u;
    }
    if (cr1m::JsonExtractStringField(s, "displayPipeline", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "DX11" || u == "DX11_NATIVE") u = "FLIP";
        else if (u == "OS") u = "OS_UPGRADE";
        if (u == "AUTO" || u == "FLIP" || u == "OS_UPGRADE") cfg.displayPipeline = u;
    }
    if (cr1m::JsonExtractStringField(s, "pacerMode", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "AUTO" || u == "HYBRID" || u == "SPIN") cfg.pacerMode = u;
    }
    if (cr1m::JsonExtractStringField(s, "theme", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "AUTO" || u == "DARK" || u == "LIGHT") cfg.theme = u;
    }
    if (cr1m::JsonExtractStringField(s, "textSize", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "COMPACT" || u == "NORMAL" || u == "LARGE") cfg.textSize = u;
    }
    if (cr1m::JsonExtractStringField(s, "trayLeftClick", v)) {
        std::string u = cr1m::ToUpperAscii(v);
        if (u == "LAUNCH" || u == "OPEN") cfg.trayLeftClick = u;
    }
    cr1m::JsonExtractBoolField(s, "minimizeOnClose", cfg.minimizeOnClose);
    cr1m::JsonExtractBoolField(s, "startWithWindows", cfg.startWithWindows);
    cr1m::JsonExtractBoolField(s, "classicConsoleMode", cfg.classicConsoleMode);
    uint64_t winW = 0, winH = 0;
    if (cr1m::JsonExtractUint64Field(s, "windowWidth", winW) && (winW == 0 || (winW >= 360 && winW <= 7680))) {
        cfg.windowWidth = static_cast<int>(winW);
    }
    if (cr1m::JsonExtractUint64Field(s, "windowHeight", winH) && (winH == 0 || (winH >= 440 && winH <= 4320))) {
        cfg.windowHeight = static_cast<int>(winH);
    }
    cr1m::JsonExtractBoolField(s, "windowMaximized", cfg.windowMaximized);
    return cfg;
}

} // namespace

extern "C" {

int cr1m_should_launch_classic_console(void) {
    cr1m::ModConfig cfg = cr1m::LoadEffectiveConfig();
    return cfg.classicConsoleMode ? 1 : 0;
}

int cr1m_run_legacy_cli(int argc, char** argv) {
    return cr1m::RunLegacyCliMode(argc, argv);
}

void cr1m_relaunch_self_with_args(const char* utf8Args, int withConsole) {
    std::wstring wargs = utf8Args ? cr1m::Utf8ToWide(utf8Args) : L"";
    cr1m::RelaunchSelfWithArgs(wargs, withConsole != 0);
}

const char* cr1m_mod_version(void) {
    return cr1m::kModVersion;
}

Cr1mEngine* cr1m_engine_create(void* notifyHwnd,
                               uint32_t stateMsg,
                               uint32_t otaExitMsg,
                               uint32_t relaunchCmdMsg,
                               const char* startupJsonUtf8) {
    cr1m::SetHeadlessSilentConsole(true);
    if (!cr1m::runtime::InitWinApis()) {
        return nullptr;
    }
    auto* eng = new (std::nothrow) Cr1mEngine();
    if (!eng) return nullptr;
    cr1m::StartupOptions opts = ParseStartupJson(startupJsonUtf8);
    eng->controller.start(reinterpret_cast<HWND>(notifyHwnd),
                          stateMsg, otaExitMsg, relaunchCmdMsg, opts);
    return eng;
}

void cr1m_engine_destroy(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.stopAndRevertSync();
    delete eng;
}

void cr1m_engine_emergency_revert(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.emergencyRevertSync();
}

char* cr1m_engine_get_snapshot_json(Cr1mEngine* eng) {
    if (!eng) return nullptr;
    return DupUtf8(eng->controller.getSnapshotJson());
}

void cr1m_free_string(char* ptr) {
    std::free(ptr);
}

void cr1m_engine_set_window_visible(Cr1mEngine* eng, int visible) {
    if (!eng) return;
    eng->controller.setWindowVisible(visible != 0);
}

void cr1m_engine_activate_preferred(Cr1mEngine* eng, int fromTrayClick) {
    if (!eng) return;
    eng->controller.requestActivatePreferred(fromTrayClick != 0);
}

void cr1m_engine_launch_client(Cr1mEngine* eng, const char* storeUtf8, int forceRelaunch) {
    if (!eng || !storeUtf8) return;
    eng->controller.requestLaunchOrSwitchClient(std::string(storeUtf8), forceRelaunch != 0);
}

void cr1m_engine_set_preferred_client(Cr1mEngine* eng, const char* storeUtf8) {
    if (!eng || !storeUtf8) return;
    eng->controller.requestSetPreferredClient(std::string(storeUtf8));
}

void cr1m_engine_submit_license_key(Cr1mEngine* eng, const char* rawKeyUtf8, int confirmSpoofer) {
    if (!eng || !rawKeyUtf8) return;
    eng->controller.requestSubmitLicenseKey(std::string(rawKeyUtf8), confirmSpoofer != 0);
}

void cr1m_engine_update_prefs_json(Cr1mEngine* eng, const char* prefsJsonUtf8) {
    if (!eng || !prefsJsonUtf8) return;
    cr1m::UiSnapshot cur = eng->controller.getSnapshot();
    cr1m::ModConfig updated = ParsePrefsJson(prefsJsonUtf8, cur.cfg);
    uint64_t prefsSeq = 0;
    cr1m::JsonExtractUint64Field(std::string(prefsJsonUtf8), "prefsSeq", prefsSeq);
    eng->controller.requestUpdatePrefs(updated, prefsSeq);
}

void cr1m_engine_apply_vrr_fix(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestApplyVrrFix();
}

void cr1m_engine_open_gpu_app(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestOpenGpuApp();
}

void cr1m_engine_check_updates(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestCheckUpdates();
}

void cr1m_engine_install_ota(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestInstallOta();
}

void cr1m_engine_relaunch_vanilla(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestRelaunchVanillaStock();
}

void cr1m_engine_relaunch_classic_cmd(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestRelaunchClassicCmd();
}

void cr1m_engine_cancel_launch(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestCancelLaunch();
}

void cr1m_engine_dismiss_banner(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestDismissBanner();
}

void cr1m_engine_refresh(Cr1mEngine* eng) {
    if (!eng) return;
    eng->controller.requestRefreshHardwareAndClients();
}

} // extern "C"
