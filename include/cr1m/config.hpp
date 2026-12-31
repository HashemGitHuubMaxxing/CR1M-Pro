// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/build_config.hpp"
#include <string>

namespace cr1m {

inline constexpr int kMinTargetFps = 30;
inline constexpr int kMaxTargetFps = 225;

struct ModConfig {
    int targetFpsOverride       = 0;        // 0 = AUTO
    bool smoothVrrCap           = true;     // Always enforced: keeps FPS safely below monitor Hz (max 225)
    std::string store           = "AUTO";   // AUTO | MSSTORE | STEAM | WGC
    std::string autoVrr         = "ASK";    // ASK | YES | NO
    std::string language        = "AUTO";   // AUTO | EN | RU | FR | TR | AR | PL
    std::string displayPipeline = "AUTO";   // AUTO | FLIP | OS_UPGRADE
    std::string pacerMode       = "AUTO";   // AUTO | HYBRID | SPIN

    // Desktop UI & System Tray preferences (v2.7.0)
    std::string theme           = "AUTO";   // AUTO | DARK | LIGHT
    std::string textSize        = "NORMAL"; // COMPACT | NORMAL | LARGE
    std::string detectedCountry;            // Cached ISO-2 country for AUTO language
    std::string trayLeftClick   = "LAUNCH"; // LAUNCH | OPEN
    bool minimizeOnClose        = true;
    bool startWithWindows       = false;    // Opt in only (Startup Folder .lnk)
    bool classicConsoleMode     = false;    // Hidden in Advanced; off by default

    // Resizable native window geometry persistence (v2.8.0; 0 = use DPI default)
    int  windowWidth            = 0;
    int  windowHeight           = 0;
    bool windowMaximized        = false;
};

std::string GetExeDirA();
std::wstring GetCurrentExePathConfigW();
std::string GetUiPrefsPath(const std::string& appDataOverride = "");

ModConfig   LoadConfig();
ModConfig   LoadEffectiveConfig(const std::string& exeDirOverride = "",
                                const std::string& appDataOverride = "");
bool        SaveUserPrefs(const ModConfig& cfg,
                          const std::string& appDataOverride = "",
                          const std::string& portableConfigPath = "");

std::wstring GetStartupShortcutPathW(const std::wstring& startupDirOverride = L"");
bool         IsWindowsStartupEnabled(const std::wstring& startupDirOverride = L"");
bool         SetWindowsStartupEnabled(bool enable,
                                      const std::wstring& exePathOverride = L"",
                                      const std::wstring& startupDirOverride = L"");

} // namespace cr1m
