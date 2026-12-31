// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/config.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/util.hpp"
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace cr1m {

namespace {

bool ParseBoolToken(const std::string& vu, bool fallback) {
    if (vu == "1" || vu == "YES" || vu == "TRUE" || vu == "ON") return true;
    if (vu == "0" || vu == "NO" || vu == "FALSE" || vu == "OFF") return false;
    return fallback;
}

void ApplyKeyValue(ModConfig& cfg, const std::string& k, const std::string& v,
                   std::string* outConfigHash = nullptr) {
    std::string vu = ToUpperAscii(v);
    if (k == "TARGETFPS" || k == "TARGET_FPS") {
        if (vu == "AUTO" || vu.empty()) {
            cfg.targetFpsOverride = 0;
        } else {
            int val = std::atoi(v.c_str());
            if (val >= kMinTargetFps) cfg.targetFpsOverride = std::min(val, kMaxTargetFps);
        }
    } else if (k == "SMOOTHVRRCAP" || k == "SMOOTH_VRR_CAP" || k == "VRRTHRESHOLD" || k == "VRR_THRESHOLD") {
        // Smooth VRR ceiling is permanently enforced for tear free, zero slow-motion pacing
        cfg.smoothVrrCap = true;
    } else if (k == "STORE" || k == "PREFERREDCLIENT" || k == "PREFERRED_CLIENT") {
        if (vu == "AUTO" || vu == "MSSTORE" || vu == "STEAM" || vu == "WGC") cfg.store = vu;
    } else if (k == "AUTOENABLEVRR" || k == "AUTO_VRR") {
        if (vu == "ASK" || vu == "YES" || vu == "NO") cfg.autoVrr = vu;
        else if (vu == "ON" || vu == "1" || vu == "TRUE") cfg.autoVrr = "YES";
        else if (vu == "OFF" || vu == "0" || vu == "FALSE") cfg.autoVrr = "NO";
    } else if (k == "LANGUAGE" || k == "LANG") {
        if (vu == "AUTO" || IsValidExplicitLangCode(vu)) cfg.language = vu;
    } else if (k == "DISPLAYPIPELINE" || k == "DISPLAY_PIPELINE") {
        if (vu == "AUTO" || vu == "FLIP" || vu == "OS_UPGRADE") cfg.displayPipeline = vu;
        else if (vu == "OS") cfg.displayPipeline = "OS_UPGRADE";
        else if (vu == "DX11" || vu == "DX11_NATIVE") cfg.displayPipeline = "FLIP";
    } else if (k == "PACERMODE" || k == "PACER_MODE") {
        if (vu == "AUTO" || vu == "HYBRID" || vu == "SPIN") cfg.pacerMode = vu;
    } else if (k == "THEME" || k == "APPEARANCE") {
        if (vu == "AUTO" || vu == "DARK" || vu == "LIGHT") cfg.theme = vu;
    } else if (k == "TEXTSIZE" || k == "TEXT_SIZE") {
        if (vu == "COMPACT" || vu == "NORMAL" || vu == "LARGE") cfg.textSize = vu;
    } else if (k == "DETECTEDCOUNTRY" || k == "DETECTED_COUNTRY") {
        if (vu.size() == 2 && vu[0] >= 'A' && vu[0] <= 'Z' && vu[1] >= 'A' && vu[1] <= 'Z') {
            cfg.detectedCountry = vu;
        }
    } else if (k == "TRAYLEFTCLICK" || k == "TRAY_LEFT_CLICK") {
        if (vu == "LAUNCH" || vu == "OPEN") cfg.trayLeftClick = vu;
    } else if (k == "MINIMIZEONCLOSE" || k == "MINIMIZE_ON_CLOSE") {
        cfg.minimizeOnClose = ParseBoolToken(vu, cfg.minimizeOnClose);
    } else if (k == "STARTWITHWINDOWS" || k == "START_WITH_WINDOWS") {
        cfg.startWithWindows = ParseBoolToken(vu, cfg.startWithWindows);
    } else if (k == "CLASSICCONSOLE" || k == "CLASSIC_CONSOLE") {
        cfg.classicConsoleMode = ParseBoolToken(vu, cfg.classicConsoleMode);
    } else if (k == "WINDOWWIDTH" || k == "WINDOW_WIDTH") {
        int val = std::atoi(v.c_str());
        if (val == 0 || (val >= 360 && val <= 7680)) cfg.windowWidth = val;
    } else if (k == "WINDOWHEIGHT" || k == "WINDOW_HEIGHT") {
        int val = std::atoi(v.c_str());
        if (val == 0 || (val >= 440 && val <= 4320)) cfg.windowHeight = val;
    } else if (k == "WINDOWMAXIMIZED" || k == "WINDOW_MAXIMIZED") {
        cfg.windowMaximized = ParseBoolToken(vu, cfg.windowMaximized);
    } else if (k == "CONFIGTXTSHA256" && outConfigHash) {
        *outConfigHash = Trim(v);
    }
}

void ParseConfigText(const std::string& text, ModConfig& cfg, std::string* outConfigHash = nullptr) {
    std::istringstream ifs(text);
    std::string line;
    while (std::getline(ifs, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        size_t semi = line.find(';');
        if (semi != std::string::npos) line = line.substr(0, semi);
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = ToUpperAscii(Trim(line.substr(0, eq)));
        std::string v = Trim(line.substr(eq + 1));
        ApplyKeyValue(cfg, k, v, outConfigHash);
    }
}

std::string ComputeTextSha256Hex(const std::string& text) {
    BYTE digest[32]{};
    if (!ComputeSha256Bytes(text.data(), text.size(), digest)) return "";
    return BytesToLowerHex(digest, sizeof(digest));
}

bool WriteTextAtomicW(const std::wstring& path, const std::string& content) {
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirW(path.substr(0, slash));
    }
    std::wstring tmpPath = path + L".tmp";
    HANDLE hf = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = content.empty()
        ? TRUE
        : WriteFile(hf, content.data(), static_cast<DWORD>(content.size()), &written, NULL);
    if (ok && written == content.size()) {
        FlushFileBuffers(hf);
    } else {
        ok = FALSE;
    }
    CloseHandle(hf);
    if (!ok) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

bool MirrorPortableConfigTxt(const std::wstring& path, const ModConfig& cfg, std::string& outNewHash) {
    outNewHash.clear();
    std::string orig;
    if (!ReadFileUtf8W(path, orig)) return false;

    std::unordered_map<std::string, std::string> updates = {
        { "TARGETFPS",       cfg.targetFpsOverride >= kMinTargetFps ? std::to_string(std::min(cfg.targetFpsOverride, kMaxTargetFps)) : "AUTO" },
        { "SMOOTHVRRCAP",    "YES" },
        { "STORE",           cfg.store },
        { "AUTOENABLEVRR",   cfg.autoVrr },
        { "LANGUAGE",        cfg.language },
        { "DISPLAYPIPELINE", cfg.displayPipeline },
        { "PACERMODE",       cfg.pacerMode },
        { "CLASSICCONSOLE",  cfg.classicConsoleMode ? "YES" : "NO" }
    };
    std::unordered_map<std::string, bool> seen;
    bool useCrLf = (orig.find("\r\n") != std::string::npos);
    const std::string nl = useCrLf ? "\r\n" : "\n";

    std::ostringstream out;
    std::istringstream ifs(orig);
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string stripped = line;
        size_t hash = stripped.find('#');
        if (hash != std::string::npos) stripped = stripped.substr(0, hash);
        size_t eq = stripped.find('=');
        if (eq != std::string::npos) {
            std::string rawKey = Trim(stripped.substr(0, eq));
            std::string ku = ToUpperAscii(rawKey);
            if (ku == "TARGET_FPS") ku = "TARGETFPS";
            else if (ku == "SMOOTH_VRR_CAP" || ku == "VRRTHRESHOLD" || ku == "VRR_THRESHOLD") ku = "SMOOTHVRRCAP";
            else if (ku == "AUTO_VRR") ku = "AUTOENABLEVRR";
            else if (ku == "LANG") ku = "LANGUAGE";
            else if (ku == "DISPLAY_PIPELINE") ku = "DISPLAYPIPELINE";
            else if (ku == "PACER_MODE") ku = "PACERMODE";
            else if (ku == "CLASSIC_CONSOLE") ku = "CLASSICCONSOLE";
            auto it = updates.find(ku);
            if (it != updates.end()) {
                out << rawKey << "=" << it->second << nl;
                seen[ku] = true;
                continue;
            }
        }
        out << line << nl;
    }

    if (cfg.classicConsoleMode && !seen["CLASSICCONSOLE"]) {
        out << nl << "# ClassicConsole: NO (default modern UI) or YES (legacy CMD terminal)" << nl;
        out << "ClassicConsole=YES" << nl;
    }

    std::string updated = out.str();
    if (!WriteTextAtomicW(path, updated)) return false;
    outNewHash = ComputeTextSha256Hex(updated);
    return true;
}

std::string LoadLegacyLanguageFile(const std::string& baseDir) {
    std::string text;
    if (!ReadFileUtf8W(Utf8ToWide(baseDir + "\\language.cfg"), text)) return "";
    std::istringstream iss(text);
    std::string line;
    std::getline(iss, line);
    std::string u = ToUpperAscii(Trim(line));
    return IsValidExplicitLangCode(u) ? u : "";
}

} // namespace

std::string GetExeDirA() {
    std::wstring w = GetCurrentExePathConfigW();
    if (w.empty()) return ".";
    std::string s = WideToUtf8(w);
    size_t pos = s.find_last_of("\\/");
    return (pos == std::string::npos) ? "." : s.substr(0, pos);
}

std::wstring GetCurrentExePathConfigW() {
    std::vector<wchar_t> buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(NULL, buf.data(), static_cast<DWORD>(buf.size()));
    if (!n || n >= buf.size()) return L"";
    return std::wstring(buf.data(), n);
}

std::string GetUiPrefsPath(const std::string& appDataOverride) {
    std::string base = appDataOverride.empty() ? GetAppDataBaseDir() : appDataOverride;
    return base + "\\ui_prefs.cfg";
}

ModConfig LoadConfig() {
    ModConfig cfg;
    std::string candidates[3] = {
        GetExeDirA() + "\\config.txt",
        "config.txt",
        GetAppDataBaseDir() + "\\config.txt"
    };
    for (const auto& p : candidates) {
        std::string text;
        if (!ReadFileUtf8W(Utf8ToWide(p), text)) continue;
        ParseConfigText(text, cfg);
        break;
    }
    return cfg;
}

ModConfig LoadEffectiveConfig(const std::string& exeDirOverride,
                              const std::string& appDataOverride) {
    const std::string exeDir = exeDirOverride.empty() ? GetExeDirA() : exeDirOverride;
    const std::string appDir = appDataOverride.empty() ? GetAppDataBaseDir() : appDataOverride;

    ModConfig portableCfg;
    std::string portableText;
    std::string portableHash;
    bool hasPortable = false;
    std::string portablePath = exeDir + "\\config.txt";
    if (ReadFileUtf8W(Utf8ToWide(portablePath), portableText)) {
        hasPortable = true;
        portableHash = ComputeTextSha256Hex(portableText);
        ParseConfigText(portableText, portableCfg);
    }

    ModConfig prefsCfg;
    std::string prefsText;
    std::string savedPortableHash;
    bool hasPrefs = ReadFileUtf8W(Utf8ToWide(GetUiPrefsPath(appDir)), prefsText);
    if (hasPrefs) {
        ParseConfigText(prefsText, prefsCfg, &savedPortableHash);
    }

    ModConfig result = hasPrefs ? prefsCfg : portableCfg;

    // If user manually edited portable config.txt since last GUI save, adopt non-stock overrides
    // without letting a fresh stock ZIP config.txt reset saved UI preferences.
    if (hasPrefs && hasPortable && !portableHash.empty() && portableHash != savedPortableHash) {
        if (portableCfg.targetFpsOverride >= kMinTargetFps) result.targetFpsOverride = portableCfg.targetFpsOverride;
        if (portableCfg.store != "AUTO") result.store = portableCfg.store;
        if (portableCfg.autoVrr != "ASK") result.autoVrr = portableCfg.autoVrr;
        if (portableCfg.language != "AUTO") result.language = portableCfg.language;
        if (portableCfg.displayPipeline != "AUTO") result.displayPipeline = portableCfg.displayPipeline;
        if (portableCfg.pacerMode != "AUTO") result.pacerMode = portableCfg.pacerMode;
        if (portableCfg.classicConsoleMode) result.classicConsoleMode = true;
    }

    // Only migrate legacy language.cfg on first run before ui_prefs.cfg exists,
    // so explicitly choosing Language=AUTO stays AUTO cleanly.
    if (!hasPrefs && result.language == "AUTO") {
        std::string legacyLang = LoadLegacyLanguageFile(appDir);
        if (!legacyLang.empty()) {
            result.language = legacyLang;
        }
    }

    if (appDataOverride.empty()) {
        result.startWithWindows = IsWindowsStartupEnabled();
    }

    return result;
}

bool SaveUserPrefs(const ModConfig& cfg,
                   const std::string& appDataOverride,
                   const std::string& portableConfigPath) {
    const std::string appDir = appDataOverride.empty() ? GetAppDataBaseDir() : appDataOverride;
    const std::string prefsPath = GetUiPrefsPath(appDir);

    std::string cfgTxtHash;
    std::string cfgPath = portableConfigPath.empty() ? (GetExeDirA() + "\\config.txt") : portableConfigPath;
    if (!MirrorPortableConfigTxt(Utf8ToWide(cfgPath), cfg, cfgTxtHash)) {
        std::string existingPortable;
        if (ReadFileUtf8W(Utf8ToWide(cfgPath), existingPortable)) {
            cfgTxtHash = ComputeTextSha256Hex(existingPortable);
        }
    }

    std::ostringstream oss;
    oss << "# CR1M Pro Mod v2.8 UI Preferences (auto saved)\n";
    oss << "PreferredClient=" << cfg.store << "\n";
    oss << "TargetFPS=" << (cfg.targetFpsOverride >= kMinTargetFps ? std::to_string(std::min(cfg.targetFpsOverride, kMaxTargetFps)) : std::string("AUTO")) << "\n";
    oss << "SmoothVrrCap=1\n";
    oss << "AutoEnableVRR=" << cfg.autoVrr << "\n";
    oss << "Language=" << cfg.language << "\n";
    oss << "DisplayPipeline=" << cfg.displayPipeline << "\n";
    oss << "PacerMode=" << cfg.pacerMode << "\n";
    oss << "Theme=" << cfg.theme << "\n";
    oss << "TextSize=" << cfg.textSize << "\n";
    if (!cfg.detectedCountry.empty()) {
        oss << "DetectedCountry=" << cfg.detectedCountry << "\n";
    }
    oss << "TrayLeftClick=" << cfg.trayLeftClick << "\n";
    oss << "MinimizeOnClose=" << (cfg.minimizeOnClose ? "1" : "0") << "\n";
    oss << "StartWithWindows=" << (cfg.startWithWindows ? "1" : "0") << "\n";
    oss << "ClassicConsole=" << (cfg.classicConsoleMode ? "1" : "0") << "\n";
    if (cfg.windowWidth > 0) {
        oss << "WindowWidth=" << cfg.windowWidth << "\n";
    }
    if (cfg.windowHeight > 0) {
        oss << "WindowHeight=" << cfg.windowHeight << "\n";
    }
    oss << "WindowMaximized=" << (cfg.windowMaximized ? "1" : "0") << "\n";
    if (!cfgTxtHash.empty()) {
        oss << "ConfigTxtSha256=" << cfgTxtHash << "\n";
    }

    bool ok = WriteTextAtomicW(Utf8ToWide(prefsPath), oss.str());
    if (ok) {
        std::wstring langCfgW = Utf8ToWide(appDir + "\\language.cfg");
        if (IsValidExplicitLangCode(cfg.language)) {
            WriteTextAtomicW(langCfgW, cfg.language + "\n");
        } else {
            DeleteFileW(langCfgW.c_str());
        }
    }
    return ok;
}

std::wstring GetStartupShortcutPathW(const std::wstring& startupDirOverride) {
    if (!startupDirOverride.empty()) {
        std::wstring d = startupDirOverride;
        while (!d.empty() && (d.back() == L'\\' || d.back() == L'/')) d.pop_back();
        return d + L"\\CR1M Pro.lnk";
    }
    PWSTR known = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Startup, 0, NULL, &known)) && known) {
        dir = known;
        CoTaskMemFree(known);
    } else {
        std::string app = GetEnvVarUtf8("APPDATA");
        if (!app.empty()) {
            dir = Utf8ToWide(app) + L"\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";
        }
    }
    if (dir.empty()) return L"";
    return dir + L"\\CR1M Pro.lnk";
}

bool IsWindowsStartupEnabled(const std::wstring& startupDirOverride) {
    std::wstring lnk = GetStartupShortcutPathW(startupDirOverride);
    if (lnk.empty()) return false;
    DWORD attr = GetFileAttributesW(lnk.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) return false;

    // For real Windows Startup folder checks (not unit test overrides), verify the shortcut target
    // still exists on disk so a stale/deleted folder shortcut does not falsely display as ON.
    if (startupDirOverride.empty()) {
        HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        bool needUninit = SUCCEEDED(hrInit);
        bool targetValid = true;
        IShellLinkW* psl = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                       IID_IShellLinkW, reinterpret_cast<void**>(&psl))) && psl) {
            IPersistFile* ppf = nullptr;
            if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf))) && ppf) {
                if (SUCCEEDED(ppf->Load(lnk.c_str(), STGM_READ))) {
                    wchar_t targetBuf[MAX_PATH * 2]{};
                    if (SUCCEEDED(psl->GetPath(targetBuf, static_cast<int>(sizeof(targetBuf) / sizeof(targetBuf[0])),
                                               nullptr, SLGP_RAWPATH)) && targetBuf[0] != L'\0') {
                        DWORD tAttr = GetFileAttributesW(targetBuf);
                        targetValid = (tAttr != INVALID_FILE_ATTRIBUTES && !(tAttr & FILE_ATTRIBUTE_DIRECTORY));
                    }
                }
                ppf->Release();
            }
            psl->Release();
        }
        if (needUninit) CoUninitialize();
        return targetValid;
    }
    return true;
}

bool SetWindowsStartupEnabled(bool enable,
                              const std::wstring& exePathOverride,
                              const std::wstring& startupDirOverride) {
    std::wstring lnk = GetStartupShortcutPathW(startupDirOverride);
    if (lnk.empty()) return false;

    if (!enable) {
        if (GetFileAttributesW(lnk.c_str()) == INVALID_FILE_ATTRIBUTES) return true;
        return DeleteFileW(lnk.c_str()) != FALSE;
    }

    std::wstring exePath = exePathOverride.empty() ? GetCurrentExePathConfigW() : exePathOverride;
    if (exePath.empty() || IsPathInTempDirW(exePath)) {
        return false;
    }

    size_t slash = lnk.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirW(lnk.substr(0, slash));
    }

    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool needUninit = SUCCEEDED(hrInit);

    IShellLinkW* psl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkW, reinterpret_cast<void**>(&psl));
    bool ok = false;
    if (SUCCEEDED(hr) && psl) {
        psl->SetPath(exePath.c_str());
        psl->SetArguments(L"--start-minimized");
        psl->SetDescription(L"CR1M Pro Mod - World of Tanks Blitz Optimizer");
        size_t es = exePath.find_last_of(L"\\/");
        if (es != std::wstring::npos) {
            psl->SetWorkingDirectory(exePath.substr(0, es).c_str());
        }
        psl->SetIconLocation(exePath.c_str(), 0);

        IPersistFile* ppf = nullptr;
        if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf))) && ppf) {
            ok = SUCCEEDED(ppf->Save(lnk.c_str(), TRUE));
            ppf->Release();
        }
        psl->Release();
    }

    if (needUninit) CoUninitialize();
    return ok;
}

} // namespace cr1m
