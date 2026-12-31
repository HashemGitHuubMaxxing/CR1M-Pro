// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/patcher.hpp"
#include "cr1m/pacer.hpp"
#include "cr1m/util.hpp"
#include "cr1m/vrr.hpp"
#include "cr1m/win_runtime.hpp"
#include <cstring>

namespace cr1m {

namespace {

bool ApplyPatchLogged(HANDLE hp, uintptr_t base, uint32_t rva, const void* d, size_t n,
                      PatchReport& rep, ModSessionState* sess) {
    if (rva && PatchVerified(hp, base, rva, d, n, sess)) {
        ++rep.okCount;
        return true;
    }
    ++rep.failCount;
    return false;
}

bool FixSnapAbsX86(HANDLE hp, uintptr_t base, uint32_t movssRva, const RdataSlice* rdata,
                   PatchReport& rep, ModSessionState* sess, uint32_t trialSnapVa = 0) {
    if (!movssRva) { ++rep.failCount; return false; }
    uint8_t insn[8]{};
    if (!ReadMem(hp, base + movssRva, insn, 8) ||
        insn[0] != 0xF3 || insn[1] != 0x0F || insn[2] != 0x10 || (insn[3] & 0xC7u) != 0x05u) {
        ++rep.failCount;
        return false;
    }
    uint32_t va = *reinterpret_cast<uint32_t*>(insn + 4);
    float cur = -1.0f, nxt = -1.0f;
    ReadMem(hp, static_cast<uintptr_t>(va), &cur, 4);
    ReadMem(hp, static_cast<uintptr_t>(va + 4), &nxt, 4);

    if (trialSnapVa != 0) {
        if (va == trialSnapVa) { ++rep.okCount; return true; }
        if (cur == 0.1f || cur == 0.0f) {
            return ApplyPatchLogged(hp, base, movssRva + 4, &trialSnapVa, 4, rep, sess);
        }
    }

    if (cur == 0.0f) { ++rep.okCount; return true; }
    if (cur == 0.1f && nxt == 0.0f) {
        uint32_t newVa = va + 4;
        return ApplyPatchLogged(hp, base, movssRva + 4, &newVa, 4, rep, sess);
    }
    if (cur == 0.1f && rdata != nullptr && va >= static_cast<uint32_t>(base)) {
        uint32_t nearRva = va - static_cast<uint32_t>(base);
        uint32_t zeroRva = FindRdataZeroFloatRva(*rdata, nearRva, false, movssRva + 8);
        if (zeroRva != 0) {
            uint32_t newVa = static_cast<uint32_t>(base) + zeroRva;
            return ApplyPatchLogged(hp, base, movssRva + 4, &newVa, 4, rep, sess);
        }
    }
    ++rep.failCount;
    return false;
}

struct PatchSitesX86 {
    uint32_t rSwitchT = 0;
    uint32_t rLoopB = 0;
    uint32_t rPresentBuf = 0;
    uint32_t rGetFps = 0;
    uint32_t rSetFps = 0;
    uint32_t fpsLimRva = 0;
    uint32_t rWin10 = 0;
    uint32_t updRoundfLen = 48;
    uint32_t rUpdRoundf = 0;
    uint32_t rUpdRotRoundf = 0;
    uint32_t rUpdSnap1 = 0;
    uint32_t rUpdSnap2 = 0;
    uint32_t rUpdSnap3 = 0;
    uint32_t rUpdRotSnap = 0;
    uint32_t rUpdRotSnap2 = 0;
    uint32_t rRotBr = 0;
    uint32_t rRotAcc = 0;
    uint32_t rSilVisDup = 0;
    uint32_t rSilAddDedup = 0;
    uint32_t rSilAddTail = 0;
    uint32_t rSilKeepCacheHeal = 0;
    uint32_t rPrecacheCamo1 = 0;
    uint32_t rPrecacheCamo2 = 0;
};

PatchSitesX86 ResolvePatchSitesX86(HANDLE hp, uintptr_t base, const std::vector<uint8_t>& txt, uint32_t txtRva,
                                   const Kernel32Iat& iat, uint32_t caveMagic, bool skipWin10,
                                   PatchReport& report, SigManifestProvider manifestProvider) {
    PatchSitesX86 s{};

    // 1. Tier 1 hardened primary AOBs + Tier 2 local structural fallbacks (strictly read only)
    s.rSwitchT = ScanAob(txt.data(), txt.size(), txtRva,
        "83 F8 01 75 ?? 8D 78 3B E9 ?? ?? 00 00 83 F8 02 75 ?? ?? ?? ?? ?? ?? ?? ?? ?? E8", 18);

    s.rLoopB = ScanAob(txt.data(), txt.size(), txtRva,
        "B8 E8 03 00 00 99 F7 ?? ?? 8B F0 B8 01 00 00 00 2B F1 83 FE 01 0F 4C F0 E8 ?? ?? ?? ?? 84 C0 74 ?? 56 FF|E8", 34);
    if (!s.rLoopB) {
        s.rLoopB = ResolveLoopBByIat(txt.data(), txt.size(), txtRva, base, false, iat.pSleepRva, hp, caveMagic);
    }
    s.rPresentBuf = ScanAob(txt.data(), txt.size(), txtRva,
        "D1 E9 83 E1 01 85 D2 74 ?? 8B 02 6A 01 68 ?? ?? 00 00 68 ?? ?? ?? ?? 68 ?? ?? ?? ?? 6A|E8 ?? ?? ?? ?? ?? ??", 28);

    uint32_t rFpsPair = ScanAob(txt.data(), txt.size(), txtRva,
        "55 8B EC 8B 45 08 56 8B F1 89 06 C7 46 04 00 00 00 00 E8 ?? ?? ?? ?? FF 36 89 46 04 E8 ?? ?? ?? ?? 83 C4 04", 0);
    if (rFpsPair && (rFpsPair - txtRva) + 33 < txt.size()) {
        int32_t relG = *reinterpret_cast<const int32_t*>(&txt[(rFpsPair - txtRva) + 19]);
        int32_t relS = *reinterpret_cast<const int32_t*>(&txt[(rFpsPair - txtRva) + 29]);
        s.rGetFps = rFpsPair + 18 + 5 + static_cast<uint32_t>(relG);
        s.rSetFps = rFpsPair + 28 + 5 + static_cast<uint32_t>(relS);
    }
    if (!s.rGetFps && s.rLoopB) {
        s.rGetFps = ResolveGetFpsNearLoopB(txt.data(), txt.size(), txtRva, base, false, s.rLoopB);
    }

    auto extractFpsLimit = [&](uint32_t gRva, uint32_t sRva) -> uint32_t {
        uint8_t b[13]{};
        auto isValidDataVa = [&](uint32_t va) -> bool {
            uint32_t base32 = static_cast<uint32_t>(base);
            if (va <= base32 + txtRva + static_cast<uint32_t>(txt.size())) return false;
            if (va - base32 >= 0x10000000u) return false;
            uint32_t maybeMag = 0;
            if (va >= 4 && ReadMem(hp, static_cast<uintptr_t>(va - 4), &maybeMag, 4) &&
                (maybeMag == caveMagic || maybeMag == kCaveMagicCrm69 || maybeMag == kCaveMagicCrm68 || maybeMag == kCaveMagicCrm67 || maybeMag == kCaveMagicCrm66)) {
                return false;
            }
            return true;
        };
        if (sRva && ReadMem(hp, base + sRva, b, 13) && b[0] == 0x55 && b[6] == 0xA3) {
            uint32_t va = *reinterpret_cast<uint32_t*>(b + 7);
            if (isValidDataVa(va)) return va - static_cast<uint32_t>(base);
        }
        if (gRva && ReadMem(hp, base + gRva, b, 6) && b[0] == 0xA1) {
            uint32_t va = *reinterpret_cast<uint32_t*>(b + 1);
            if (isValidDataVa(va)) return va - static_cast<uint32_t>(base);
        }
        return 0;
    };

    s.fpsLimRva = extractFpsLimit(s.rGetFps, s.rSetFps);
    if (!s.rSetFps && s.fpsLimRva) {
        s.rSetFps = ResolveSetFpsFromLimitRva(txt.data(), txt.size(), txtRva, base, false, s.fpsLimRva);
    }

    s.rWin10 = ScanAob(txt.data(), txt.size(), txtRva,
        "55|B0 8B|01 EC|C3 81 EC ?? ?? 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 FC 56 68 00 01 00 00 8D 85 ?? ?? FF FF C7 85 ?? ?? FF FF 1C 01 00 00", 0);

    s.updRoundfLen = 48;
    s.rUpdRoundf = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 0F 10 45 08 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? F3 0F 10 2D ?? ?? ?? ?? 0F 57 ?? F3 0F 59", 5);
    if (!s.rUpdRoundf) {
        s.rUpdRoundf = ScanAob(txt.data(), txt.size(), txtRva,
            "F3 0F 10 45 08 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? F3 0F 10 2D ?? ?? ?? ?? 0F 57 ?? F3 0F 59", 5);
        if (s.rUpdRoundf) s.updRoundfLen = 54;
    }
    // BattleCamera::UpdateRotation also quantizes avgDt via roundf(avgDt * 100.0f) / 100.0f;
    // above 200 FPS (dt < 5 ms) roundf returns 0.0f, clamping camera rotation lerp to 0.01f (slow motion).
    s.rUpdRotRoundf = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 0F 10 45 0C ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 8B ?? 74 02 00 00 8B 00 80 78 0C 00 F3 0F 10 0D ?? ?? ?? ?? F3 0F 59 ?? 54 03 00 00", 5);
    if (!s.rUpdRotRoundf) {
        s.rUpdRotRoundf = ScanAob(txt.data(), txt.size(), txtRva,
            "F3 0F 10 45 0C ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 8B ?? F3 0F 10 0D ?? ?? ?? ?? F3 0F 59 ?? 54 03 00 00", 5);
    }
    s.rUpdSnap1 = ScanAob(txt.data(), txt.size(), txtRva,
        "0F 28 ?? 73 03 0F 57 ?? F3 0F 10 35 ?? ?? ?? ?? 0F 2F ?? 72 ?? 0F 28 C4 EB ?? F3 0F 59 CD F3 0F 58 C1 EB ?? F3 0F 10 35 ?? ?? ?? ?? F3 0F 10 0D", 8);
    s.rUpdSnap2 = s.rUpdSnap1 ? ResolveX86UpdSnap2(txt.data(), txt.size(), txtRva, s.rUpdSnap1) : 0;
    s.rUpdSnap3 = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 0F 11 44 24 ?? EB 08 F3 0F 10 35 ?? ?? ?? ?? F3 0F 10 ?? 24 ?? F3 0F 10 64 24 ?? 0F 2E ??", 8);
    s.rUpdRotSnap = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 0F 10 1F F3 0F 10 2D ?? ?? ?? ?? F3 0F 10 35 ?? ?? ?? ?? 0F 2E CB 9F F6 C4 44 0F 8B", 12);
    if (!s.rUpdRotSnap) {
        auto rotHits = ScanAobAll(txt.data(), txt.size(), txtRva,
            "0F 28 C8 F3 0F 5C CB 0F 2F CA 0F 28 D1 73 07 0F 57 15 ?? ?? ?? ?? F3 0F 10 ?? ?? ?? ?? ?? 0F 2F ?? 73 0C 0F 28 C1 F3 0F 59 45 ?? F3 0F 58 C3");
        if (rotHits.size() == 2 && rotHits[1] > rotHits[0] && (rotHits[1] - rotHits[0]) < 0x300u) {
            s.rUpdRotSnap = rotHits[0] + 22u;
            s.rUpdRotSnap2 = rotHits[1] + 22u;
        } else if (rotHits.size() == 1) {
            s.rUpdRotSnap = rotHits[0] + 22u;
        }
    }
    s.rRotBr = ScanAob(txt.data(), txt.size(), txtRva,
        "89 44 24 ?? 89 4C 24 ?? 75|74 ?? 80 BE ?? ?? 00 00 00 74 ?? F3 0F 10 5C 24 ?? F3 0F 10 54 24 ?? EB", 8);
    s.rRotAcc = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 0F 5E 8E ?? ?? 00 00 F3 0F 11 4C 24 ?? F3 0F 58|10 05 ?? ?? ?? ?? F3 0F 11 44 24 ?? 0F 28 E0", 14);

    s.rSilVisDup = ScanAob(txt.data(), txt.size(), txtRva,
        "E8 ?? ?? ?? ?? 8B CF E8 ?? ?? ?? ?? 8B CF E8 ?? ?? ?? ?? 68 ?? ?? ?? ?? 8B CF E8 ?? ?? ?? ?? EB 17|2D 8D 45 ?? C6 45 ?? 00", 32);
    s.rSilAddDedup = ScanAob(txt.data(), txt.size(), txtRva,
        "56 53 E8 ?? ?? ?? ?? 8B 73 24 83 C4 08 8B 36 80 7E 0D 00 0F 85 ?? ?? ?? ?? 80 7D ?? 00 BB|0F ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 66 8B 45 ?? 0F 57 C0 8B 7E 10", 25);
    s.rSilAddTail = ScanAob(txt.data(), txt.size(), txtRva,
        "80 7E 0D 00 0F 84 ?? ?? ?? ?? 8B 5D ?? 80 7D ?? 00 75|EB 0B 6A 00 53 E8 ?? ?? ?? ?? 83 C4 08 5F 5E 5B 8B E5 5D C2 04 00", 17);
    s.rSilKeepCacheHeal = ScanAob(txt.data(), txt.size(), txtRva,
        "3B 73 3C 74 03 89 73 3C 80 7B 34 00 75|EB 0C 8D 45 08 50 8D 4B 44 E8 ?? ?? ?? ?? 8B 4D ??", 12);
    s.rPrecacheCamo1 = ScanAob(txt.data(), txt.size(), txtRva,
        "8B CE 6A 01 E8 ?? ?? ?? ?? 56 E8|90 ?? ?? ?? ?? 53 56 E8 ?? ?? ?? ?? 56 E8|90 ?? ?? ?? ?? 8B 8D ?? ?? FF FF 83 C4 10", 10);
    s.rPrecacheCamo2 = s.rPrecacheCamo1 ? ResolveX86PrecacheCamo2(txt.data(), txt.size(), txtRva, s.rPrecacheCamo1) : 0;

    // 2. Tier 3 RSA 2048 signed remote hotfix manifest (ONLY invoked when 1+ required slot missed locally)
    auto hasAnyMissing = [&]() -> bool {
        return !s.rSwitchT || !s.rLoopB || !s.rGetFps || !s.rSetFps || (!s.rWin10 && !skipWin10) ||
               !s.rUpdRoundf || !s.rUpdSnap1 || !s.rUpdSnap2 || !s.rUpdSnap3 || !s.rUpdRotSnap ||
               !s.rRotBr || !s.rRotAcc || !s.rSilVisDup || !s.rSilAddDedup || !s.rSilAddTail ||
               !s.rPrecacheCamo1 || !s.rPrecacheCamo2;
    };

    if (manifestProvider && hasAnyMissing()) {
        for (int pass = 0; pass < 2 && hasAnyMissing(); ++pass) {
            SignedSigManifest mf{};
            if (!manifestProvider(false, pass == 1, mf)) continue;
            if (CompareSemver(mf.latestModVersion, kModVersion) > 0) {
                report.newerVersionAvailable = mf.latestModVersion;
            }
            auto trySlot = [&](uint32_t& dst, const char* slotName) {
                if (dst) return;
                uint32_t cand = EvaluateManifestRulesForSlot(txt.data(), txt.size(), txtRva, mf, slotName);
                if (cand) {
                    dst = cand;
                    report.usedRemoteHotfix = true;
                }
            };
            trySlot(s.rSwitchT, "SwitchT");
            trySlot(s.rLoopB, "LoopB");
            trySlot(s.rGetFps, "GetFps");
            trySlot(s.rSetFps, "SetFps");
            trySlot(s.rWin10, "Win10");
            trySlot(s.rUpdRoundf, "UpdRoundf");
            trySlot(s.rUpdSnap1, "UpdSnap1");
            if (!s.rUpdSnap2 && s.rUpdSnap1) {
                s.rUpdSnap2 = ResolveX86UpdSnap2(txt.data(), txt.size(), txtRva, s.rUpdSnap1);
            }
            trySlot(s.rUpdSnap2, "UpdSnap2");
            trySlot(s.rUpdSnap3, "UpdSnap3");
            trySlot(s.rUpdRotSnap, "UpdRotSnap");
            trySlot(s.rRotBr, "RotBr");
            trySlot(s.rRotAcc, "RotAcc");
            trySlot(s.rSilVisDup, "SilVisDup");
            trySlot(s.rSilAddDedup, "SilAddDedup");
            trySlot(s.rSilAddTail, "SilAddTail");
            trySlot(s.rPrecacheCamo1, "PrecacheCamo1");
            if (!s.rPrecacheCamo2 && s.rPrecacheCamo1) {
                s.rPrecacheCamo2 = ResolveX86PrecacheCamo2(txt.data(), txt.size(), txtRva, s.rPrecacheCamo1);
            }
            trySlot(s.rPrecacheCamo2, "PrecacheCamo2");

            if (!s.rGetFps && s.rLoopB) {
                s.rGetFps = ResolveGetFpsNearLoopB(txt.data(), txt.size(), txtRva, base, false, s.rLoopB);
            }
            if (!s.fpsLimRva) s.fpsLimRva = extractFpsLimit(s.rGetFps, s.rSetFps);
            if (!s.rSetFps && s.fpsLimRva) {
                s.rSetFps = ResolveSetFpsFromLimitRva(txt.data(), txt.size(), txtRva, base, false, s.fpsLimRva);
            }
        }
    }

    if (!s.fpsLimRva) s.fpsLimRva = extractFpsLimit(s.rGetFps, s.rSetFps);
    return s;
}

} // namespace

void ApplySystemPerformanceOptimizations(HANDLE hProc, DWORD pid, ModSessionState* sess,
                                         bool allowSwapEffectUpgrade,
                                         SwapTokenState* outExeSwapBefore,
                                         bool* outRegOk) {
    if (sess) {
        sess->origPriority = GetPriorityClass(hProc);
        if (!sess->origPriority) sess->origPriority = NORMAL_PRIORITY_CLASS;
    }
    SetPriorityClass(hProc, HIGH_PRIORITY_CLASS);

    auto pSetProcessInfo = runtime::Api().pSetProcInfo;
    if (pSetProcessInfo) {
        PROCESS_POWER_THROTTLING_STATE pt{};
        pt.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        pt.StateMask = 0;
        if (!pSetProcessInfo(hProc, ProcessPowerThrottling, &pt, sizeof(pt))) {
            pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
            pSetProcessInfo(hProc, ProcessPowerThrottling, &pt, sizeof(pt));
        }
    }
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);

    wchar_t exePath[MAX_PATH * 2]{};
    DWORD exeLen = static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0]));
    if (QueryFullProcessImageNameW(hProc, 0, exePath, &exeLen) && exeLen > 0) {
        bool regOk = EnsureExeGpuPreferences(exePath, allowSwapEffectUpgrade, outExeSwapBefore);
        if (outRegOk) *outRegOk = regOk;
    }

    HKEY hkDvr = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore", 0, NULL, 0, KEY_SET_VALUE, NULL, &hkDvr, NULL) == ERROR_SUCCESS) {
        DWORD dvr = 0, fse = 2;
        RegSetValueExW(hkDvr, L"GameDVR_Enabled", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&dvr), 4);
        RegSetValueExW(hkDvr, L"GameDVR_FSEBehaviorMode", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&fse), 4);
        RegCloseKey(hkDvr);
    }

    uintptr_t cefBase = 0, cefEnd = 0;
    {
        HANDLE hModSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (hModSnap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me{};
            me.dwSize = sizeof(me);
            if (Module32FirstW(hModSnap, &me)) {
                do {
                    if (_wcsicmp(me.szModule, L"libcef.dll") == 0) {
                        cefBase = reinterpret_cast<uintptr_t>(me.modBaseAddr);
                        cefEnd  = cefBase + static_cast<uintptr_t>(me.modBaseSize);
                        break;
                    }
                } while (Module32NextW(hModSnap, &me));
            }
            CloseHandle(hModSnap);
        }
    }
    using FnNtQit = LONG (NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    FnNtQit pNtQit = nullptr;
    if (HMODULE hNt = GetModuleHandleW(L"ntdll.dll")) {
        pNtQit = reinterpret_cast<FnNtQit>(GetProcAddress(hNt, "NtQueryInformationThread"));
    }

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        DWORD mainTid = 0;
        uint64_t earliestCreate = UINT64_MAX;
        struct TidCpu { DWORD tid; uint64_t cpu100ns; uint64_t create100ns; bool isCef; };
        std::vector<TidCpu> tids;
        if (Thread32First(hSnap, &te)) {
            do {
                if (te.th32OwnerProcessID == pid) {
                    if (mainTid == 0) mainTid = te.th32ThreadID;
                    HANDLE ht = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
                    if (!ht) ht = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                    if (ht) {
                        FILETIME ftC{}, ftE{}, ftK{}, ftU{};
                        if (GetThreadTimes(ht, &ftC, &ftE, &ftK, &ftU)) {
                            uint64_t ct = (static_cast<uint64_t>(ftC.dwHighDateTime) << 32) | ftC.dwLowDateTime;
                            uint64_t kt = (static_cast<uint64_t>(ftK.dwHighDateTime) << 32) | ftK.dwLowDateTime;
                            uint64_t ut = (static_cast<uint64_t>(ftU.dwHighDateTime) << 32) | ftU.dwLowDateTime;
                            bool isCef = false;
                            if (pNtQit && cefBase != 0 && cefEnd > cefBase) {
                                uintptr_t startAddr = 0;
                                ULONG retLen = 0;
                                if (pNtQit(ht, 9, &startAddr, sizeof(startAddr), &retLen) == 0) {
                                    if (startAddr >= cefBase && startAddr < cefEnd) isCef = true;
                                }
                            }
                            tids.push_back({ te.th32ThreadID, kt + ut, ct, isCef });
                            if (ct < earliestCreate) { earliestCreate = ct; mainTid = te.th32ThreadID; }
                        }
                        CloseHandle(ht);
                    }
                }
            } while (Thread32Next(hSnap, &te));
        }
        CloseHandle(hSnap);
        DWORD renderTid = 0;
        uint64_t bestCpu = 0;
        for (const auto& tc : tids) {
            if (tc.tid != mainTid && !tc.isCef && tc.cpu100ns > bestCpu) {
                bestCpu = tc.cpu100ns;
                renderTid = tc.tid;
            }
        }
        if (mainTid != 0) {
            HANDLE ht = OpenThread(THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, mainTid);
            if (ht) {
                if (sess) {
                    sess->mainTid = mainTid;
                    int tp = GetThreadPriority(ht);
                    sess->origThreadPrio = (tp != THREAD_PRIORITY_ERROR_RETURN) ? tp : THREAD_PRIORITY_NORMAL;
                }
                SetThreadPriority(ht, THREAD_PRIORITY_HIGHEST);
                CloseHandle(ht);
            }
        }
        if (renderTid != 0 && renderTid != mainTid) {
            HANDLE ht = OpenThread(THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, renderTid);
            if (ht) {
                if (sess) {
                    sess->renderTid = renderTid;
                    int tp = GetThreadPriority(ht);
                    sess->origRenderThreadPrio = (tp != THREAD_PRIORITY_ERROR_RETURN) ? tp : THREAD_PRIORITY_NORMAL;
                }
                SetThreadPriority(ht, THREAD_PRIORITY_HIGHEST);
                CloseHandle(ht);
            }
        }
    }
}

void RevertModEffects(ModSessionState& sess, bool fastClose) {
    (void)fastClose;
    // Always release process-local high-resolution timer & display keep-awake immediately on revert.
    ReleaseHighResTimerPeriod();
    SetThreadExecutionState(ES_CONTINUOUS);

    if (!sess.hProc) return;
    if (WaitForSingleObject(sess.hProc, 0) != WAIT_TIMEOUT) {
        sess.backups.clear();
        return;
    }

    // Lock-free, crash-proof RW data revert (ZERO ScopedProcessFreeze, ZERO VirtualProtectEx, ZERO .text overwrites):
    // Drops rGetFps / x86 SwitchT / *fpsLimVa cleanly to safe stock 60 FPS (or 30), bypasses pacing (ticks=0 -> Sleep),
    // and flips Trial Aim Snap back to 0.1f while rLoopB+5 stays a safe 0x90 NOP. Game stays running cleanly so the user
    // can finish their match and either press R in the restarted terminal to launch stock Blitz or paste a license key.
    uint32_t restoreFps = (sess.origFpsLimit >= 30 && sess.origFpsLimit < 60) ? sess.origFpsLimit : 60u;
    if (sess.caveBase) {
        uint64_t zeroTicks = 0;
        uint32_t expFlag = 1u;
        uint64_t expiredLease = 1ULL;
        uint32_t zeroPres = 0;
        uint32_t snap01 = 0x3DCCCCCDu; // 0.1f
        SIZE_T bw = 0;
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x1C), &expFlag, 4, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x50), &expiredLease, 8, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x04), &restoreFps, 4, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x08), &zeroTicks, 8, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x60), &zeroPres, 4, &bw);
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.caveBase + 0x80), &snap01, 4, &bw);
    }
    if (sess.fpsLimRva) {
        SIZE_T bw = 0;
        WriteProcessMemory(sess.hProc, reinterpret_cast<LPVOID>(sess.baseAddr + sess.fpsLimRva), &restoreFps, 4, &bw);
    }

    // Restore Windows 11 default ProcessPowerThrottling (re-enables per-process timer isolation & EcoQoS default)
    auto pSetProcessInfo = runtime::Api().pSetProcInfo;
    if (pSetProcessInfo) {
        PROCESS_POWER_THROTTLING_STATE pt{};
        pt.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        pt.ControlMask = 0;
        pt.StateMask = 0;
        pSetProcessInfo(sess.hProc, ProcessPowerThrottling, &pt, sizeof(pt));
    }
    DWORD targetPrio = sess.isTrialSession
        ? NORMAL_PRIORITY_CLASS
        : (sess.origPriority ? sess.origPriority : NORMAL_PRIORITY_CLASS);
    SetPriorityClass(sess.hProc, targetPrio);
    if (sess.mainTid) {
        HANDLE ht = OpenThread(THREAD_SET_INFORMATION, FALSE, sess.mainTid);
        if (ht) {
            SetThreadPriority(ht, sess.isTrialSession ? THREAD_PRIORITY_NORMAL : sess.origThreadPrio);
            CloseHandle(ht);
        }
    }
    if (sess.renderTid) {
        HANDLE ht = OpenThread(THREAD_SET_INFORMATION, FALSE, sess.renderTid);
        if (ht) {
            SetThreadPriority(ht, sess.isTrialSession ? THREAD_PRIORITY_NORMAL : sess.origRenderThreadPrio);
            CloseHandle(ht);
        }
    }
    sess.backups.clear();
}

bool PreflightCheckCoreSignaturesX86(HANDLE hp, uintptr_t base, const std::vector<uint8_t>& txt, uint32_t txtRva,
                                     const Kernel32Iat& iat, bool skipWin10, PatchReport& report,
                                     const AuthProof& proof, SigManifestProvider manifestProvider) {
    report = PatchReport{};
    if (!proof.isValid()) return false;
    const uint32_t caveMagic = proof.deriveCaveMagic();
    if (caveMagic == 0) return false;

    PatchSitesX86 s = ResolvePatchSitesX86(hp, base, txt, txtRva, iat, caveMagic, skipWin10, report, manifestProvider);
    bool loopHookable = false;
    if (s.rLoopB && iat.pQpcRva && iat.pSleepRva) {
        uint8_t curLb[6]{};
        if (ReadMem(hp, base + s.rLoopB, curLb, 6)) {
            if ((curLb[0] == 0xFF && curLb[1] == 0x15) || curLb[0] == 0xE8) {
                loopHookable = true;
            }
        }
    }
    bool switchHookable = false;
    if (s.rSwitchT) {
        uint8_t curSw[8]{};
        if (ReadMem(hp, base + s.rSwitchT, curSw, 8)) {
            if ((curSw[0] == 0x8D && curSw[3] == 0xE9) || curSw[0] == 0xE9) {
                switchHookable = true;
            }
        }
    }
    report.fpsCoreOk = switchHookable && (s.rGetFps != 0) && (s.rSetFps != 0) && (s.rWin10 != 0 || skipWin10);
    report.pacerOk = loopHookable;
    return report.fpsCoreOk && report.pacerOk;
}

bool ApplyPatchesX86(HANDLE hp, uintptr_t base, const std::vector<uint8_t>& txt, uint32_t txtRva,
                     const Kernel32Iat& iat, uint32_t targetFps, PatchReport& report,
                     const AuthProof& proof, ModSessionState* sess,
                     const RdataSlice* rdata, SigManifestProvider manifestProvider) {
    report = PatchReport{};
    if (!proof.isValid()) return false;
    const uint32_t caveMagic = proof.deriveCaveMagic();
    if (caveMagic == 0) return false;

    bool skipWin10 = (sess && sess->skipWin10Patch);
    PatchSitesX86 s = ResolvePatchSitesX86(hp, base, txt, txtRva, iat, caveMagic, skipWin10, report, manifestProvider);
    uint32_t rSwitchT = s.rSwitchT;
    uint32_t rLoopB = s.rLoopB;
    uint32_t rPresentBuf = s.rPresentBuf;
    uint32_t rGetFps = s.rGetFps;
    uint32_t rSetFps = s.rSetFps;
    uint32_t fpsLimRva = s.fpsLimRva;
    uint32_t rWin10 = s.rWin10;
    uint32_t updRoundfLen = s.updRoundfLen;
    uint32_t rUpdRoundf = s.rUpdRoundf;
    uint32_t rUpdRotRoundf = s.rUpdRotRoundf;
    uint32_t rUpdSnap1 = s.rUpdSnap1;
    uint32_t rUpdSnap2 = s.rUpdSnap2;
    uint32_t rUpdSnap3 = s.rUpdSnap3;
    uint32_t rUpdRotSnap = s.rUpdRotSnap;
    uint32_t rUpdRotSnap2 = s.rUpdRotSnap2;
    uint32_t rRotBr = s.rRotBr;
    uint32_t rRotAcc = s.rRotAcc;
    uint32_t rSilVisDup = s.rSilVisDup;
    uint32_t rSilAddDedup = s.rSilAddDedup;
    uint32_t rSilAddTail = s.rSilAddTail;
    uint32_t rSilKeepCacheHeal = s.rSilKeepCacheHeal;
    uint32_t rPrecacheCamo1 = s.rPrecacheCamo1;
    uint32_t rPrecacheCamo2 = s.rPrecacheCamo2;

    // 3. Apply Core FPS Unlock & Win10 patches atomically (IP-safe freeze across ALL multi-byte sites)
    DWORD targetPid = sess ? sess->pid : GetProcessId(hp);
    std::vector<std::pair<uintptr_t, size_t>> guardRanges;
    if (rLoopB) guardRanges.push_back({ base + rLoopB, 6 });
    if (rPresentBuf) guardRanges.push_back({ base + rPresentBuf, 7 });
    if (rSwitchT) guardRanges.push_back({ base + rSwitchT, 8 });
    if (rGetFps) guardRanges.push_back({ base + rGetFps, 6 });
    if (rSetFps) guardRanges.push_back({ base + rSetFps, 13 });
    if (rWin10) guardRanges.push_back({ base + rWin10, 3 });
    if (rUpdRoundf) guardRanges.push_back({ base + rUpdRoundf, updRoundfLen });
    if (rUpdRotRoundf) guardRanges.push_back({ base + rUpdRotRoundf, 48 });
    if (rSilAddDedup) guardRanges.push_back({ base + rSilAddDedup, 17 });
    if (rPrecacheCamo1) guardRanges.push_back({ base + rPrecacheCamo1, 5 });
    if (rPrecacheCamo2) guardRanges.push_back({ base + rPrecacheCamo2, 5 });
    ScopedProcessFreeze freeze(hp, targetPid, false, guardRanges);
    if (!freeze.isFrozen()) {
        ++report.failCount;
        return false;
    }
    // Fail-safe guard: BattleCamera::UpdateRotation quantizes roundf(avgDt * 100.0f) / 100.0f to 0.0f
    // at >= 200 FPS unless rUpdRotRoundf is patched. If a future game update ever misses rUpdRotRoundf,
    // clamp cleanly to 195 FPS rather than letting camera yaw/pitch collapse into slow motion.
    if (!rUpdRotRoundf && targetFps > 195u) {
        targetFps = 195u;
    }
    report.appliedTargetFps = targetFps;
    uint8_t fpsB[4];
    memcpy(fpsB, &targetFps, 4);

    // 3a. Capture stock FPS limit & deploy/reuse 32-bit CM67 W^X Cave FIRST
    uint32_t origFpsLimit = 60;
    if (fpsLimRva) {
        uint32_t curLim = 60;
        if (ReadMem(hp, base + fpsLimRva, &curLim, 4) && curLim >= 30 && curLim <= 120) {
            origFpsLimit = curLim;
        }
        if (sess) {
            sess->fpsLimRva = fpsLimRva;
            sess->origFpsLimit = origFpsLimit;
        }
    }

    uintptr_t activeCaveBase = 0;
    bool swOk = false;
    if (rLoopB && iat.pQpcRva && iat.pSleepRva) {
        LARGE_INTEGER qf{};
        QueryPerformanceFrequency(&qf);
        uint64_t qpcFreq = (qf.QuadPart > 0) ? static_cast<uint64_t>(qf.QuadPart) : 10000000ULL;
        uint64_t ticks = ComputePacerTicksPerFrame(qpcFreq, targetFps);
        uint64_t spinMargin = ComputeAdaptiveSpinMarginTicks(qpcFreq, targetFps);

        if (rPresentBuf) {
            uint8_t pb[7]{};
            if (ReadMem(hp, base + rPresentBuf, pb, 7) && pb[0] == 0xE8 && pb[5] == 0x90 && pb[6] == 0x90) {
                static constexpr uint8_t origPres[7] = { 0x6A, 0x00, 0x51, 0x52, 0xFF, 0x50, 0x20 };
                PatchVerified(hp, base, rPresentBuf, origPres, 7, nullptr);
            }
        }

        uint32_t switchJoinVa = 0;
        bool swWasVanilla = false;
        if (rSwitchT) {
            uint8_t curSw[8]{};
            ReadMem(hp, base + rSwitchT, curSw, 8);
            if (curSw[0] == 0x8D && curSw[3] == 0xE9) {
                int32_t jRel = *reinterpret_cast<int32_t*>(curSw + 4);
                switchJoinVa = static_cast<uint32_t>(base) + rSwitchT + 8 + static_cast<uint32_t>(jRel);
                swWasVanilla = true;
            } else if (curSw[0] == 0xE9) {
                int32_t tRel = *reinterpret_cast<int32_t*>(curSw + 1);
                uint32_t tramp = static_cast<uint32_t>(base) + rSwitchT + 5 + static_cast<uint32_t>(tRel);
                uint8_t tr[20]{};
                if (ReadMem(hp, tramp, tr, 20)) {
                    if (tr[0] == 0x83 && tr[1] == 0x3D && tr[9] == 0x8B && tr[10] == 0x3D && tr[15] == 0xE9) {
                        switchJoinVa = tramp + 20 + *reinterpret_cast<uint32_t*>(tr + 16);
                    } else if (tr[0] == 0x8B && tr[1] == 0x3D && tr[6] == 0xE9) {
                        switchJoinVa = tramp + 11 + *reinterpret_cast<uint32_t*>(tr + 7);
                    } else if (tr[0] == 0xBF && tr[5] == 0xE9) {
                        switchJoinVa = tramp + 10 + *reinterpret_cast<uint32_t*>(tr + 6);
                    }
                }
            }
        }

        uint8_t curLb[6]{};
        ReadMem(hp, base + rLoopB, curLb, 6);
        uintptr_t existingCave = 0;
        uintptr_t legacyCave = 0;
        bool legacyIsCrm6 = false;
        if (curLb[0] == 0xE8) {
            int32_t rel = *reinterpret_cast<int32_t*>(curLb + 1);
            uintptr_t cand = static_cast<uintptr_t>(static_cast<uint32_t>(base) + rLoopB + 5u + static_cast<uint32_t>(rel));
            uint32_t mag = 0;
            if (cand >= kCaveCodeOffset && ReadMem(hp, cand - kCaveCodeOffset, &mag, 4)) {
                if (mag == caveMagic) {
                    existingCave = cand - kCaveCodeOffset;
                } else if (mag == kCaveMagicCrm69 || mag == kCaveMagicCrm68 || mag == kCaveMagicCrm67 || mag == kCaveMagicCrm66) {
                    legacyCave = cand - kCaveCodeOffset;
                    legacyIsCrm6 = true;
                }
            }
            if (!existingCave && !legacyCave && cand >= 0x80 && ReadMem(hp, cand - 0x80, &mag, 4)) {
                if (mag == kCaveMagicCrm65 || mag == kCaveMagicCrm64 || mag == kCaveMagicCrm63 ||
                    mag == kCaveMagicCrm62 || mag == kCaveMagicCrm61 || mag == kCaveMagicCrm6) {
                    legacyCave = cand - 0x80;
                    legacyIsCrm6 = true;
                }
            }
            if (!existingCave && !legacyCave && cand >= 0x60 && ReadMem(hp, cand - 0x60, &mag, 4) &&
                (mag == kCaveMagicCrm5 || mag == kCaveMagicV24 || mag == kCaveMagicCrm4)) {
                legacyCave = cand - 0x60;
            }
        }

        LARGE_INTEGER qn{};
        QueryPerformanceCounter(&qn);
        uint64_t initLeaseQpc = proof.computeInitialLeaseQpc(static_cast<uint64_t>(qn.QuadPart),
                                                             qpcFreq);
        bool forceSpin = (sess && sess->forceSpinPacer);

        if (existingCave) {
            uint32_t savedOrig = 60;
            if (ReadMem(hp, existingCave + 0x18, &savedOrig, 4) && savedOrig >= 30 && savedOrig <= 120) {
                origFpsLimit = savedOrig;
                if (sess) sess->origFpsLimit = savedOrig;
            }
            uint32_t savedLimVa = 0;
            if (!fpsLimRva && ReadMem(hp, existingCave + 0x30, &savedLimVa, 4) &&
                savedLimVa > static_cast<uint32_t>(base) && (savedLimVa - static_cast<uint32_t>(base)) < 0x10000000u) {
                fpsLimRva = savedLimVa - static_cast<uint32_t>(base);
                if (sess) sess->fpsLimRva = fpsLimRva;
            }

            uint32_t zeroExp = 0;
            uint32_t zeroSnap = 0;
            SIZE_T bw = 0;
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x04), &targetFps, 4, &bw);
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x08), &ticks, 8, &bw);
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x10), &spinMargin, 8, &bw);
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x1C), &zeroExp, 4, &bw);
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x50), &initLeaseQpc, 8, &bw);
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x80), &zeroSnap, 4, &bw);
            uint64_t curH = 0;
            if (ReadMem(hp, existingCave + 0x58, &curH, 8)) {
                if (forceSpin && curH != 0) {
                    uint64_t z = 0;
                    WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x58), &z, 8, &bw);
                } else if (!forceSpin && curH == 0) {
                    uint64_t newH = CreateHighResRemoteTimer(hp);
                    if (newH) WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x58), &newH, 8, &bw);
                }
            }
            if (switchJoinVa) {
                if (rSwitchT && swWasVanilla) {
                    int32_t relSw = static_cast<int32_t>(static_cast<uint32_t>(existingCave + kCaveSwitchOffset) -
                                                         (static_cast<uint32_t>(base) + rSwitchT + 5));
                    uint8_t swHook[8] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90 };
                    memcpy(swHook + 1, &relSw, 4);
                    swOk = ApplyPatchLogged(hp, base, rSwitchT, swHook, 8, report, sess);
                } else {
                    swOk = true;
                }
            }
            activeCaveBase = existingCave;
            if (sess) sess->caveBase = existingCave;
            ++report.okCount;
            report.pacerOk = true;
            if (!swOk) ++report.failCount;
        } else if (legacyCave || (curLb[0] == 0xFF && curLb[1] == 0x15)) {
            if (legacyCave && legacyIsCrm6) {
                uint32_t savedOrig = 60;
                if (ReadMem(hp, legacyCave + 0x18, &savedOrig, 4) && savedOrig >= 30 && savedOrig <= 120) {
                    origFpsLimit = savedOrig;
                    if (sess) sess->origFpsLimit = savedOrig;
                }
                uint32_t savedLimVa = 0;
                if (!fpsLimRva && ReadMem(hp, legacyCave + 0x30, &savedLimVa, 4) &&
                    savedLimVa > static_cast<uint32_t>(base) && (savedLimVa - static_cast<uint32_t>(base)) < 0x10000000u) {
                    fpsLimRva = savedLimVa - static_cast<uint32_t>(base);
                    if (sess) sess->fpsLimRva = fpsLimRva;
                }
            }
            uintptr_t caveBase = reinterpret_cast<uintptr_t>(
                VirtualAllocEx(hp, NULL, kCaveTotalSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            if (!caveBase || caveBase > 0xFFFF0000ULL) {
                if (caveBase) VirtualFreeEx(hp, reinterpret_cast<LPVOID>(caveBase), 0, MEM_RELEASE);
                ++report.failCount;
            } else {
                Crm6TimerBindings tb = PrepareCrm6Timers(hp, targetPid, false, qpcFreq, forceSpin, targetFps);
                auto closeRemoteTimer = [&]() {
                    if (tb.hTimerLoop) {
                        DuplicateHandle(hp, reinterpret_cast<HANDLE>(tb.hTimerLoop), NULL, NULL, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
                        tb.hTimerLoop = 0;
                    }
                };
                uint32_t fpsLimVa32 = fpsLimRva ? (static_cast<uint32_t>(base) + fpsLimRva) : 0u;
                auto cave = BuildX86Cave(static_cast<uint32_t>(caveBase), targetFps, ticks,
                                         static_cast<uint32_t>(base + iat.pQpcRva),
                                         static_cast<uint32_t>(base + iat.pSleepRva),
                                         switchJoinVa ? switchJoinVa : static_cast<uint32_t>(caveBase + kCaveSwitchOffset),
                                         tb, 0u, proof, origFpsLimit, fpsLimVa32);
                if (cave.size() < kCaveSwitchOffset + 11u) {
                    closeRemoteTimer();
                    VirtualFreeEx(hp, reinterpret_cast<LPVOID>(caveBase), 0, MEM_RELEASE);
                    ++report.failCount;
                } else {
                    memcpy(cave.data() + 0x50, &initLeaseQpc, 8);
                    SIZE_T bw = 0;
                    DWORD oldCodeProt = 0;
                    if (!WriteProcessMemory(hp, reinterpret_cast<LPVOID>(caveBase), cave.data(), cave.size(), &bw) ||
                        bw != cave.size() ||
                        !VirtualProtectEx(hp, reinterpret_cast<LPVOID>(caveBase + kCaveCodeOffset), 0x1000, PAGE_EXECUTE_READ, &oldCodeProt)) {
                        closeRemoteTimer();
                        VirtualFreeEx(hp, reinterpret_cast<LPVOID>(caveBase), 0, MEM_RELEASE);
                        ++report.failCount;
                    } else {
                        FlushInstructionCache(hp, reinterpret_cast<LPCVOID>(caveBase + kCaveCodeOffset), 0x1000);
                        int32_t relLb = static_cast<int32_t>(static_cast<uint32_t>(caveBase + kCaveCodeOffset) -
                                                             (static_cast<uint32_t>(base) + rLoopB + 5));
                        uint8_t lbHook[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
                        memcpy(lbHook + 1, &relLb, 4);
                        report.pacerOk = ApplyPatchLogged(hp, base, rLoopB, lbHook, 6, report, sess);

                        if (report.pacerOk) {
                            activeCaveBase = caveBase;
                            if (sess) sess->caveBase = caveBase;
                        } else {
                            closeRemoteTimer();
                            VirtualFreeEx(hp, reinterpret_cast<LPVOID>(caveBase), 0, MEM_RELEASE);
                        }

                        if (report.pacerOk && rSwitchT && switchJoinVa) {
                            int32_t relSw = static_cast<int32_t>(static_cast<uint32_t>(caveBase + kCaveSwitchOffset) -
                                                                 (static_cast<uint32_t>(base) + rSwitchT + 5));
                            uint8_t swHook[8] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90 };
                            memcpy(swHook + 1, &relSw, 4);
                            swOk = ApplyPatchLogged(hp, base, rSwitchT, swHook, 8, report, sess);
                        } else {
                            ++report.failCount;
                        }

                        if (report.pacerOk && legacyCave) {
                            uint64_t zeroTicks = 0;
                            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(legacyCave + 0x08), &zeroTicks, 8, &bw);
                            if (legacyIsCrm6) {
                                uint32_t zeroPres = 0;
                                WriteProcessMemory(hp, reinterpret_cast<LPVOID>(legacyCave + 0x60), &zeroPres, 4, &bw);
                            }
                        }
                    }
                }
            }
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
        if (!rSwitchT) ++report.failCount;
    }

    // 3b. Core FPS Unlock & Win10 patches (rGetFps dynamically reads caveBase + 0x04!)
    if (fpsLimRva) {
        ApplyPatchLogged(hp, base, fpsLimRva, fpsB, 4, report, sess);
    }

    bool gfOk = false, sfOk = false, w10Ok = false;
    if (rGetFps) {
        if (activeCaveBase != 0 && activeCaveBase <= 0xFFFF0000ULL) {
            uint32_t fpsSlotVa = static_cast<uint32_t>(activeCaveBase + 0x04);
            uint8_t gf[6] = { 0xA1, 0, 0, 0, 0, 0xC3 };
            memcpy(gf + 1, &fpsSlotVa, 4);
            gfOk = ApplyPatchLogged(hp, base, rGetFps, gf, 6, report, sess);
        } else {
            uint8_t gf[6] = { 0xB8, fpsB[0], fpsB[1], fpsB[2], fpsB[3], 0xC3 };
            gfOk = ApplyPatchLogged(hp, base, rGetFps, gf, 6, report, sess);
        }
    } else {
        ++report.failCount;
    }

    if (rSetFps) {
        static constexpr uint8_t sf[13] = { 0xC3,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90 };
        sfOk = ApplyPatchLogged(hp, base, rSetFps, sf, sizeof(sf), report, sess);
    } else {
        ++report.failCount;
    }

    {
        static constexpr uint8_t w10[3] = { 0xB0, 0x01, 0xC3 };
        uint8_t curW10[3]{};
        bool readW10 = (rWin10 != 0) && ReadMem(hp, base + rWin10, curW10, 3);
        bool alreadyPatchedW10 = readW10 && (memcmp(curW10, w10, 3) == 0);
        if (skipWin10) {
            ++report.okCount;
            w10Ok = true;
            if (sess && alreadyPatchedW10) sess->legacyWin10Patched = true;
        } else if (rWin10) {
            if (sess && readW10 && !alreadyPatchedW10) sess->win10WasUnpatched = true;
            w10Ok = ApplyPatchLogged(hp, base, rWin10, w10, sizeof(w10), report, sess);
        } else {
            ++report.failCount;
        }
    }

    // 4. Precision 1:1 Aim fixes (Trial Mode routes Aim Snap through CM67 Page 0 +0x80!)
    bool rbOk = false, raOk = false, rfOk = false;
    if (rRotBr) {
        uint8_t curBr[2]{};
        if (ReadMem(hp, base + rRotBr, curBr, 2) && (curBr[0] == 0x74 || curBr[0] == 0x75)) {
            uint8_t rb[2] = { 0x75, curBr[1] };
            rbOk = ApplyPatchLogged(hp, base, rRotBr, rb, sizeof(rb), report, sess);
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    if (rRotAcc) {
        uint8_t insn[8]{};
        if (ReadMem(hp, base + rRotAcc, insn, 8) &&
            insn[0] == 0xF3 && insn[1] == 0x0F && (insn[2] == 0x58 || insn[2] == 0x10) && insn[3] == 0x05) {
            uint32_t absVa = *reinterpret_cast<uint32_t*>(insn + 4);
            float fval = 0.0f;
            ReadMem(hp, static_cast<uintptr_t>(absVa), &fval, 4);
            if (fval == 1.0f) {
                const uint8_t op = 0x10;
                raOk = ApplyPatchLogged(hp, base, rRotAcc + 2, &op, 1, report, sess);
            } else {
                ++report.failCount;
            }
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    if (rUpdRoundf) {
        if (updRoundfLen == 54) {
            uint8_t cur[54]{};
            if (ReadMem(hp, base + rUpdRoundf, cur, sizeof(cur))) {
                if (cur[0] == 0xF3 && cur[1] == 0x0F && cur[2] == 0x11 &&
                    (cur[3] & 0xC7) == 0x44 && cur[4] == 0x24 &&
                    cur[6] == 0xEB && cur[7] == 0x2E) {
                    ++report.okCount;
                    rfOk = true;
                } else if (cur[0] == 0xF3 && cur[1] == 0x0F && cur[2] == 0x59 && cur[3] == 0x05 &&
                           cur[8] == 0x51 && cur[9] == 0xF3 && cur[10] == 0x0F && cur[11] == 0x11 &&
                           (cur[12] & 0xC7) == 0x44 && cur[13] == 0x24 && cur[14] >= 4u &&
                           cur[43] == 0x83 && cur[44] == 0xC4 && cur[45] == 0x04) {
                    uint8_t r54[54];
                    memset(r54, 0x90, sizeof(r54));
                    memcpy(r54, cur + 9, 6);
                    r54[5] = static_cast<uint8_t>(cur[14] - 4u);
                    r54[6] = 0xEB; r54[7] = 0x2E;
                    rfOk = ApplyPatchLogged(hp, base, rUpdRoundf, r54, sizeof(r54), report, sess);
                } else {
                    ++report.failCount;
                }
            } else {
                ++report.failCount;
            }
        } else {
            uint8_t r48[48];
            memset(r48, 0x90, sizeof(r48));
            r48[0] = 0xEB; r48[1] = 0x2E;
            rfOk = ApplyPatchLogged(hp, base, rUpdRoundf, r48, sizeof(r48), report, sess);
        }
    } else {
        ++report.failCount;
    }

    bool rfRotOk = true;
    if (rUpdRotRoundf) {
        rfRotOk = false;
        uint8_t cur[48]{};
        if (ReadMem(hp, base + rUpdRotRoundf, cur, sizeof(cur))) {
            if (cur[0] == 0xC6 && cur[1] == 0x45 && cur[3] == 0x00 &&
                cur[4] == 0xEB && cur[5] == 0x2A) {
                ++report.okCount;
                rfRotOk = true;
            } else if (cur[0] == 0xF3 && cur[1] == 0x0F && cur[2] == 0x59 && cur[3] == 0x05 &&
                       cur[8] == 0x51 && cur[9] == 0xC6 && cur[10] == 0x45 && cur[12] == 0x00 &&
                       cur[37] == 0x83 && cur[38] == 0xC4 && cur[39] == 0x04 &&
                       cur[40] == 0xF3 && cur[41] == 0x0F && cur[42] == 0x5E && cur[43] == 0x05) {
                uint8_t r48[48];
                memset(r48, 0x90, sizeof(r48));
                memcpy(r48, cur + 9, 4); // preserve mov byte ptr [ebp-1], 0
                r48[4] = 0xEB; r48[5] = 0x2A; // jmp +42 to +48, skipping roundf(avgDt*100)/100
                rfRotOk = ApplyPatchLogged(hp, base, rUpdRotRoundf, r48, sizeof(r48), report, sess);
            } else {
                ++report.failCount;
            }
        } else {
            ++report.failCount;
        }
    }

    uint32_t trialSnapVa32 = (proof.hasActiveLease() && activeCaveBase != 0 && activeCaveBase <= 0xFFFF0000ULL)
        ? static_cast<uint32_t>(activeCaveBase + 0x80)
        : 0u;
    bool sn1Ok = FixSnapAbsX86(hp, base, rUpdSnap1, rdata, report, sess, trialSnapVa32);
    bool sn2Ok = FixSnapAbsX86(hp, base, rUpdSnap2, rdata, report, sess, trialSnapVa32);
    bool sn3Ok = FixSnapAbsX86(hp, base, rUpdSnap3, rdata, report, sess, trialSnapVa32);
    bool sn4Ok = FixSnapAbsX86(hp, base, rUpdRotSnap, rdata, report, sess, trialSnapVa32);
    if (rUpdRotSnap2) {
        sn4Ok = sn4Ok && FixSnapAbsX86(hp, base, rUpdRotSnap2, rdata, report, sess, trialSnapVa32);
    }
    report.aimOk = rbOk && raOk && rfOk && rfRotOk && sn1Ok && sn2Ok && sn3Ok && sn4Ok;

    // 5. Silhouette Spotting Hitch & Precache Camouflage Fixes
    bool svOk = false, saOk = false, stOk = false, c1Ok = false, c2Ok = false;
    if (rSilVisDup) {
        uint8_t curJmp = 0;
        if (ReadMem(hp, base + rSilVisDup, &curJmp, 1) && (curJmp == 0x17 || curJmp == 0x2D)) {
            const uint8_t jmpSkip = 0x2D;
            svOk = ApplyPatchLogged(hp, base, rSilVisDup, &jmpSkip, 1, report, sess);
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    if (rSilAddDedup) {
        uint32_t epilogueRva = ResolveX86SilAddEpilogue(txt.data(), txt.size(), txtRva, rSilAddDedup);
        uint8_t hdr[4]{};
        if (epilogueRva > rSilAddDedup + 10u && ReadMem(hp, base + rSilAddDedup, hdr, 4) &&
            hdr[0] == 0x80 && hdr[1] == 0x7D && hdr[3] == 0x00) {
            uint32_t jeRel = epilogueRva - (rSilAddDedup + 10u);
            uint8_t dedup[17] = {
                0x80, 0x7D, hdr[2], 0x00,                 // cmp byte ptr [ebp+disp8], 0
                0x0F, 0x84, 0x00, 0x00, 0x00, 0x00,       // je epilogueRva
                0xBB, 0xE0, 0x00, 0x00, 0x00,             // mov ebx, 224 (0xE0)
                0x66, 0x90                                // nop
            };
            memcpy(dedup + 6, &jeRel, 4);
            saOk = ApplyPatchLogged(hp, base, rSilAddDedup, dedup, sizeof(dedup), report, sess);
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    if (rSilAddTail) {
        uint8_t curTail = 0;
        if (ReadMem(hp, base + rSilAddTail, &curTail, 1) && (curTail == 0x75 || curTail == 0xEB)) {
            const uint8_t jmpTail = 0xEB;
            stOk = ApplyPatchLogged(hp, base, rSilAddTail, &jmpTail, 1, report, sess);
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    if (rSilKeepCacheHeal) {
        uint8_t curByte = 0;
        if (ReadMem(hp, base + rSilKeepCacheHeal, &curByte, 1) && curByte == 0xEB) {
            const uint8_t origJne = 0x75;
            PatchVerified(hp, base, rSilKeepCacheHeal, &origJne, 1, nullptr);
        }
    }

    if (rPrecacheCamo1 && rPrecacheCamo2) {
        static constexpr uint8_t nops5[5] = { 0x90, 0x90, 0x90, 0x90, 0x90 };
        c1Ok = ApplyPatchLogged(hp, base, rPrecacheCamo1, nops5, sizeof(nops5), report, sess);
        c2Ok = ApplyPatchLogged(hp, base, rPrecacheCamo2, nops5, sizeof(nops5), report, sess);
    } else {
        report.failCount += 2;
    }
    report.spottingOk = svOk && saOk && stOk && c1Ok && c2Ok;

    report.fpsCoreOk = swOk && gfOk && sfOk && w10Ok;
    return report.okCount > 0 && report.failCount == 0;
}

} // namespace cr1m
