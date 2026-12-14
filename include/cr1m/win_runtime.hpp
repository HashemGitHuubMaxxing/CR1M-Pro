// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/build_config.hpp"

namespace cr1m::runtime {

using FnNtSuspendResume = LONG (NTAPI*)(HANDLE);

struct WinApiTable {
    bool ready = false;
    HMODULE hNtdll      = NULL;
    HMODULE hKernel32   = NULL;
    HMODULE hKernelBase = NULL;

    FnNtSuspendResume             pNtSuspend   = nullptr;
    FnNtSuspendResume             pNtResume    = nullptr;
    pfnSetProcessInformation      pSetProcInfo = nullptr;
    pfnGetPackagesByPackageFamily pGetPkgFam   = nullptr;
};

WinApiTable& Api();
bool InitWinApis();

} // namespace cr1m::runtime
