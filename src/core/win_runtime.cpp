// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/win_runtime.hpp"

namespace cr1m::runtime {

namespace {

WinApiTable gApi{};

FARPROC ResolveKernelFn(const char* name) {
    FARPROC f = NULL;
    if (gApi.hKernel32) f = GetProcAddress(gApi.hKernel32, name);
    if (!f && gApi.hKernelBase) f = GetProcAddress(gApi.hKernelBase, name);
    return f;
}

} // namespace

WinApiTable& Api() {
    return gApi;
}

bool InitWinApis() {
    if (gApi.ready) return true;
    gApi.hNtdll      = GetModuleHandleW(L"ntdll.dll");
    gApi.hKernel32   = GetModuleHandleW(L"kernel32.dll");
    gApi.hKernelBase = GetModuleHandleW(L"kernelbase.dll");
    if (!gApi.hNtdll || !gApi.hKernel32) return false;

    gApi.pNtSuspend   = reinterpret_cast<FnNtSuspendResume>(GetProcAddress(gApi.hNtdll, "NtSuspendProcess"));
    gApi.pNtResume    = reinterpret_cast<FnNtSuspendResume>(GetProcAddress(gApi.hNtdll, "NtResumeProcess"));
    gApi.pSetProcInfo = reinterpret_cast<pfnSetProcessInformation>(ResolveKernelFn("SetProcessInformation"));
    gApi.pGetPkgFam   = reinterpret_cast<pfnGetPackagesByPackageFamily>(ResolveKernelFn("GetPackagesByPackageFamily"));

    gApi.ready = true;
    return true;
}

} // namespace cr1m::runtime
