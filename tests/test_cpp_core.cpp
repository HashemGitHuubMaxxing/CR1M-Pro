// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/app_controller.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/clients.hpp"
#include "cr1m/config.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/install_identity.hpp"
#include "cr1m/pacer.hpp"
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
    saved.targetFpsOverride = 225;
    saved.smoothVrrCap = false; // Ignored: permanently enforced ON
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
    saved.windowWidth = 760;
    saved.windowHeight = 640;
    saved.windowMaximized = true;

    CHECK(cr1m::SaveUserPrefs(saved, appDir.string(), (exeDir / "config.txt").string()),
          "SaveUserPrefs writes atomically and mirrors config.txt");

    std::string mirrored;
    CHECK(cr1m::ReadFileUtf8W((exeDir / "config.txt").wstring(), mirrored), "Mirrored config.txt readable");
    CHECK(mirrored.find("# CR1M Pro Mod v2.7.0 Configuration") != std::string::npos, "Comments preserved in config.txt");
    CHECK(mirrored.find("Store=STEAM") != std::string::npos, "Store mirrored to config.txt");
    CHECK(mirrored.find("TargetFPS=225") != std::string::npos, "TargetFPS=225 mirrored to config.txt");
    CHECK(mirrored.find("SmoothVrrCap=NO") == std::string::npos, "SmoothVrrCap=NO never emitted");
    CHECK(mirrored.find("DisplayPipeline=FLIP") != std::string::npos, "DisplayPipeline=FLIP mirrored to config.txt");
    CHECK(mirrored.find("Language=FR") != std::string::npos, "Language=FR mirrored to config.txt");
    CHECK(mirrored.find("ClassicConsole=YES") != std::string::npos, "ClassicConsole mirrored to config.txt");

    cr1m::ModConfig loaded = cr1m::LoadEffectiveConfig(exeDir.string(), appDir.string());
    CHECK(loaded.targetFpsOverride == 225, "TargetFPS round-trip == 225");
    CHECK(loaded.smoothVrrCap == true, "SmoothVrrCap permanently enforced true");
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
    CHECK(loaded.windowWidth == 760, "WindowWidth round-trip == 760");
    CHECK(loaded.windowHeight == 640, "WindowHeight round-trip == 640");
    CHECK(loaded.windowMaximized == true, "WindowMaximized round-trip == true");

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
    s.authState = cr1m::AuthProbeState::PaidCooldown;
    s.cooldownRetryAfterSec = 43200ULL;
    s.lang = cr1m::UiLang::AR;
    s.preferredClient = "MSSTORE";
    s.cfg.textSize = "LARGE";
    s.cfg.detectedCountry = "SA";
    s.cfg.classicConsoleMode = false;
    s.cfg.windowWidth = 720;
    s.cfg.windowHeight = 600;
    s.cfg.windowMaximized = true;
    std::string j = cr1m::SerializeSnapshotJson(s);
    CHECK(j.find("\"phase\":\"Ready\"") != std::string::npos &&
          j.find("\"smoothVrrCap\":true") != std::string::npos &&
          j.find("\"authState\":\"PaidCooldown\"") != std::string::npos &&
          j.find("\"cooldownRetryAfterSec\":43200") != std::string::npos &&
          j.find("\"windowWidth\":720") != std::string::npos &&
          j.find("\"windowHeight\":600") != std::string::npos &&
          j.find("\"windowMaximized\":true") != std::string::npos &&
          j.find("\"lang\":\"AR\"") != std::string::npos &&
          j.find("\"textSize\":\"LARGE\"") != std::string::npos &&
          j.find("\"detectedCountry\":\"SA\"") != std::string::npos &&
          j.find("\"classicConsoleMode\":false") != std::string::npos &&
          j.find("\"preferredClient\":\"MSSTORE\"") != std::string::npos,
          "SerializeSnapshotJson outputs v2.8 authState, cooldownRetryAfterSec, and window geometry");
}

static void TestInstallIdentityDpapiAndDpop() {
    std::printf("--- TestInstallIdentityDpapiAndDpop ---\n");
    fs::path tmpRoot = fs::temp_directory_path() / "cr1m_v28_unit_identity";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpRoot, ec);

    cr1m::InstallIdentity id1{};
    CHECK(cr1m::LoadOrCreateInstallIdentity(id1, tmpRoot.string()),
          "LoadOrCreateInstallIdentity generates ECDSA P-256 identity and persists DPAPI blob");
    CHECK(id1.isValid(), "Generated InstallIdentity has valid 64-hex installId & 130-hex uncompressed pubkey");
    CHECK(!id1.ephemeral, "DPAPI + file persistence succeeds on Windows");

    // Reloading from same directory must decrypt the exact same installId + pubkey
    cr1m::InstallIdentity id2{};
    CHECK(cr1m::LoadOrCreateInstallIdentity(id2, tmpRoot.string()),
          "Second LoadOrCreateInstallIdentity reloads persisted DPAPI blob");
    CHECK(id2.installId == id1.installId && id2.dpopPubHex == id1.dpopPubHex,
          "Reloaded InstallIdentity matches original installId & dpopPubHex byte for byte");

    // Sign DPoP canonical request and verify with real Windows CNG ECDSA P-256
    std::string nonce;
    CHECK(cr1m::GenerateRandomHex(16, nonce) && nonce.size() == 32, "GenerateRandomHex(16) returns 32 lower hex chars");
    std::string ts = cr1m::FormatUtcIso8601Now();
    CHECK(ts.size() == 20 && ts.back() == 'Z', "FormatUtcIso8601Now outputs valid UTC ISO-8601");

    std::string sigHex;
    const std::string key = "CR1M-TEST-2888-ABCD";
    CHECK(cr1m::SignDpopRequest(id2, "/api/session/start", key, "none", nonce, ts, sigHex),
          "SignDpopRequest produces 64-byte IEEE P1363 ECDSA P-256 signature");
    CHECK(sigHex.size() == 128, "DPoP signature hex length is 128 chars");

    std::string canon = cr1m::BuildDpopCanonicalMessage("/api/session/start", key, id2.installId, "none", nonce, ts);
    std::string expectedCanon = "CR1M-DPOP-V1|/api/session/start|" + key + "|" + id2.installId + "|none|" + nonce + "|" + ts;
    CHECK(canon == expectedCanon, "BuildDpopCanonicalMessage matches CR1M-DPOP-V1 wire format byte for byte");

    // Verify installId == LowerHex(SHA256("CR1M_INSTALL_V1|" + dpopPubHex)) matching worker/sessionHandler.ts
    BYTE idDigest[32]{};
    std::string idMat = "CR1M_INSTALL_V1|" + id2.dpopPubHex;
    CHECK(cr1m::ComputeSha256Bytes(idMat.data(), idMat.size(), idDigest) &&
          cr1m::BytesToLowerHex(idDigest, sizeof(idDigest)) == id2.installId,
          "installId equals SHA256('CR1M_INSTALL_V1|' + dpopPubHex) byte for byte");

    CHECK(cr1m::VerifyDpopSignatureWithPubHex(id2.dpopPubHex, canon, sigHex),
          "CNG ECDSA P-256 verifies DPoP signature against exported 65-byte uncompressed pubkey");

    // Tampered message MUST fail verification
    std::string badCanon = cr1m::BuildDpopCanonicalMessage("/api/session/heartbeat", key, id2.installId, "none", nonce, ts);
    CHECK(!cr1m::VerifyDpopSignatureWithPubHex(id2.dpopPubHex, badCanon, sigHex),
          "DPoP signature fails verification on tampered path");

    // Corrupting the DPAPI file safely triggers fresh keypair regeneration (never crashes)
    cr1m::WriteFileUtf8W((tmpRoot / "install.id").wstring(), "CR1M-ID-V1|deadbeef00112233445566778899aabbccddeeff");
    cr1m::InstallIdentity id3{};
    CHECK(cr1m::LoadOrCreateInstallIdentity(id3, tmpRoot.string()) && id3.isValid() && id3.installId != id1.installId,
          "Corrupted/foreign-PC DPAPI blob safely regenerates a fresh InstallIdentity");

    // Process-wide cache returns identical default InstallIdentity across repeated calls
    cr1m::InstallIdentity defA{}, defB{};
    CHECK(cr1m::LoadOrCreateInstallIdentity(defA) && cr1m::LoadOrCreateInstallIdentity(defB) &&
          defA.isValid() && defA.installId == defB.installId && defA.dpopPubHex == defB.dpopPubHex,
          "Default LoadOrCreateInstallIdentity returns stable cached identity across calls");

    fs::remove_all(tmpRoot, ec);
}

static void TestLegacyKeyExtractionAndPaidLeaseMath() {
    std::printf("--- TestLegacyKeyExtractionAndPaidLeaseMath ---\n");
    std::string k;
    CHECK(cr1m::ExtractLicenseKeyFromSavedText("CR1M-KEY-V3|CR1M-ABCD-2345-WXYZ\n", k) && k == "CR1M-ABCD-2345-WXYZ",
          "Extracts v2.8 CR1M-KEY-V3 saved key");
    CHECK(cr1m::ExtractLicenseKeyFromSavedText("CR1M-V2|CR1M-LEGACY-9999|" + std::string(64, 'a') + "|2026-11-21T00:00:00Z|" + std::string(512, 'b'), k) == false,
          "Rejects invalid 6-char segment in malformed CR1M-V2");
    CHECK(cr1m::ExtractLicenseKeyFromSavedText("CR1M-V2|CR1M-LEGC-2777-AAAA|" + std::string(64, 'a') + "|2026-11-21T00:00:00Z|" + std::string(512, 'b'), k) && k == "CR1M-LEGC-2777-AAAA",
          "Seamlessly extracts plaintext key from legacy v2.6/v2.7 CR1M-V2 offline receipt");
    CHECK(cr1m::ExtractLicenseKeyFromSavedText("  cr1m-port-2888-bbbb \r\n", k) && k == "CR1M-PORT-2888-BBBB",
          "Extracts plaintext portable license.key");

    // Verify BuildLeaseCanonicalMessage byte-for-byte parity with worker/sessionHandler.ts
    std::string leaseMsg = cr1m::BuildLeaseCanonicalMessage(
        "active", "CR1M-TEST-2888-ABCD", std::string(64, 'a'), "0123456789abcdef0123456789abcdef",
        2ULL, 360ULL, "fedcba9876543210fedcba9876543210", "00112233445566778899aabbccddeeff");
    std::string expectedLeaseMsg =
        "CR1M-LEASE-V1|active|CR1M-TEST-2888-ABCD|" + std::string(64, 'a') +
        "|0123456789abcdef0123456789abcdef|2|360|fedcba9876543210fedcba9876543210|00112233445566778899aabbccddeeff";
    CHECK(leaseMsg == expectedLeaseMsg, "BuildLeaseCanonicalMessage matches CR1M-LEASE-V1 wire format byte for byte");

    // Monotonic QPC paid lease math & 15-minute 5xx outage cap
    cr1m::PaidLeaseDeadlineState st{};
    st.qpcFreq = 10000000ULL; // 10 MHz
    uint64_t t0 = 1000ULL * st.qpcFreq;
    cr1m::ApplyPaidLeaseHeartbeatSuccess(st, t0, 360ULL);
    CHECK(st.localLeaseDeadlineQpc == t0 + 360ULL * st.qpcFreq,
          "Initial paid lease deadline set to nowQpc + 360s");
    CHECK(cr1m::ComputePaidCaveLeaseQpc(t0, st.qpcFreq, st.localLeaseDeadlineQpc) == t0 + 25ULL * st.qpcFreq,
          "Cave lease step feeds nowQpc + 25s while deadline is far ahead");
    uint64_t nearEnd = st.localLeaseDeadlineQpc - 10ULL * st.qpcFreq;
    CHECK(cr1m::ComputePaidCaveLeaseQpc(nearEnd, st.qpcFreq, st.localLeaseDeadlineQpc) == st.localLeaseDeadlineQpc,
          "Cave lease clamps strictly to localLeaseDeadlineQpc");

    // Repeated HTTP 5xx server outage grace MUST cap at lastServerOkQpc + 900s (15m)
    for (uint64_t sec = 300ULL; sec <= 1200ULL; sec += 120ULL) {
        cr1m::ApplyPaidLeaseServerOutageGrace(st, t0 + sec * st.qpcFreq, 180ULL, 900ULL);
    }
    CHECK(st.localLeaseDeadlineQpc == t0 + 900ULL * st.qpcFreq,
          "5xx server outage grace strictly caps at 900s (15m) past last verified server heartbeat");
    CHECK(cr1m::ComputePaidLeaseRetryDelaySec(1) == 15ULL &&
          cr1m::ComputePaidLeaseRetryDelaySec(2) == 30ULL &&
          cr1m::ComputePaidLeaseRetryDelaySec(3) == 60ULL &&
          cr1m::ComputePaidLeaseRetryDelaySec(9) == 60ULL,
          "Retry schedule follows +15s / +30s / +60s");

    // Forged CR1M-LEASE-V1 signature MUST be rejected
    auto badLease = cr1m::VerifySignedLeaseStatement(
        "active", "CR1M-TEST-2888-ABCD", std::string(64, 'a'), std::string(32, 'b'),
        1, 360, std::string(32, 'c'), std::string(32, 'd'), std::string(512, 'e'));
    CHECK(!badLease.has_value(), "VerifySignedLeaseStatement rejects forged RSA-2048 signature");

    // PaidLeaseWatchdogController clears session tokens on stopAndRevert even when sendEndSession=false
    cr1m::PaidLeaseWatchdogController pwd;
    CHECK(!pwd.isActive(), "Idle PaidLeaseWatchdogController starts inactive");
    {
        cr1m::AuthSession fakeAuth{};
        fakeAuth.licensed = true;
        fakeAuth.licenseKey = "CR1M-TEST-2888-ABCD";
        fakeAuth.paidSessionId = "0123456789abcdef0123456789abcdef";
        fakeAuth.paidNextNonce = "fedcba9876543210fedcba9876543210";
        cr1m::ModSessionState fakeSess{};
        auto dummyProof = cr1m::ActivateTrialTokenFromPub();
        CHECK(dummyProof.has_value(), "Minted local test AuthProof for watchdog lifecycle test");
        pwd.start(&fakeAuth, &fakeSess, &(*dummyProof), 144u);
        CHECK(pwd.isActive(), "PaidLeaseWatchdogController becomes active after start()");
        pwd.stopAndRevert(true, false);
        CHECK(!pwd.isActive() && fakeAuth.paidSessionId.empty() && fakeAuth.paidNextNonce.empty(),
              "stopAndRevert(sendEndSession=false) clears paidSessionId and paidNextNonce cleanly");
    }
    pwd.stopAndRevert(true, false);
    CHECK(!pwd.isActive(), "Idempotent double stopAndRevert on PaidLeaseWatchdogController");
}

static void TestAppControllerKeyActivationCompletesAfterStart() {
    std::printf("[TEST] AppController key activation completes after start()...\n");
    cr1m::AppController ctrl;
    cr1m::StartupOptions opts{};
    opts.noOta = true;
    opts.cliLang = "EN";
    ctrl.start(NULL, 0, 0, 0, opts);

    // Invalid 18-char key returns InvalidFormat locally without hitting network;
    // must transition keyActivationBusy back to false and populate keyErrorText.
    ctrl.requestSubmitLicenseKey("CR1M-JHVP-CM7B-W9Y", false);

    bool settled = false;
    std::string errText;
    uint64_t deadline = GetTickCount64() + 15000ULL;
    while (GetTickCount64() < deadline) {
        cr1m::UiSnapshot s = ctrl.getSnapshot();
        if (!s.keyActivationBusy && !s.keyErrorText.empty()) {
            settled = true;
            errText = s.keyErrorText;
            break;
        }
        Sleep(50);
    }
    ctrl.stopAndRevertSync();
    CHECK(settled, "AppController::start() keeps lifetime guard alive so KeyActivationDone completes");
    CHECK(errText.find("Invalid format") != std::string::npos,
          "Invalid 18-char key surfaces Invalid format error instead of hanging on Checking...");
}

static void TestHighFpsVrrAndPacerMetrics() {
    std::printf("--- TestHighFpsVrrAndPacerMetrics ---\n");
    CHECK(cr1m::ComputeVrrSmoothCeiling(60) == 120, "60 Hz keeps 120 FPS default");
    CHECK(cr1m::ComputeVrrSmoothCeiling(75) == 72, "75 Hz -> 72 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(95) == 92, "95 Hz -> 92 FPS (never 0 headroom)");
    CHECK(cr1m::ComputeVrrSmoothCeiling(100) == 95, "100 Hz -> 95 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(115) == 110, "115 Hz -> 110 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(120) == 114, "120 Hz -> 114 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(144) == 136, "144 Hz -> 136 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(165) == 154, "165 Hz -> 154 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(180) == 172, "180 Hz -> 172 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(200) == 190, "200 Hz -> 190 FPS");
    CHECK(cr1m::ComputeVrrSmoothCeiling(240) == 225, "240 Hz -> 225 FPS smooth VRR ceiling");
    CHECK(cr1m::ComputeVrrSmoothCeiling(280) == 225, "280 Hz -> 225 FPS stable ceiling");
    CHECK(cr1m::ComputeVrrSmoothCeiling(360) == 225, "360 Hz -> 225 FPS stable ceiling");

    cr1m::ModConfig cfg{};
    cfg.targetFpsOverride = 0;
    cfg.smoothVrrCap = true;
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 240) == 225, "AUTO @ 240 Hz -> 225 FPS");

    cfg.smoothVrrCap = false;
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 240) == 225, "AUTO @ 240 Hz permanently enforces 225 FPS smooth VRR cap");
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 360) == 225, "AUTO @ 360 Hz permanently enforces 225 FPS cap");

    cfg.targetFpsOverride = 225;
    cfg.smoothVrrCap = true;
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 240) == 225, "225 @ 240 Hz -> 225 FPS");
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 360) == 225, "225 @ 360 Hz -> 225 FPS");
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 144) == 136, "225 @ 144 Hz -> 136 FPS smooth VRR ceiling");

    cfg.targetFpsOverride = 154;
    cfg.smoothVrrCap = true;
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 240) == 154, "154 @ 240 Hz stays exact 154 FPS");

    cfg.targetFpsOverride = 240;
    cfg.smoothVrrCap = false;
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 240) == 225, "Legacy 240 + SmoothVrrCap OFF @ 240 Hz clamps to 225 FPS");

    cfg.targetFpsOverride = 300;
    CHECK(cr1m::ComputeSafeTargetFps(cfg, 360) == 225, "300 override clamps to kMaxTargetFps 225");

    // Pacer tick ceiling & adaptive spin margin at 10 MHz QPC
    const uint64_t qf = 10000000ULL;
    CHECK(cr1m::ComputePacerTicksPerFrame(qf, 225) == 44445ULL, "225 FPS uses ceiling 44445 ticks");
    CHECK(cr1m::ComputePacerTicksPerFrame(qf, 154) == 64936ULL, "154 FPS uses ceiling 64936 ticks");
    CHECK(cr1m::ComputeAdaptiveSpinMarginTicks(qf, 154) == 14000ULL, "154 FPS preserves 1.40 ms spin margin");
    CHECK(cr1m::ComputeAdaptiveSpinMarginTicks(qf, 225) == 11990ULL, "225 FPS adapts spin margin to ~1.20 ms");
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
    TestHighFpsVrrAndPacerMetrics();
    TestInstallIdentityDpapiAndDpop();
    TestLegacyKeyExtractionAndPaidLeaseMath();
    TestAppControllerKeyActivationCompletesAfterStart();
    if (gFails > 0) {
        std::fprintf(stderr, "\n=== C++ CORE TESTS FAILED (%d failures) ===\n", gFails);
        return 1;
    }
    std::printf("\n=== ALL C++ CORE TESTS PASSED ===\n");
    return 0;
}
