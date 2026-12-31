// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/auth_proof.hpp"
#include "cr1m/build_config.hpp"
#include "cr1m/config.hpp"
#include <cstdint>
#include <span>
#include <string>

namespace cr1m {

enum class PipelineMode {
    FlipRWin10 = 0,
    OsFlipUpgrade = 1
};

enum class SwapTokenState {
    Missing = 0,
    Disabled = 1,
    Enabled = 2
};

enum class UmdVendor {
    Unknown = 0,
    Nvidia = 1,
    Amd = 2,
    Intel = 3
};

struct PipelinePolicyInput {
    uint32_t osMajor = 10;
    uint32_t osBuild = 0;
    uint32_t renderVendorId = 0;
    uint32_t primaryVendorId = 0;
    bool hasNvidiaGpu = false;
    bool hasAmdGpu = false;
    bool hasAmdDgpu = false;
    bool isHybridIgpuDisplay = false;
    std::string cfgPipeline = "AUTO";
    std::string sessionPipelineOverride;
    SwapTokenState globalSwapBefore = SwapTokenState::Missing;
    SwapTokenState exeSwapBefore = SwapTokenState::Missing;
    bool osFlipConfirmedActive = false;
    bool isAttached = false;
    UmdVendor liveUmd = UmdVendor::Unknown;
    bool liveWin10AlreadyPatched = false;
};

struct DisplayPipelinePlan {
    PipelineMode effectivePipeline = PipelineMode::FlipRWin10;
    bool win11OsFlipSupported = false;
    bool isNvidiaRenderTarget = false;
    bool isAmdRenderTarget = false;
    bool skipWin10Patch = false;
    bool allowSwapEffectUpgradeWrite = false;
    bool promptGlobalSwapEnable = false;
    bool probeAdlx = false;
    bool showInteractivePipelineToggle = false;
    bool needsCleanRelaunch = false;
    bool gpuMismatchNeedsRelaunch = false;
    std::string relaunchReason;
    std::string policyReason;
};

struct EdidVrrCaps {
    bool parsed = false;
    bool vrrSupported = false;
    bool hasFreeSyncVsdb = false;
    bool hasHdmiVrr = false;
    bool hasContinuousRange = false;
    uint16_t minHz = 0;
    uint16_t maxHz = 0;
    std::string sourceTag;
};

struct VrrAuditResult {
    bool hasNvidiaGpu = false;
    bool hasAmdGpu = false;
    bool hasAmdDgpu = false;
    bool primaryIsAmd = false;
    uint32_t renderVendorId = 0;
    uint32_t osMajor = 10;
    uint32_t osBuild = 0;
    bool isWin11 = false;
    bool useOsFlipUpgrade = false;
    SwapTokenState globalSwapBefore = SwapTokenState::Missing;
    DisplayPipelinePlan preflightPlan{};
    bool isLaptop = false;
    bool isHybridIgpuDisplay = false;
    bool isMuxDirect = false;
    bool dxgiAllowTearing = false;
    bool winVrrRegEnabled = false;
    bool adlxChecked = false;
    bool adlxFreeSyncSupported = false;
    bool adlxFreeSyncEnabled = false;
    int adlxSupportedCount = 0;
    int adlxEnabledCount = 0;
    bool nvDrsChecked = false;
    uint32_t nvVrrMode = 0; // 0=disabled, 1=FS, 2=FS+Win
    UINT primaryAdapterVendorId = 0;
    std::string primaryDisplayName;
    EdidVrrCaps primaryEdidVrr{};
    bool primaryVrrHardwareKnown = false;
    bool primaryVrrHardwareSupported = false;
    bool manualControlPanelNeeded = false;
    bool needsPrompt = false;
    std::string gpuSummary;
    std::string renderGpuName;
    std::string topologySummary;
};

bool                GetWindowsVersionBuild(uint32_t& outMajor, uint32_t& outBuild);
bool                IsWin11_22H2OrGreater();
bool                IsOsFlipEffectivelyEnabled(SwapTokenState exeSwap, SwapTokenState globalSwap);
SwapTokenState      InspectSwapEffectToken(const std::wstring& regStr);
void                SetOrAddSwapEffectEnable(std::wstring& cur);
DisplayPipelinePlan ResolveDisplayPipelinePolicy(const PipelinePolicyInput& in);
std::wstring        ReadWinVrrReg();
std::wstring        ReadExeGpuPreferences(const std::wstring& exePath);
UmdVendor           ClassifyUmdModuleName(const std::wstring& modName);
UmdVendor           DetectProcessLoadedUmdVendor(DWORD pid);

EdidVrrCaps    ParseEdidVrrCapabilities(std::span<const uint8_t> edid, bool isDigitalVrrCapableLink);
int            DetectMaxMonitorHz();
int            DetectProcessMonitorHz(DWORD pid, int fallbackHz = 0);
int            ComputeVrrSmoothCeiling(int monitorHz);
int            ComputeSafeTargetFps(const ModConfig& cfg, int monitorHz);
bool           EnsureExeGpuPreferences(const std::wstring& exePath,
                                       bool allowSwapEffectUpgrade = false,
                                       SwapTokenState* outSwapBefore = nullptr);
VrrAuditResult AuditVrrHardware(const ModConfig& cfg);
void           RefreshWinVrrRegStatus(VrrAuditResult& vr);
std::string    GetGpuPanelVendorLabel(const VrrAuditResult& vr);
bool           IsDriverVrrOff(const VrrAuditResult& vr);
void           ApplyLaunchTimeVrrPolicies(VrrAuditResult& vr, const ModConfig& cfg);
bool           ApplyRecommendedVrrFixes(VrrAuditResult& vr, bool forceEnableWinVrr = false);
bool           OpenGpuAppForVrr(const VrrAuditResult& vr);
std::string    FormatShortRenderGpuName(const VrrAuditResult& vr);
VrrAuditResult RunVrrPreflight(const ModConfig& cfg, bool nonInteractive, const AuthProof& proof);

} // namespace cr1m
