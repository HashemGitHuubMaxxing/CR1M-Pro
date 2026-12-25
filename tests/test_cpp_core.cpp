// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/app_controller.hpp"
#include "cr1m/clients.hpp"
#include "cr1m/config.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/trial.hpp"
#include "cr1m/util.hpp"
#include "cr1m/vrr.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

static int gFails = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "  [FAIL] %s (line %d)\n", msg, __LINE__); \
        ++gFails; \
    } else { \
        std::printf("  [PASS] %s\n", msg); \
    } \
} while (0)

static void TestPrefsRoundTripAndFingerprint() {
    std::printf("--- TestPrefsRoundTripAndFingerprint ---\n");
    fs::path tmpRoot = fs::temp_directory_path() / "cr1m_v27_unit_prefs";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::path exeDir = tmpRoot / "exe";
    fs::path appDir = tmpRoot / "appdata";
    fs::create_directories(exeDir, ec);
    fs::create_directories(appDir, ec);

    std::string stockCfg =
        "# CR1M Pro Mod v2.7.0 Configuration\n"
        "TargetFPS=AUTO\n"
        "Store=AUTO\n"
        "AutoEnableVRR=ASK\n"
        "Language=AUTO\n"
        "DisplayPipeline=AUTO\n"
        "PacerMode=AUTO\n";
    cr1m::WriteFileUtf8W((exeDir / "config.txt").wstring(), stockCfg);

    cr1m::ModConfig saved{};
    saved.targetFpsOverride = 144;
    saved.store = "STEAM";
    saved.autoVrr = "YES";
    saved.language = "FR";
    saved.displayPipeline = "FLIP";
    saved.pacerMode = "HYBRID";
    saved.theme = "LIGHT";
    saved.textSize = "LARGE";
    saved.detectedCountry = "FR";
    saved.trayLeftClick = "OPEN";
    saved.minimizeOnClose = false;
    saved.startWithWindows = true;
    saved.classicConsoleMode = true;

    CHECK(cr1m::SaveUserPrefs(saved, appDir.string(), (exeDir / "config.txt").string()),
          "SaveUserPrefs writes atomically and mirrors config.txt");

    std::string mirrored;
    CHECK(cr1m::ReadFileUtf8W((exeDir / "config.txt").wstring(), mirrored), "Mirrored config.txt readable");
    CHECK(mirrored.find("# CR1M Pro Mod v2.7.0 Configuration") != std::string::npos, "Comments preserved in config.txt");
    CHECK(mirrored.find("Store=STEAM") != std::string::npos, "Store mirrored to config.txt");
    CHECK(mirrored.find("DisplayPipeline=FLIP") != std::string::npos, "DisplayPipeline=FLIP mirrored to config.txt");
    CHECK(mirrored.find("Language=FR") != std::string::npos, "Language=FR mirrored to config.txt");
    CHECK(mirrored.find("ClassicConsole=YES") != std::string::npos, "ClassicConsole mirrored to config.txt");

    cr1m::ModConfig loaded = cr1m::LoadEffectiveConfig(exeDir.string(), appDir.string());
    CHECK(loaded.targetFpsOverride == 144, "TargetFPS round-trip == 144");
    CHECK(loaded.store == "STEAM", "Store round-trip == STEAM");
    CHECK(loaded.autoVrr == "YES", "AutoEnableVRR round-trip == YES");
    CHECK(loaded.language == "FR", "Language round-trip == FR");
    CHECK(loaded.displayPipeline == "FLIP", "DisplayPipeline round-trip == FLIP");
    CHECK(loaded.pacerMode == "HYBRID", "PacerMode round-trip == HYBRID");
    CHECK(loaded.theme == "LIGHT", "Theme round-trip == LIGHT");
    CHECK(loaded.textSize == "LARGE", "TextSize round-trip == LARGE");
    CHECK(loaded.detectedCountry == "FR", "DetectedCountry round-trip == FR");
    CHECK(loaded.trayLeftClick == "OPEN", "TrayLeftClick round-trip == OPEN");
    CHECK(loaded.minimizeOnClose == false, "MinimizeOnClose round-trip == false");
    CHECK(loaded.classicConsoleMode == true, "ClassicConsole round-trip == true");

    // Verify Language=AUTO stays AUTO even if legacy language.cfg previously existed
    saved.language = "AUTO";
    CHECK(cr1m::SaveUserPrefs(saved, appDir.string(), (exeDir / "config.txt").string()),
          "SaveUserPrefs with Language=AUTO succeeds");
    cr1m::ModConfig loadedAuto = cr1m::LoadEffectiveConfig(exeDir.string(), appDir.string());
    CHECK(loadedAuto.language == "AUTO", "Language=AUTO stays AUTO cleanly");

    // Simulate extracting a fresh stock ZIP config.txt over the folder: saved UI prefs MUST NOT reset!
    cr1m::WriteFileUtf8W((exeDir / "config.txt").wstring(), stockCfg + "\n# fresh v2.7.1 zip\n");
    cr1m::ModConfig afterZip = cr1m::LoadEffectiveConfig(exeDir.string(), appDir.string());
    CHECK(afterZip.store == "STEAM" && afterZip.theme == "LIGHT" && afterZip.textSize == "LARGE" && afterZip.classicConsoleMode == true,
          "Fresh stock ZIP config.txt does NOT wipe saved ui_prefs.cfg");

    // Manual non-stock aliases in config.txt (AutoEnableVRR=ON, DisplayPipeline=DX11_NATIVE) are adopted
    std::string manualCfg = stockCfg + "Store=WGC\nAutoEnableVRR=ON\nDisplayPipeline=DX11_NATIVE\nLanguage=TR\n";
    cr1m::WriteFileUtf8W((exeDir / "config.txt").wstring(), manualCfg);
    cr1m::ModConfig afterManual = cr1m::LoadEffectiveConfig(exeDir.string(), appDir.string());
    CHECK(afterManual.store == "WGC", "Manual Store=WGC adopted");
    CHECK(afterManual.autoVrr == "YES", "Manual AutoEnableVRR=ON normalized to YES");
    CHECK(afterManual.displayPipeline == "FLIP", "Manual DisplayPipeline=DX11_NATIVE normalized to FLIP");
    CHECK(afterManual.language == "TR", "Manual Language=TR adopted");

    fs::remove_all(tmpRoot, ec);
}

static void TestCountryToLanguageMapping() {
    std::printf("--- TestCountryToLanguageMapping ---\n");
    CHECK(cr1m::MapCountryCodeToLang("FR") == cr1m::UiLang::FR, "FR -> French");
    CHECK(cr1m::MapCountryCodeToLang("TR") == cr1m::UiLang::TR, "TR -> Turkish");
    CHECK(cr1m::MapCountryCodeToLang("PL") == cr1m::UiLang::PL, "PL -> Polish");
    CHECK(cr1m::MapCountryCodeToLang("SA") == cr1m::UiLang::AR, "SA -> Arabic");
    CHECK(cr1m::MapCountryCodeToLang("EG") == cr1m::UiLang::AR, "EG -> Arabic");
    CHECK(cr1m::MapCountryCodeToLang("AE") == cr1m::UiLang::AR, "AE -> Arabic");
    CHECK(cr1m::MapCountryCodeToLang("RU") == cr1m::UiLang::RU, "RU -> Russian");
    CHECK(cr1m::MapCountryCodeToLang("KZ") == cr1m::UiLang::RU, "KZ -> Russian");
    CHECK(cr1m::MapCountryCodeToLang("US") == cr1m::UiLang::EN, "US -> English");
    CHECK(cr1m::MapCountryCodeToLang("DE") == cr1m::UiLang::EN, "DE -> English fallback");
    CHECK(cr1m::MapCountryCodeToLang("CA", cr1m::UiLang::FR) == cr1m::UiLang::FR, "CA with FR OS locale -> French");
    CHECK(cr1m::MapCountryCodeToLang("CA", cr1m::UiLang::EN) == cr1m::UiLang::EN, "CA with EN OS locale -> English");
    CHECK(std::string(cr1m::UiLangToCode(cr1m::UiLang::AR)) == "AR", "UiLangToCode(AR) == AR");
    CHECK(cr1m::UiLangFromCode("pl") == cr1m::UiLang::PL, "UiLangFromCode(pl) == PL");
}

static void TestVpnDetectionAndEnglishDefault() {
    std::printf("--- TestVpnDetectionAndEnglishDefault ---\n");

    // 1. Standard physical NIC must NOT match VPN
    cr1m::VpnAdapterSample lan{};
    lan.ifType = 6; // ETHERNET
    lan.operUp = true;
    lan.hasUnicastIp = true;
    lan.hasDefaultRoute = true;
    lan.hasGateway = true;
    lan.friendlyName = "Ethernet 2";
    lan.description = "Realtek PCIe 2.5GbE Family Controller";
    CHECK(!cr1m::IsVpnAdapterMatch(lan), "Physical Realtek Ethernet is NOT classified as VPN");

    // 2. Hyper-V / WSL / VMware / Teredo built-in adapters must NOT trigger false positive
    cr1m::VpnAdapterSample hyperv = lan;
    hyperv.friendlyName = "vEthernet (Default Switch)";
    hyperv.description = "Hyper-V Virtual Ethernet Adapter";
    CHECK(!cr1m::IsVpnAdapterMatch(hyperv), "Hyper-V vEthernet is NOT classified as VPN");

    cr1m::VpnAdapterSample teredo{};
    teredo.ifType = 131; // TUNNEL
    teredo.operUp = true;
    teredo.hasUnicastIp = true;
    teredo.hasDefaultRoute = true;
    teredo.friendlyName = "Teredo";
    teredo.description = "Microsoft Teredo Tunneling Adapter";
    CHECK(!cr1m::IsVpnAdapterMatch(teredo), "Microsoft Teredo Tunneling Adapter is NOT classified as VPN");

    // 3. WireGuard / NordLynx / OpenVPN / WARP / Clash TUN / Windows IKEv2 PPP MUST match VPN
    cr1m::VpnAdapterSample wg{};
    wg.ifType = 53; // PROP_VIRTUAL
    wg.operUp = true;
    wg.hasUnicastIp = true;
    wg.hasDefaultRoute = true;
    wg.friendlyName = "NordLynx";
    wg.description = "Wintun Userspace Tunnel";
    CHECK(cr1m::IsVpnAdapterMatch(wg), "Active WireGuard/NordLynx Wintun adapter matches VPN");

    cr1m::VpnAdapterSample wgDown = wg;
    wgDown.operUp = false;
    CHECK(!cr1m::IsVpnAdapterMatch(wgDown), "Disconnected VPN adapter (operUp=false) is NOT active VPN");

    cr1m::VpnAdapterSample ovpn{};
    ovpn.ifType = 6;
    ovpn.operUp = true;
    ovpn.hasUnicastIp = true;
    ovpn.friendlyName = "OpenVPN TAP";
    ovpn.description = "TAP-Windows Adapter V9";
    CHECK(cr1m::IsVpnAdapterMatch(ovpn), "Active OpenVPN TAP-Windows adapter matches VPN");

    cr1m::VpnAdapterSample ppp{};
    ppp.ifType = 23; // PPP
    ppp.operUp = true;
    ppp.hasUnicastIp = true;
    ppp.hasDefaultRoute = true;
    ppp.friendlyName = "Work Connection";
    ppp.description = "WAN Miniport (IKEv2)";
    CHECK(cr1m::IsVpnAdapterMatch(ppp), "Active Windows IKEv2 PPP adapter with default route matches VPN");

    cr1m::VpnAdapterSample genericTun{};
    genericTun.ifType = 53;
    genericTun.operUp = true;
    genericTun.hasUnicastIp = true;
    genericTun.hasDefaultRoute = true;
    genericTun.friendlyName = "CustomTunnel0";
    genericTun.description = "Unknown Custom Virtual Adapter";
    CHECK(cr1m::IsVpnAdapterMatch(genericTun), "Unknown virtual tunnel carrying default route matches VPN");

    // 4. Mesh LAN (Tailscale/ZeroTier) without default route is NOT VPN, WITH exit-node default route IS VPN
    cr1m::VpnAdapterSample tsLan{};
    tsLan.ifType = 53;
    tsLan.operUp = true;
    tsLan.hasUnicastIp = true;
    tsLan.hasDefaultRoute = false;
    tsLan.friendlyName = "Tailscale";
    tsLan.description = "Tailscale Tunnel";
    CHECK(!cr1m::IsVpnAdapterMatch(tsLan), "Tailscale LAN-only mesh without exit node is NOT classified as VPN");
    tsLan.hasDefaultRoute = true;
    CHECK(cr1m::IsVpnAdapterMatch(tsLan), "Tailscale with active exit-node default route IS classified as VPN");

    // 5. ResolveUiLanguageSilent: VPN=true on AUTO defaults to EN even with cached non-EN country
    cr1m::ResolveUiLanguageSilent("AUTO", "", false, "FR", /*vpnActive=*/true);
    CHECK(cr1m::GetUiLang() == cr1m::UiLang::EN, "AUTO + cached FR + VPN=true defaults to English");

    cr1m::ResolveUiLanguageSilent("AUTO", "", false, "RU", /*vpnActive=*/true);
    CHECK(cr1m::GetUiLang() == cr1m::UiLang::EN, "AUTO + cached RU + VPN=true defaults to English");

    cr1m::ResolveUiLanguageSilent("AUTO", "", false, "FR", /*vpnActive=*/false);
    CHECK(cr1m::GetUiLang() == cr1m::UiLang::FR, "AUTO + cached FR + VPN=false resolves to French");

    // 6. Explicit manual selection or CLI flag STILL overrides VPN default cleanly
    cr1m::ResolveUiLanguageSilent("TR", "", false, "US", /*vpnActive=*/true);
    CHECK(cr1m::GetUiLang() == cr1m::UiLang::TR, "Manual Settings Language=TR overrides VPN default");

    cr1m::ResolveUiLanguageSilent("AUTO", "PL", false, "US", /*vpnActive=*/true);
    CHECK(cr1m::GetUiLang() == cr1m::UiLang::PL, "Explicit --lang=PL overrides VPN default");
}

static void TestStartupShortcutOptInAndTempGuard() {
    std::printf("--- TestStartupShortcutOptInAndTempGuard ---\n");
    fs::path tmpRoot = fs::temp_directory_path() / "cr1m_v27_unit_startup";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpRoot, ec);

    std::wstring tempExe = (tmpRoot / "CR1M Pro.exe").wstring();
    CHECK(!cr1m::SetWindowsStartupEnabled(true, tempExe, tmpRoot.wstring()),
          "SetWindowsStartupEnabled refuses executable inside Temp folder");
    CHECK(!cr1m::IsWindowsStartupEnabled(tmpRoot.wstring()),
          "Startup shortcut not created for Temp exe");

    std::wstring realExe = L"C:\\Games\\CR1M Pro\\CR1M Pro.exe";
    CHECK(cr1m::SetWindowsStartupEnabled(true, realExe, tmpRoot.wstring()),
          "SetWindowsStartupEnabled creates Startup Folder .lnk for normal path");
    CHECK(cr1m::IsWindowsStartupEnabled(tmpRoot.wstring()),
          "IsWindowsStartupEnabled detects created .lnk");
    CHECK(cr1m::SetWindowsStartupEnabled(false, realExe, tmpRoot.wstring()),
          "SetWindowsStartupEnabled(false) deletes .lnk cleanly");
    CHECK(!cr1m::IsWindowsStartupEnabled(tmpRoot.wstring()),
          "IsWindowsStartupEnabled returns false after removal");

    fs::remove_all(tmpRoot, ec);
}

static void TestPreferredClientResolution() {
    std::printf("--- TestPreferredClientResolution ---\n");
    cr1m::ClientInventory inv{};
    inv.hasMs = true;
    inv.steamExe = L"C:\\Steam\\wotblitz.exe";

    auto r1 = cr1m::ResolvePreferredClientChoice("STEAM", inv);
    CHECK(r1.targetStore == "STEAM" && !r1.needsUserChoice && !r1.missingSavedPreferred,
          "Saved installed STEAM resolves directly");

    auto r2 = cr1m::ResolvePreferredClientChoice("WGC", inv);
    CHECK(r2.missingSavedPreferred && r2.needsUserChoice && r2.targetStore.empty(),
          "Uninstalled saved preferred WGC flags missingSavedPreferred and requests UI choice");

    auto r3 = cr1m::ResolvePreferredClientChoice("AUTO", inv);
    CHECK(r3.needsUserChoice && !r3.missingSavedPreferred,
          "AUTO with 2 installed and none running requests UI choice");

    cr1m::ClientInventory single{};
    single.steamExe = L"C:\\Steam\\wotblitz.exe";
    auto r4 = cr1m::ResolvePreferredClientChoice("AUTO", single);
    CHECK(r4.targetStore == "STEAM" && !r4.needsUserChoice,
          "AUTO with 1 installed selects it automatically");
}

static void TestTrialWatchdogIdleAndIdempotentStop() {
    std::printf("--- TestTrialWatchdogIdleAndIdempotentStop ---\n");
    cr1m::TrialWatchdogController wd;
    CHECK(!wd.isActive(), "Idle TrialWatchdogController starts inactive");
    auto t = wd.tick();
    CHECK(!t.expired && !t.gameExited && t.usedSec == 0,
          "Idle tick burns zero trial seconds while sitting in tray");
    wd.stopAndRevert(true, false);
    wd.stopAndRevert(true, false);
    CHECK(!wd.isActive(), "Idempotent double stopAndRevert succeeds safely");
}

static void TestGpuShorteningAndSnapshotJson() {
    std::printf("--- TestGpuShorteningAndSnapshotJson ---\n");
    cr1m::VrrAuditResult vr{};
    vr.renderGpuName = "NVIDIA GeForce RTX 4070 Laptop GPU";
    CHECK(cr1m::FormatShortRenderGpuName(vr) == "RTX 4070 Laptop", "Shortens NVIDIA GeForce RTX 4070 Laptop GPU");

    vr.renderGpuName = "AMD Radeon(TM) RX 7800 XT";
    CHECK(cr1m::FormatShortRenderGpuName(vr) == "RX 7800 XT", "Shortens AMD Radeon RX 7800 XT");

    DWORD pMs = 99, pSt = 99, pWg = 99;
    cr1m::ScanRunningWotbPids(pMs, pSt, pWg);
    CHECK(pMs != 99 && pSt != 99 && pWg != 99, "Single-pass ScanRunningWotbPids executes cleanly");

    cr1m::UiSnapshot s{};
    s.phase = cr1m::AppPhase::Ready;
    s.authState = cr1m::AuthProbeState::Licensed;
    s.lang = cr1m::UiLang::AR;
    s.preferredClient = "MSSTORE";
    s.cfg.textSize = "LARGE";
    s.cfg.detectedCountry = "SA";
    s.cfg.classicConsoleMode = false;
    std::string j = cr1m::SerializeSnapshotJson(s);
    CHECK(j.find("\"phase\":\"Ready\"") != std::string::npos &&
          j.find("\"lang\":\"AR\"") != std::string::npos &&
          j.find("\"textSize\":\"LARGE\"") != std::string::npos &&
          j.find("\"detectedCountry\":\"SA\"") != std::string::npos &&
          j.find("\"classicConsoleMode\":false") != std::string::npos &&
          j.find("\"preferredClient\":\"MSSTORE\"") != std::string::npos,
          "SerializeSnapshotJson outputs valid structured fields including 6-lang and textSize");
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--check-live-vpn") {
        bool vpn = cr1m::DetectActiveVpn();
        cr1m::ResolveUiLanguageSilent("AUTO", "", false, "FR", vpn);
        std::printf("LIVE_VPN=%d RESOLVED_LANG=%s\n",
                    vpn ? 1 : 0, cr1m::UiLangToCode(cr1m::GetUiLang()));
        return 0;
    }
    TestPrefsRoundTripAndFingerprint();
    TestCountryToLanguageMapping();
    TestVpnDetectionAndEnglishDefault();
    TestStartupShortcutOptInAndTempGuard();
    TestPreferredClientResolution();
    TestTrialWatchdogIdleAndIdempotentStop();
    TestGpuShorteningAndSnapshotJson();
    if (gFails > 0) {
        std::fprintf(stderr, "\n=== C++ CORE TESTS FAILED (%d failures) ===\n", gFails);
        return 1;
    }
    std::printf("\n=== ALL C++ CORE TESTS PASSED ===\n");
    return 0;
}
