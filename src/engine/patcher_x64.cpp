// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/patcher.hpp"
#include "cr1m/pacer.hpp"
#include "cr1m/win_runtime.hpp"
#include <climits>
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

bool FixSnapDispX64(HANDLE hp, uintptr_t base, uint32_t dispRva, const RdataSlice* rdata,
                    PatchReport& rep, ModSessionState* sess, uintptr_t trialSnapVa = 0) {
    if (!dispRva) { ++rep.failCount; return false; }
    int32_t disp = 0;
    if (!ReadMem(hp, base + dispRva, &disp, 4)) { ++rep.failCount; return false; }
    uint32_t instrNextRva = dispRva + 4;
    uintptr_t target = base + instrNextRva + static_cast<int64_t>(disp);
    float cur = -1.0f, nxt = -1.0f;
    ReadMem(hp, target, &cur, 4);
    ReadMem(hp, target + 4, &nxt, 4);

    if (trialSnapVa != 0) {
        if (target == trialSnapVa) { ++rep.okCount; return true; }
        if (cur == 0.1f || cur == 0.0f) {
            int64_t newDisp64 = static_cast<int64_t>(trialSnapVa) - static_cast<int64_t>(base + instrNextRva);
            if (newDisp64 >= INT32_MIN && newDisp64 <= INT32_MAX) {
                int32_t newDisp = static_cast<int32_t>(newDisp64);
                return ApplyPatchLogged(hp, base, dispRva, &newDisp, 4, rep, sess);
            }
        }
    }

    if (cur == 0.0f) { ++rep.okCount; return true; }
    if (cur == 0.1f && nxt == 0.0f) {
        int32_t newDisp = disp + 4;
        return ApplyPatchLogged(hp, base, dispRva, &newDisp, 4, rep, sess);
    }
    if (cur == 0.1f && rdata != nullptr) {
        uint32_t curTargetRva = static_cast<uint32_t>(static_cast<int64_t>(instrNextRva) + static_cast<int64_t>(disp));
        uint32_t zeroRva = FindRdataZeroFloatRva(*rdata, curTargetRva, true, instrNextRva);
        if (zeroRva != 0) {
            int64_t newDisp64 = static_cast<int64_t>(zeroRva) - static_cast<int64_t>(instrNextRva);
            if (newDisp64 >= INT32_MIN && newDisp64 <= INT32_MAX) {
                int32_t newDisp = static_cast<int32_t>(newDisp64);
                return ApplyPatchLogged(hp, base, dispRva, &newDisp, 4, rep, sess);
            }
        }
    }
    ++rep.failCount;
    return false;
}

uint32_t FollowE8Call(const std::vector<uint8_t>& txt, uint32_t txtRva, uint32_t callSite) {
    if (!callSite || callSite < txtRva) return 0;
    size_t off = static_cast<size_t>(callSite - txtRva);
    if (off + 5 > txt.size() || txt[off] != 0xE8) return 0;
    int32_t rel = 0;
    memcpy(&rel, &txt[off + 1], 4);
    int64_t target = static_cast<int64_t>(callSite) + 5 + static_cast<int64_t>(rel);
    if (target < static_cast<int64_t>(txtRva) ||
        target >= static_cast<int64_t>(txtRva) + static_cast<int64_t>(txt.size())) {
        return 0;
    }
    return static_cast<uint32_t>(target);
}

struct PatchSitesX64 {
    uint32_t rSwitchT = 0;
    uint32_t rLoopB = 0;
    uint32_t rPresentBuf = 0;
    uint32_t rGetFps = 0;
    uint32_t fpsLimRva = 0;
    uint32_t rSetFps = 0;
    uint32_t rWin10 = 0;
    uint32_t rUpdSnap = 0;
    uint32_t rUpdRotSnap = 0;
    uint32_t rUpdRoundf = 0;
    uint32_t rUpdRotRoundf = 0;
    uint32_t rRotBr = 0;
    uint32_t rRotAcc = 0;
    uint32_t rSilVisDup = 0;
    uint32_t rSilAddDedup = 0;
    uint32_t rSilKeepCacheHeal = 0;
    uint32_t rPrecacheCamo1 = 0;
    uint32_t rPrecacheCamo2 = 0;
};

PatchSitesX64 ResolvePatchSitesX64(HANDLE hp, uintptr_t base, const std::vector<uint8_t>& txt, uint32_t txtRva,
                                   const Kernel32Iat& iat, uint32_t caveMagic, bool skipWin10,
                                   PatchReport& report, SigManifestProvider manifestProvider) {
    PatchSitesX64 s{};

    // 1. Tier 1 hardened primary AOBs + Tier 2 local structural fallbacks (strictly read only)
    s.rSwitchT = ScanAob(txt.data(), txt.size(), txtRva,
        "8B 7C 24 ?? 83 F8 01 75 ?? BF 3C 00 00 00 E9 ?? ?? 00 00 83 F8 02 75 ?? BF|E9 ?? ?? ?? ?? E9 ?? ?? 00 00 E8", 24);
    if (!s.rSwitchT) {
        s.rSwitchT = ScanAob(txt.data(), txt.size(), txtRva,
            "83 F8 01 75 ?? BF 3C 00 00 00 E9 ?? ?? 00 00 83 F8 02 75 ?? BF|E9 ?? ?? ?? ?? E9 ?? ?? 00 00", 20);
    }

    s.rLoopB = ScanAob(txt.data(), txt.size(), txtRva,
        "B8 E8 03 00 00 99 F7 ?? 8B D8 2B D9 83 FB 01 41 0F 4C ?? E8 ?? ?? ?? ?? 84 C0 74 ?? 8B CB FF|E8", 30);
    if (!s.rLoopB) {
        s.rLoopB = ScanAob(txt.data(), txt.size(), txtRva,
            "B8 E8 03 00 00 99 41 F7 ?? 8B D8 2B D9 83 FB 01 41 0F 4C ?? E8 ?? ?? ?? ?? 84 C0 74 ?? 8B CB FF|E8", 31);
    }
    if (!s.rLoopB) {
        s.rLoopB = ResolveLoopBByIat(txt.data(), txt.size(), txtRva, base, true, iat.pSleepRva, hp, caveMagic);
    }
    s.rPresentBuf = ScanAob(txt.data(), txt.size(), txtRva,
        "8B 15 ?? ?? ?? ?? D1 EA 83 E2 01 ?? ?? ?? ?? ?? ?? 45|E8 33|?? C0|?? FF|?? 50|?? 40|??", 17);

    s.rGetFps = ScanAob(txt.data(), txt.size(), txtRva,
        "24 50 48 83 C4 20 41 5F 41 5E 5F C3 8B C6 EB E3 8B 05 ?? ?? ?? ?? C3 CC CC CC CC CC CC CC CC CC 8B|B8 ?? ?? ?? ?? ?? C3|90 CC CC CC CC CC CC CC CC CC 40 53 48 83 EC 20 8B 0D", 32);
    if (!s.rGetFps) {
        uint32_t callSite = ScanAob(txt.data(), txt.size(), txtRva,
            "FF 83 48 01 00 00 E8 ?? ?? ?? ?? 8B F0 48 8D 4D E0", 6);
        s.rGetFps = FollowE8Call(txt, txtRva, callSite);
    }
    if (!s.rGetFps && s.rLoopB) {
        s.rGetFps = ResolveGetFpsNearLoopB(txt.data(), txt.size(), txtRva, base, true, s.rLoopB);
    }

    auto isLikelyModuleDataRva = [&](int64_t candRva) -> bool {
        if (candRva <= static_cast<int64_t>(txtRva + txt.size()) || candRva >= 0x10000000LL) return false;
        uint32_t maybeMag = 0;
        if (candRva >= 4 && ReadMem(hp, base + static_cast<uintptr_t>(candRva) - 4, &maybeMag, 4) &&
            (maybeMag == caveMagic || maybeMag == kCaveMagicCrm69 || maybeMag == kCaveMagicCrm68 || maybeMag == kCaveMagicCrm67 || maybeMag == kCaveMagicCrm66)) {
            return false;
        }
        return true;
    };
    auto extractLimitFromGetSet = [&](uint32_t gRva, uint32_t sRva) {
        if (!s.fpsLimRva && sRva) {
            uint8_t b[7]{};
            if (ReadMem(hp, base + sRva, b, 7) && b[0] == 0x89 && b[1] == 0x0D) {
                int32_t disp = *reinterpret_cast<int32_t*>(b + 2);
                int64_t cand = static_cast<int64_t>(sRva) + 6 + static_cast<int64_t>(disp);
                if (isLikelyModuleDataRva(cand)) s.fpsLimRva = static_cast<uint32_t>(cand);
            }
        }
        if (!s.fpsLimRva && gRva) {
            uint8_t b[7]{};
            if (ReadMem(hp, base + gRva, b, 7) && b[0] == 0x8B && b[1] == 0x05) {
                int32_t disp = *reinterpret_cast<int32_t*>(b + 2);
                int64_t cand = static_cast<int64_t>(gRva) + 6 + static_cast<int64_t>(disp);
                if (isLikelyModuleDataRva(cand)) s.fpsLimRva = static_cast<uint32_t>(cand);
            }
        }
    };
    extractLimitFromGetSet(s.rGetFps, 0);

    s.rSetFps = ScanAob(txt.data(), txt.size(), txtRva,
        "49 8B 73 28 49 8B E3 41 5E 5F 5D C3 CC CC CC ?? ?? ?? ?? ?? ?? C3|90 CC CC CC CC CC CC CC CC CC 48 89 5C 24 18 48 89 74 24 20 88 54 24 10 57 48", 15);
    if (!s.rSetFps) {
        s.rSetFps = ScanAob(txt.data(), txt.size(), txtRva,
            "?? ?? ?? ?? ?? ?? C3|90 CC CC CC CC CC CC CC CC CC 48 89 5C 24 18 88 54 24 10 56 57 41 56 48 81 EC ?? ?? 00 00 48 8B 05", 0);
    }
    auto resolveSetFpsFromGetPair = [&](uint32_t gRva) -> uint32_t {
        if (!gRva) return 0;
        uint32_t found = 0;
        for (size_t i = 0; i + 24 < txt.size(); ++i) {
            if (txt[i] != 0xE8) continue;
            int32_t rel = *reinterpret_cast<const int32_t*>(&txt[i + 1]);
            if (txtRva + static_cast<uint32_t>(i) + 5u + static_cast<uint32_t>(rel) != gRva) continue;
            for (size_t k = 5; k <= 16 && i + k + 5 <= txt.size(); ++k) {
                if (txt[i + k] != 0xE8) continue;
                int32_t rel2 = *reinterpret_cast<const int32_t*>(&txt[i + k + 1]);
                uint32_t cand = txtRva + static_cast<uint32_t>(i + k) + 5u + static_cast<uint32_t>(rel2);
                if (cand < txtRva || static_cast<size_t>(cand - txtRva) + 7u > txt.size()) continue;
                const uint8_t* p = &txt[cand - txtRva];
                bool unpatched = (p[0] == 0x89 && p[1] == 0x0D && p[6] == 0xC3);
                bool patched   = (p[0] == 0xC3 && p[1] == 0x90 && p[2] == 0x90 && p[3] == 0x90 && p[4] == 0x90 && p[5] == 0x90 && p[6] == 0x90) ||
                                 (p[0] == 0xE9 && p[5] == 0x90 && p[6] == 0x90);
                if (unpatched || patched) {
                    if (found && found != cand) return 0;
                    found = cand;
                }
            }
        }
        return found;
    };
    extractLimitFromGetSet(s.rGetFps, s.rSetFps);
    if (!s.rSetFps && s.fpsLimRva) {
        s.rSetFps = ResolveSetFpsFromLimitRva(txt.data(), txt.size(), txtRva, base, true, s.fpsLimRva);
    }
    if (!s.rSetFps && s.rGetFps) {
        s.rSetFps = resolveSetFpsFromGetPair(s.rGetFps);
    }

    {
        uint32_t dxCall = ScanAob(txt.data(), txt.size(), txtRva,
            "48 8D 94 24 ?? ?? 00 00 FF 50 18 90 E8 ?? ?? ?? ?? 48 8D 94 24", 12);
        s.rWin10 = FollowE8Call(txt, txtRva, dxCall);
    }
    if (!s.rWin10) {
        s.rWin10 = ScanAob(txt.data(), txt.size(), txtRva,
            "83 3C 90 01 0F 94 C3 80 7C 24 38 00 74 0A 48 8B 4C 24 30 E8 ?? ?? ?? ?? 0F B6 C3 48 83 C4 40 5B C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC", 47);
    }

    s.rUpdSnap = ScanAob(txt.data(), txt.size(), txtRva,
        "0F 10 25 ?? ?? ?? ?? F3 0F 10 1D ?? ?? ?? ?? F3 0F 5F 05 ?? ?? ?? ?? F3 0F 5D D0 7A 02 74 ?? 83 BF", 11);
    s.rUpdRotSnap = ScanAob(txt.data(), txt.size(), txtRva,
        "8B BC 24 ?? 00 00 00 48 8B 9C 24 ?? 00 00 00 F3 0F 10 25 ?? ?? ?? ?? F3 0F 10 2D ?? ?? ?? ?? 7A 06 0F 84 ?? ?? 00 00 83 BE", 27);
    s.rUpdRoundf = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 44 0F 10 54 24 30 41 0F 28 C4 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 41 0F 2E FA ?? ?? ?? ?? ?? ?? ?? ?? F3 0F 10 15 ?? ?? ?? ?? F3 0F 59 87", 11);
    if (!s.rUpdRoundf) {
        s.rUpdRoundf = ScanAob(txt.data(), txt.size(), txtRva,
            "F3 44 0F 10 54 24 ?? 41 0F 28 C4 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 41 0F 2E FA ?? ?? ?? ?? ?? ?? ?? ?? F3 0F 10 15 ?? ?? ?? ?? F3 0F 59 87", 11);
    }
    s.rUpdRotRoundf = ScanAob(txt.data(), txt.size(), txtRva,
        "44 0F 28 C0 45 32 F6 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 8B 86 A0 02 00 00 48 8B 08 F3 44 0F 10 1D ?? ?? ?? ?? 0F 57 FF F3 0F 59 86 AC 03 00 00", 7);
    if (!s.rUpdRotRoundf) {
        s.rUpdRotRoundf = ScanAob(txt.data(), txt.size(), txtRva,
            "44 0F 28 C0 45 32 F6 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 8B 86 ?? ?? 00 00 48 8B 08 F3 44 0F 10 1D ?? ?? ?? ?? 0F 57 FF F3 0F 59 86 ?? ?? 00 00", 7);
    }
    s.rRotBr = ScanAob(txt.data(), txt.size(), txtRva,
        "48 89 84 24 A0 00 00 00 75|74 1D 80 BB ?? ?? 00 00 00 74 14 F3 0F 10 B4 24 A4 00 00 00", 8);
    if (!s.rRotBr) {
        s.rRotBr = ScanAob(txt.data(), txt.size(), txtRva,
            "48 89 84 24 ?? 00 00 00 75|74 ?? 80 BB ?? ?? 00 00 00 74 ?? F3 0F 10 B4 24 ?? 00 00 00", 8);
    }
    s.rRotAcc = ScanAob(txt.data(), txt.size(), txtRva,
        "F3 44 0F 5E 8B ?? ?? 00 00 F3 44 0F 58|10 05 ?? ?? ?? ?? 45 0F 28 D0", 9);

    s.rSilVisDup = ScanAob(txt.data(), txt.size(), txtRva,
        "48 8B 4B 20 48 83 79 58 00 74 48 80 3E 00 74 0B 40 0F B6 D5 E8 ?? ?? ?? ?? EB 1D|38 C6 44 24 44 00 C6 44 24 4C 00 48 8D 54 24 30 E8", 26);
    if (!s.rSilVisDup) {
        s.rSilVisDup = ScanAob(txt.data(), txt.size(), txtRva,
            "48 8B 4B 20 48 83 79 58 00 74 ?? 80 3E 00 74 ?? 40 0F B6 D5 E8 ?? ?? ?? ?? EB 1D|38 C6 44 24 ?? 00 C6 44 24 ?? 00 48 8D 54 24 ?? E8", 26);
    }
    s.rSilAddDedup = ScanAob(txt.data(), txt.size(), txtRva,
        "48 8B 30 48 83 C6 18 4C 8B C6 E8 ?? ?? ?? ?? 40 0F B6 D7 48 8B CE E8 ?? ?? ?? ?? 48|40 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 75|5E 6E|38 ?? ?? ?? ?? ?? ?? ?? 00|75 00|74 48 8B 4B 20 40 0F B6 D7 E8 ?? ?? ?? ?? 48 8B 4B 10 80 79 19 00", 27);
    s.rSilKeepCacheHeal = ScanAob(txt.data(), txt.size(), txtRva,
        "48 3B 5E 50 74 04 48 89 5E 50 80 7E 40 00 75|EB 11 48 8D 4E 60 48 8D 94 24 ?? ?? 00 00 E8 ?? ?? ?? ?? 48 8B 9C 24 ?? ?? 00 00", 14);
    s.rPrecacheCamo1 = ScanAob(txt.data(), txt.size(), txtRva,
        "B2 01 49 8B CD E8 ?? ?? ?? ?? 49 8B CD E8|90 ?? ?? ?? ?? 49 8B D7 49 8B CD E8 ?? ?? ?? ?? 49 8B CD E8|90", 13);
    s.rPrecacheCamo2 = s.rPrecacheCamo1 ? (s.rPrecacheCamo1 + 19u) : 0u;

    // 2. Tier 3 RSA 2048 signed remote hotfix manifest (ONLY invoked when 1+ required slot missed locally)
    auto hasAnyMissing = [&]() -> bool {
        return !s.rSwitchT || !s.rLoopB || !s.rGetFps || !s.rSetFps || (!s.rWin10 && !skipWin10) ||
               !s.rUpdSnap || !s.rUpdRotSnap || !s.rUpdRoundf || !s.rRotBr || !s.rRotAcc ||
               !s.rSilVisDup || !s.rSilAddDedup || !s.rPrecacheCamo1 || !s.rPrecacheCamo2;
    };

    if (manifestProvider && hasAnyMissing()) {
        for (int pass = 0; pass < 2 && hasAnyMissing(); ++pass) {
            SignedSigManifest mf{};
            if (!manifestProvider(true, pass == 1, mf)) continue;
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
            trySlot(s.rUpdSnap, "UpdSnap1");
            trySlot(s.rUpdRotSnap, "UpdRotSnap");
            trySlot(s.rUpdRoundf, "UpdRoundf");
            trySlot(s.rUpdRotRoundf, "UpdRotRoundf");
            trySlot(s.rRotBr, "RotBr");
            trySlot(s.rRotAcc, "RotAcc");
            trySlot(s.rSilVisDup, "SilVisDup");
            trySlot(s.rSilAddDedup, "SilAddDedup");
            trySlot(s.rPrecacheCamo1, "PrecacheCamo1");
            if (!s.rPrecacheCamo2 && s.rPrecacheCamo1) {
                uint8_t b2 = 0;
                if (ReadMem(hp, base + s.rPrecacheCamo1 + 19u, &b2, 1) && (b2 == 0xE8 || b2 == 0x90)) {
                    s.rPrecacheCamo2 = s.rPrecacheCamo1 + 19u;
                }
            }
            trySlot(s.rPrecacheCamo2, "PrecacheCamo2");

            // Re derive dependent FPS slots if remote manifest supplied LoopB or GetFps.
            if (!s.rGetFps && s.rLoopB) {
                s.rGetFps = ResolveGetFpsNearLoopB(txt.data(), txt.size(), txtRva, base, true, s.rLoopB);
            }
            extractLimitFromGetSet(s.rGetFps, s.rSetFps);
            if (!s.rSetFps && s.fpsLimRva) {
                s.rSetFps = ResolveSetFpsFromLimitRva(txt.data(), txt.size(), txtRva, base, true, s.fpsLimRva);
            }
            if (!s.rSetFps && s.rGetFps) {
                s.rSetFps = resolveSetFpsFromGetPair(s.rGetFps);
            }
        }
    }

    return s;
}

} // namespace

bool PreflightCheckCoreSignaturesX64(HANDLE hp, uintptr_t base, const std::vector<uint8_t>& txt, uint32_t txtRva,
                                     const Kernel32Iat& iat, bool skipWin10, PatchReport& report,
                                     const AuthProof& proof, SigManifestProvider manifestProvider) {
    report = PatchReport{};
    if (!proof.isValid()) return false;
    const uint32_t caveMagic = proof.deriveCaveMagic();
    if (caveMagic == 0) return false;

    PatchSitesX64 s = ResolvePatchSitesX64(hp, base, txt, txtRva, iat, caveMagic, skipWin10, report, manifestProvider);
    bool loopHookable = false;
    if (s.rLoopB && iat.pQpcRva && iat.pSleepRva) {
        uint8_t curCall[6]{};
        if (ReadMem(hp, base + s.rLoopB, curCall, 6)) {
            if ((curCall[0] == 0xFF && curCall[1] == 0x15) || curCall[0] == 0xE8) {
                loopHookable = true;
            }
        }
    }
    report.fpsCoreOk = (s.rSwitchT != 0) && (s.rGetFps != 0) && (s.rSetFps != 0) && (s.rWin10 != 0 || skipWin10);
    report.pacerOk = loopHookable;
    return report.fpsCoreOk && report.pacerOk;
}

bool ApplyPatchesX64(HANDLE hp, uintptr_t base, const std::vector<uint8_t>& txt, uint32_t txtRva,
                     const Kernel32Iat& iat, uint32_t targetFps, PatchReport& report,
                     const AuthProof& proof, ModSessionState* sess,
                     const RdataSlice* rdata, SigManifestProvider manifestProvider) {
    report = PatchReport{};
    if (!proof.isValid()) return false;
    const uint32_t caveMagic = proof.deriveCaveMagic();
    if (caveMagic == 0) return false;

    bool skipWin10 = (sess && sess->skipWin10Patch);
    PatchSitesX64 s = ResolvePatchSitesX64(hp, base, txt, txtRva, iat, caveMagic, skipWin10, report, manifestProvider);
    uint32_t rSwitchT = s.rSwitchT;
    uint32_t rLoopB = s.rLoopB;
    uint32_t rPresentBuf = s.rPresentBuf;
    uint32_t rGetFps = s.rGetFps;
    uint32_t fpsLimRva = s.fpsLimRva;
    uint32_t rSetFps = s.rSetFps;
    uint32_t rWin10 = s.rWin10;
    uint32_t rUpdSnap = s.rUpdSnap;
    uint32_t rUpdRotSnap = s.rUpdRotSnap;
    uint32_t rUpdRoundf = s.rUpdRoundf;
    uint32_t rUpdRotRoundf = s.rUpdRotRoundf;
    uint32_t rRotBr = s.rRotBr;
    uint32_t rRotAcc = s.rRotAcc;
    uint32_t rSilVisDup = s.rSilVisDup;
    uint32_t rSilAddDedup = s.rSilAddDedup;
    uint32_t rSilKeepCacheHeal = s.rSilKeepCacheHeal;
    uint32_t rPrecacheCamo1 = s.rPrecacheCamo1;
    uint32_t rPrecacheCamo2 = s.rPrecacheCamo2;

    // 3. Apply Core FPS Unlock & Win10 patches atomically (IP-safe freeze across ALL multi-byte sites)
    DWORD targetPid = sess ? sess->pid : GetProcessId(hp);
    std::vector<std::pair<uintptr_t, size_t>> guardRanges;
    if (rLoopB) guardRanges.push_back({ base + rLoopB, 6 });
    if (rPresentBuf) guardRanges.push_back({ base + rPresentBuf, 6 });
    if (rSwitchT) guardRanges.push_back({ base + rSwitchT, 5 });
    if (rGetFps) guardRanges.push_back({ base + rGetFps, 7 });
    if (rSetFps) guardRanges.push_back({ base + rSetFps, 7 });
    if (rWin10) guardRanges.push_back({ base + rWin10, 3 });
    if (rUpdRoundf) guardRanges.push_back({ base + rUpdRoundf, 25 });
    if (rUpdRotRoundf) guardRanges.push_back({ base + rUpdRotRoundf, 21 });
    if (rSilAddDedup) guardRanges.push_back({ base + rSilAddDedup, 22 });
    if (rPrecacheCamo1) guardRanges.push_back({ base + rPrecacheCamo1, 5 });
    if (rPrecacheCamo2) guardRanges.push_back({ base + rPrecacheCamo2, 5 });
    ScopedProcessFreeze freeze(hp, targetPid, true, guardRanges);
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

    // 3a. Capture stock FPS limit before patching and deploy/reuse CM67 W^X Cave FIRST
    //     so rGetFps and Trial Aim Snap can bind directly to Page 0 RW slots!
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
    if (rLoopB && iat.pQpcRva && iat.pSleepRva) {
        LARGE_INTEGER qf{}, qn{};
        QueryPerformanceFrequency(&qf);
        QueryPerformanceCounter(&qn);
        uint64_t qpcFreq = (qf.QuadPart > 0) ? static_cast<uint64_t>(qf.QuadPart) : 10000000ULL;
        uint64_t ticks = ComputePacerTicksPerFrame(qpcFreq, targetFps);
        uint64_t spinMargin = ComputeAdaptiveSpinMarginTicks(qpcFreq, targetFps);
        uint64_t initLeaseQpc = proof.computeInitialLeaseQpc(static_cast<uint64_t>(qn.QuadPart),
                                                             qpcFreq);

        if (rPresentBuf) {
            uint8_t pb[6]{};
            if (ReadMem(hp, base + rPresentBuf, pb, 6) && pb[0] == 0xE8 && pb[5] == 0x90) {
                static constexpr uint8_t origPres[6] = { 0x45, 0x33, 0xC0, 0xFF, 0x50, 0x40 };
                PatchVerified(hp, base, rPresentBuf, origPres, 6, nullptr);
            }
        }

        uint8_t curCall[6]{};
        ReadMem(hp, base + rLoopB, curCall, 6);
        uintptr_t existingCave = 0;
        uintptr_t legacyCave = 0;
        bool legacyIsCrm6 = false;
        if (curCall[0] == 0xE8) {
            int32_t rel = *reinterpret_cast<int32_t*>(curCall + 1);
            uintptr_t cand = base + rLoopB + 5 + static_cast<int64_t>(rel);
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

        bool forceSpin = (sess && sess->forceSpinPacer);
        if (existingCave) {
            uint32_t savedOrig = 60;
            if (ReadMem(hp, existingCave + 0x18, &savedOrig, 4) && savedOrig >= 30 && savedOrig <= 120) {
                origFpsLimit = savedOrig;
                if (sess) sess->origFpsLimit = savedOrig;
            }
            uint64_t savedLimVa = 0;
            if (!fpsLimRva && ReadMem(hp, existingCave + 0x30, &savedLimVa, 8) &&
                savedLimVa > base && (savedLimVa - base) < 0x10000000ULL) {
                fpsLimRva = static_cast<uint32_t>(savedLimVa - base);
                if (sess) sess->fpsLimRva = fpsLimRva;
            }

            uint32_t newFps = targetFps;
            uint32_t zeroExp = 0;
            uint32_t zeroSnap = 0;
            SIZE_T bw = 0;
            WriteProcessMemory(hp, reinterpret_cast<LPVOID>(existingCave + 0x04), &newFps, 4, &bw);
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
            activeCaveBase = existingCave;
            if (sess) sess->caveBase = existingCave;
            ++report.okCount;
            report.pacerOk = true;
        } else if (legacyCave || (curCall[0] == 0xFF && curCall[1] == 0x15)) {
            if (legacyCave && legacyIsCrm6) {
                uint32_t savedOrig = 60;
                if (ReadMem(hp, legacyCave + 0x18, &savedOrig, 4) && savedOrig >= 30 && savedOrig <= 120) {
                    origFpsLimit = savedOrig;
                    if (sess) sess->origFpsLimit = savedOrig;
                }
                uint64_t savedLimVa = 0;
                if (!fpsLimRva && ReadMem(hp, legacyCave + 0x30, &savedLimVa, 8) &&
                    savedLimVa > base && (savedLimVa - base) < 0x10000000ULL) {
                    fpsLimRva = static_cast<uint32_t>(savedLimVa - base);
                    if (sess) sess->fpsLimRva = fpsLimRva;
                }
            }
            uintptr_t caveBase = AllocNearModule(hp, base + rLoopB, kCaveTotalSize);
            if (!caveBase) {
                ++report.failCount;
            } else {
                Crm6TimerBindings tb = PrepareCrm6Timers(hp, targetPid, true, qpcFreq, forceSpin, targetFps);
                auto closeRemoteTimer = [&]() {
                    if (tb.hTimerLoop) {
                        DuplicateHandle(hp, reinterpret_cast<HANDLE>(tb.hTimerLoop), NULL, NULL, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
                        tb.hTimerLoop = 0;
                    }
                };
                uint64_t fpsLimVa = fpsLimRva ? (static_cast<uint64_t>(base) + fpsLimRva) : 0ULL;
                auto cave = BuildX64Cave(targetFps, ticks, base + iat.pQpcRva, base + iat.pSleepRva,
                                         tb, 0u, proof, origFpsLimit, fpsLimVa);
                if (cave.size() < kCaveCodeOffset + 0x400) {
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
                        int64_t rel64 = static_cast<int64_t>(caveBase + kCaveCodeOffset) - static_cast<int64_t>(base + rLoopB + 5);
                        if (rel64 < INT32_MIN || rel64 > INT32_MAX) {
                            closeRemoteTimer();
                            VirtualFreeEx(hp, reinterpret_cast<LPVOID>(caveBase), 0, MEM_RELEASE);
                            ++report.failCount;
                        } else {
                            int32_t rel32 = static_cast<int32_t>(rel64);
                            uint8_t hook[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
                            memcpy(hook + 1, &rel32, 4);
                            report.pacerOk = ApplyPatchLogged(hp, base, rLoopB, hook, 6, report, sess);
                            if (report.pacerOk) {
                                activeCaveBase = caveBase;
                                if (sess) sess->caveBase = caveBase;
                                if (legacyCave) {
                                    uint64_t zeroTicks = 0;
                                    WriteProcessMemory(hp, reinterpret_cast<LPVOID>(legacyCave + 0x08), &zeroTicks, 8, &bw);
                                    if (legacyIsCrm6) {
                                        uint32_t zeroPres = 0;
                                        WriteProcessMemory(hp, reinterpret_cast<LPVOID>(legacyCave + 0x60), &zeroPres, 4, &bw);
                                    }
                                }
                            } else {
                                closeRemoteTimer();
                                VirtualFreeEx(hp, reinterpret_cast<LPVOID>(caveBase), 0, MEM_RELEASE);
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
    }

    // 3b. Core FPS Unlock & Win10 patches (rGetFps dynamically reads caveBase + 0x04; rSetFps = ret!)
    bool swOk = false, gfOk = false, sfOk = false, w10Ok = false;
    if (rSwitchT) {
        uint8_t sw[5] = { 0xBF, fpsB[0], fpsB[1], fpsB[2], fpsB[3] };
        swOk = ApplyPatchLogged(hp, base, rSwitchT, sw, 5, report, sess);
    } else {
        ++report.failCount;
    }

    if (fpsLimRva) {
        ApplyPatchLogged(hp, base, fpsLimRva, fpsB, 4, report, sess);
    }

    if (rGetFps) {
        bool usedDynamic = false;
        if (activeCaveBase != 0) {
            int64_t disp64 = static_cast<int64_t>(activeCaveBase + 0x04) - static_cast<int64_t>(base + rGetFps + 6);
            if (disp64 >= INT32_MIN && disp64 <= INT32_MAX) {
                int32_t disp32 = static_cast<int32_t>(disp64);
                uint8_t gf[7] = { 0x8B, 0x05, 0, 0, 0, 0, 0xC3 };
                memcpy(gf + 2, &disp32, 4);
                gfOk = ApplyPatchLogged(hp, base, rGetFps, gf, 7, report, sess);
                usedDynamic = true;
            }
        }
        if (!usedDynamic) {
            uint8_t gf[7] = { 0xB8, fpsB[0], fpsB[1], fpsB[2], fpsB[3], 0xC3, 0x90 };
            gfOk = ApplyPatchLogged(hp, base, rGetFps, gf, 7, report, sess);
        }
    } else {
        ++report.failCount;
    }

    if (rSetFps) {
        static constexpr uint8_t sf[7] = { 0xC3, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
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
    report.fpsCoreOk = swOk && gfOk && sfOk && w10Ok;

    // 4. Apply Verified Precision 1:1 Aim Fixes (Trial Mode routes Aim Snap through CM67 Page 0 +0x80!)
    bool rbOk = false, raOk = false, rfOk = false, sn1Ok = false, sn2Ok = false;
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
        uint8_t insn[9]{};
        if (ReadMem(hp, base + rRotAcc, insn, 9) &&
            insn[0] == 0xF3 && insn[1] == 0x44 && insn[2] == 0x0F &&
            (insn[3] == 0x58 || insn[3] == 0x10) && insn[4] == 0x05) {
            int32_t disp = *reinterpret_cast<int32_t*>(insn + 5);
            float fval = 0.0f;
            ReadMem(hp, base + rRotAcc + 9 + disp, &fval, 4);
            if (fval == 1.0f) {
                const uint8_t op = 0x10;
                raOk = ApplyPatchLogged(hp, base, rRotAcc + 3, &op, 1, report, sess);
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
        uint8_t cmp[4]{};
        if (ReadMem(hp, base + rUpdRoundf + 13, cmp, 4) &&
            cmp[0] == 0x41 && cmp[1] == 0x0F && cmp[2] == 0x2E && cmp[3] == 0xFA) {
            static constexpr uint8_t n13[13] = { 0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90 };
            static constexpr uint8_t n8[8]   = { 0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90 };
            bool p1 = ApplyPatchLogged(hp, base, rUpdRoundf, n13, sizeof(n13), report, sess);
            bool p2 = ApplyPatchLogged(hp, base, rUpdRoundf + 17, n8, sizeof(n8), report, sess);
            rfOk = p1 && p2;
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    bool rfRotOk = true;
    if (rUpdRotRoundf) {
        rfRotOk = false;
        uint8_t cur[21]{};
        if (ReadMem(hp, base + rUpdRotRoundf, cur, sizeof(cur))) {
            bool allNop = true;
            for (uint8_t b : cur) {
                if (b != 0x90) { allNop = false; break; }
            }
            if (allNop) {
                ++report.okCount;
                rfRotOk = true;
            } else if (cur[0] == 0xF3 && cur[1] == 0x0F && cur[2] == 0x59 && cur[3] == 0x05 &&
                       cur[8] == 0xE8 &&
                       cur[13] == 0xF3 && cur[14] == 0x0F && cur[15] == 0x5E && cur[16] == 0x05) {
                uint8_t n21[21];
                memset(n21, 0x90, sizeof(n21));
                rfRotOk = ApplyPatchLogged(hp, base, rUpdRotRoundf, n21, sizeof(n21), report, sess);
            } else {
                ++report.failCount;
            }
        } else {
            ++report.failCount;
        }
    }

    uintptr_t trialSnapVa = (proof.hasActiveLease() && activeCaveBase != 0) ? (activeCaveBase + 0x80) : 0;
    sn1Ok = FixSnapDispX64(hp, base, rUpdSnap, rdata, report, sess, trialSnapVa);
    sn2Ok = FixSnapDispX64(hp, base, rUpdRotSnap, rdata, report, sess, trialSnapVa);
    report.aimOk = rbOk && raOk && rfOk && rfRotOk && sn1Ok && sn2Ok;

    // 5. Silhouette Spotting Hitch & Precache Camouflage Fixes
    bool svOk = false, saOk = false, c1Ok = false, c2Ok = false;
    if (rSilVisDup) {
        uint8_t curJmp = 0;
        if (ReadMem(hp, base + rSilVisDup, &curJmp, 1) && (curJmp == 0x1D || curJmp == 0x38)) {
            const uint8_t jmpSkip = 0x38;
            svOk = ApplyPatchLogged(hp, base, rSilVisDup, &jmpSkip, 1, report, sess);
        } else {
            ++report.failCount;
        }
    } else {
        ++report.failCount;
    }

    if (rSilAddDedup) {
        static constexpr uint8_t dedup[22] = {
            0x40, 0x84, 0xFF,                         // test dil, dil
            0x0F, 0x84, 0x81, 0x00, 0x00, 0x00,       // je +0x81 (epilogue)
            0x48, 0x8B, 0x5E, 0x38,                   // mov rbx, [rsi+56]
            0x48, 0x8B, 0x1B,                         // mov rbx, [rbx]
            0x80, 0x7B, 0x19, 0x00,                   // cmp byte ptr [rbx+25], 0
            0x75, 0x74                                // jne +0x74 (epilogue)
        };
        saOk = ApplyPatchLogged(hp, base, rSilAddDedup, dedup, sizeof(dedup), report, sess);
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
    report.spottingOk = svOk && saOk && c1Ok && c2Ok;

    return report.okCount > 0 && report.failCount == 0;
}

} // namespace cr1m
