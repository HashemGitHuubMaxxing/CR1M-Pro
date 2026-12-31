// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/pacer.hpp"
#include "cr1m/aob.hpp"
#include "cr1m/win_runtime.hpp"
#include <cstring>
#include <vector>

namespace cr1m {

namespace {

uintptr_t ResolveRemoteExport(HANDLE hp, DWORD pid, bool is64, const wchar_t* dllBaseName, const char* fnName) {
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (hSnap == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    uintptr_t modBase = 0;
    if (Module32FirstW(hSnap, &me)) {
        do {
            if (_wcsicmp(me.szModule, dllBaseName) == 0) {
                uintptr_t cand = reinterpret_cast<uintptr_t>(me.modBaseAddr);
                IMAGE_DOS_HEADER dos{};
                if (ReadMem(hp, cand, &dos, sizeof(dos)) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                    uint32_t sig = 0;
                    IMAGE_FILE_HEADER fh{};
                    if (ReadMem(hp, cand + dos.e_lfanew, &sig, 4) && sig == IMAGE_NT_SIGNATURE &&
                        ReadMem(hp, cand + dos.e_lfanew + 4, &fh, sizeof(fh))) {
                        WORD expectMachine = is64 ? 0x8664 : 0x014C;
                        if (fh.Machine == expectMachine) {
                            modBase = cand;
                            break;
                        }
                    }
                }
            }
        } while (Module32NextW(hSnap, &me));
    }
    CloseHandle(hSnap);
    if (!modBase) return 0;

    IMAGE_DOS_HEADER dos{};
    if (!ReadMem(hp, modBase, &dos, sizeof(dos))) return 0;
    uint32_t expRva = 0, expSz = 0;
    uint32_t optOff = static_cast<uint32_t>(dos.e_lfanew) + 4u + static_cast<uint32_t>(sizeof(IMAGE_FILE_HEADER));
    if (is64) {
        IMAGE_OPTIONAL_HEADER64 opt{};
        if (!ReadMem(hp, modBase + optOff, &opt, sizeof(opt))) return 0;
        expRva = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
        expSz  = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
    } else {
        IMAGE_OPTIONAL_HEADER32 opt{};
        if (!ReadMem(hp, modBase + optOff, &opt, sizeof(opt))) return 0;
        expRva = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
        expSz  = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
    }
    if (!expRva || !expSz) return 0;

    IMAGE_EXPORT_DIRECTORY exp{};
    if (!ReadMem(hp, modBase + expRva, &exp, sizeof(exp)) || exp.NumberOfNames == 0 || exp.NumberOfNames > 65536) return 0;

    std::vector<uint32_t> nameRvas(exp.NumberOfNames);
    if (!ReadMem(hp, modBase + exp.AddressOfNames, nameRvas.data(), nameRvas.size() * 4)) return 0;

    int lo = 0, hi = static_cast<int>(exp.NumberOfNames) - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        char buf[96]{};
        if (!ReadMem(hp, modBase + nameRvas[static_cast<size_t>(mid)], buf, sizeof(buf) - 1)) return 0;
        int cmp = std::strcmp(buf, fnName);
        if (cmp == 0) {
            uint16_t ord = 0;
            uint32_t fnRva = 0;
            if (!ReadMem(hp, modBase + exp.AddressOfNameOrdinals + static_cast<uint32_t>(mid) * 2u, &ord, 2)) return 0;
            if (!ReadMem(hp, modBase + exp.AddressOfFunctions + static_cast<uint32_t>(ord) * 4u, &fnRva, 4)) return 0;
            if (fnRva == 0 || (fnRva >= expRva && fnRva < expRva + expSz)) return 0;
            return modBase + fnRva;
        }
        if (cmp < 0) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

} // namespace

uint64_t ComputePacerTicksPerFrame(uint64_t qpcFreq, uint32_t targetFps) {
    if (qpcFreq == 0) qpcFreq = 10000000ULL;
    if (targetFps == 0) return 0ULL;
    // Ceiling division prevents fractional-tick overshoot above targetFps (e.g. 240 FPS -> 41,667 ticks = 239.998 FPS).
    return (qpcFreq + static_cast<uint64_t>(targetFps) - 1ULL) / static_cast<uint64_t>(targetFps);
}

uint64_t ComputeAdaptiveSpinMarginTicks(uint64_t qpcFreq, uint32_t targetFps) {
    if (qpcFreq == 0) qpcFreq = 10000000ULL;
    // Classic 1.40 ms spin margin up to 165 FPS; scales smoothly to 1.125-1.20 ms at 225-240 FPS
    // so SetWaitableTimerEx stays engaged while keeping >1.1 ms wake-jitter absorption on Windows 11.
    uint64_t marginUs = 1400ULL;
    if (targetFps > 165u) {
        uint64_t frameUs = 1000000ULL / static_cast<uint64_t>(targetFps);
        uint64_t scaledUs = (frameUs * 27ULL) / 100ULL;
        if (scaledUs < 1100ULL) scaledUs = 1100ULL;
        if (scaledUs > 1400ULL) scaledUs = 1400ULL;
        marginUs = scaledUs;
    }
    return (qpcFreq * marginUs) / 1000000ULL;
}

uint64_t CreateHighResRemoteTimer(HANDLE hp) {
    HANDLE hLocal = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!hLocal) return 0ULL;
    HANDLE hRemote = NULL;
    BOOL ok = DuplicateHandle(GetCurrentProcess(), hLocal, hp, &hRemote, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CloseHandle(hLocal);
    return ok ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hRemote)) : 0ULL;
}

Crm6TimerBindings PrepareCrm6Timers(HANDLE hp, DWORD pid, bool is64, uint64_t qpcFreq,
                                    bool forceSpin, uint32_t targetFps) {
    Crm6TimerBindings b{};
    if (qpcFreq == 0) qpcFreq = 10000000ULL;
    b.scaleQ20   = ((10000000ULL << 20) + (qpcFreq / 2ULL)) / qpcFreq;
    b.spinMargin = ComputeAdaptiveSpinMarginTicks(qpcFreq, targetFps);
    b.leadTicks  = 0;
    uint64_t mg = qpcFreq / 20ULL;
    if (mg < 50000ULL) mg = 50000ULL;
    if (mg > 0x7FFFFFFFULL) mg = 0x7FFFFFFFULL;
    b.maxGuardTicks = mg;
    b.pSetWTEx = static_cast<uint64_t>(ResolveRemoteExport(hp, pid, is64, L"kernelbase.dll", "SetWaitableTimerEx"));
    b.pWFSO    = static_cast<uint64_t>(ResolveRemoteExport(hp, pid, is64, L"kernelbase.dll", "WaitForSingleObject"));
    if (!forceSpin && b.pSetWTEx && b.pWFSO) {
        b.hTimerLoop = CreateHighResRemoteTimer(hp);
    }
    return b;
}

std::vector<uint8_t> BuildX64Cave(uint32_t targetFps, uint64_t ticksPerFrame,
                                  uint64_t pIatQpc, uint64_t pIatSleep,
                                  const Crm6TimerBindings& tb, uint32_t presSyncMode,
                                  const AuthProof& proof,
                                  uint32_t origFpsLimit, uint64_t fpsLimVa) {
    (void)presSyncMode;
    const uint32_t magic = proof.deriveCaveMagic();
    if (magic == 0) return {};
    // Fail-proof trial expiry cap: 30 FPS if user ran at 30, otherwise clean stock 60 FPS (never >60).
    uint32_t dropFps = (origFpsLimit >= 30 && origFpsLimit < 60) ? origFpsLimit : 60u;

    CaveBuilder c(0x1400);
    c.u32(magic); c.u32(targetFps);                                   // +0x00, +0x04
    c.u64(ticksPerFrame); c.u64(tb.spinMargin);                       // +0x08, +0x10
    c.u32(dropFps); c.u32(0);                                         // +0x18 (dropFps <= 60), +0x1C (leaseExpiredFlag)
    c.u64(pIatQpc); c.u64(pIatSleep);                                 // +0x20, +0x28
    c.u64(fpsLimVa); c.u64(tb.pSetWTEx);                              // +0x30 (fpsLimVa), +0x38
    c.u64(tb.pWFSO); c.u64(tb.scaleQ20);                              // +0x40, +0x48
    c.u64(0); c.u64(tb.hTimerLoop);                                   // +0x50 (leaseQpc), +0x58
    c.u32(0); c.u32(0);                                               // +0x60, +0x64 (wtCalls)
    c.u32(0); c.u32(0);                                               // +0x68 (spinCalls), +0x6C (loopCalls)
    c.u64(0); c.u64(tb.maxGuardTicks ? tb.maxGuardTicks : 500000ULL); // +0x70, +0x78
    c.u32(0); c.u32(0);                                               // +0x80 (trialSnapVal = 0.0f), +0x84
    c.padZeroTo(kCaveCodeOffset);

    c.bytes({0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x8B, 0xD9});
    c.bytes({0x48, 0x8B, 0x35}); c.rip32(0x08);
    c.bytes({0x48, 0x85, 0xF6});
    size_t lb_jz_fb = c.jcc32(0x84);
    c.bytes({0x83, 0xFB, 0x19});
    size_t lb_jae_fb = c.jcc32(0x83);

    c.bytes({0x48, 0x8D, 0x4C, 0x24, 0x38, 0x48, 0x8B, 0x05}); c.rip32(0x20);
    c.bytes({0xFF, 0x10, 0x48, 0x8B, 0x44, 0x24, 0x38});

    c.bytes({0x48, 0x8B, 0x0D}); c.rip32(0x50);
    c.bytes({0x48, 0x85, 0xC9});
    size_t lb_jz_lok = c.jcc32(0x84);
    c.bytes({0x48, 0x39, 0xC8});
    size_t lb_jae_lexp = c.jcc32(0x83);
    c.patch32(lb_jz_lok, c.pos());

    c.bytes({0x48, 0x8B, 0x3D}); c.rip32(0x70);
    c.bytes({0x48, 0x85, 0xFF});
    size_t lb_jz_st = c.jcc32(0x84);
    c.bytes({0x48, 0x01, 0xF7, 0x48, 0x39, 0xF8});
    size_t lb_jae_st = c.jcc32(0x83);

    c.bytes({0x48, 0x89, 0xF9, 0x48, 0x29, 0xC1});
    c.bytes({0x48, 0x3B, 0x0D}); c.rip32(0x78);
    size_t lb_ja_st = c.jcc32(0x87);

    c.bytes({0x48, 0x8B, 0x15}); c.rip32(0x58);
    c.bytes({0x48, 0x85, 0xD2});
    size_t lb_jz_spin = c.jcc32(0x84);
    c.bytes({0x48, 0x83, 0x3D}); c.rip32_imm1(0x38); c.u8(0x00);
    size_t lb_jz_spin2 = c.jcc32(0x84);
    c.bytes({0x48, 0x83, 0x3D}); c.rip32_imm1(0x40); c.u8(0x00);
    size_t lb_jz_spin3 = c.jcc32(0x84);
    c.bytes({0x48, 0x3B, 0x0D}); c.rip32(0x10);
    size_t lb_jbe_spin = c.jcc32(0x86);
    c.bytes({0x48, 0x2B, 0x0D}); c.rip32(0x10);
    c.bytes({0x48, 0x0F, 0xAF, 0x0D}); c.rip32(0x48);
    c.bytes({0x48, 0xC1, 0xE9, 0x14});
    c.bytes({0x48, 0x81, 0xF9, 0x88, 0x13, 0x00, 0x00});
    size_t lb_jb_spin = c.jcc32(0x82);
    c.bytes({0x48, 0xF7, 0xD9});
    c.bytes({0x48, 0x89, 0x4C, 0x24, 0x40});
    c.bytes({0x48, 0x89, 0xD1});
    c.bytes({0x48, 0x8D, 0x54, 0x24, 0x40});
    c.bytes({0x45, 0x31, 0xC0});
    c.bytes({0x45, 0x31, 0xC9});
    c.bytes({0x48, 0xC7, 0x44, 0x24, 0x20, 0x00, 0x00, 0x00, 0x00});
    c.bytes({0x48, 0xC7, 0x44, 0x24, 0x28, 0x00, 0x00, 0x00, 0x00});
    c.bytes({0xC7, 0x44, 0x24, 0x30, 0x00, 0x00, 0x00, 0x00});
    c.bytes({0xFF, 0x15}); c.rip32(0x38);
    c.bytes({0x85, 0xC0});
    size_t lb_jz_spin4 = c.jcc32(0x84);
    c.bytes({0x48, 0x8B, 0x0D}); c.rip32(0x58);
    c.bytes({0xBA, 0x32, 0x00, 0x00, 0x00});
    c.bytes({0xFF, 0x15}); c.rip32(0x40);
    c.bytes({0xFF, 0x05}); c.rip32(0x64);
    size_t lb_jmp_read = c.jmp32();

    size_t lb_spin_enter = c.pos();
    c.patch32(lb_jz_spin, lb_spin_enter);  c.patch32(lb_jz_spin2, lb_spin_enter);
    c.patch32(lb_jz_spin3, lb_spin_enter); c.patch32(lb_jbe_spin, lb_spin_enter);
    c.patch32(lb_jb_spin, lb_spin_enter);  c.patch32(lb_jz_spin4, lb_spin_enter);
    c.bytes({0xFF, 0x05}); c.rip32(0x68);

    size_t lb_spin = c.pos();
    c.bytes({0xF3, 0x90});
    size_t lb_read = c.pos();
    c.patch32(lb_jmp_read, lb_read);
    c.bytes({0x48, 0x8D, 0x4C, 0x24, 0x38, 0x48, 0x8B, 0x05}); c.rip32(0x20);
    c.bytes({0xFF, 0x10, 0x48, 0x8B, 0x44, 0x24, 0x38});
    c.bytes({0x48, 0x39, 0xF8});
    size_t lb_jb_sp = c.jcc32(0x82);
    c.patch32(lb_jb_sp, lb_spin);

    size_t lb_store = c.pos();
    c.patch32(lb_jz_st, lb_store); c.patch32(lb_jae_st, lb_store); c.patch32(lb_ja_st, lb_store);
    c.bytes({0x48, 0x89, 0x05}); c.rip32(0x70);
    c.bytes({0xFF, 0x05}); c.rip32(0x6C);

    size_t lb_done = c.pos();
    c.bytes({0x48, 0x83, 0xC4, 0x50, 0x5F, 0x5E, 0x5B, 0xC3});

    size_t lb_lexp = c.pos();
    c.patch32(lb_jae_lexp, lb_lexp);
    // CM70 W^X lease-expiry handler (RW Page 0 + RW .data only, zero VirtualProtect):
    // 1) Drop dynamic targetFps (+0x04) to safe 60 FPS (or 30) so rGetFps returns 60 FPS immediately
    // 2) Mark leaseExpiredFlag (+0x1C) = 1 and zero ticksPerFrame (+0x08) to bypass pacer -> stock Sleep
    // 3) Flip trialSnapVal (+0x80) from 0.0f to 0.1f (0x3DCCCCCD) so Trial Aim Snap reverts immediately
    // 4) Restore game .data global *fpsLimVa (+0x30) to 60 FPS if non-null
    c.bytes({0x8B, 0x05}); c.rip32(0x18);
    c.bytes({0x89, 0x05}); c.rip32(0x04);
    c.bytes({0xC7, 0x05}); c.rip32_imm4(0x1C); c.u32(1u);
    c.bytes({0x31, 0xD2});
    c.bytes({0x48, 0x89, 0x15}); c.rip32(0x08);
    c.bytes({0xC7, 0x05}); c.rip32_imm4(0x80); c.u32(0x3DCCCCCDu);
    c.bytes({0x48, 0x8B, 0x15}); c.rip32(0x30);
    c.bytes({0x48, 0x85, 0xD2});
    size_t lb_jz_nofpsva = c.jcc32(0x84);
    c.bytes({0x89, 0x02});

    size_t lb_fb = c.pos();
    c.patch32(lb_jz_fb, lb_fb); c.patch32(lb_jae_fb, lb_fb); c.patch32(lb_jz_nofpsva, lb_fb);
    c.bytes({0x89, 0xD9, 0x48, 0x8B, 0x05}); c.rip32(0x28);
    c.bytes({0xFF, 0x10});
    size_t lb_jmp_d = c.jmp32();
    c.patch32(lb_jmp_d, lb_done);

    if (c.pos() > kCaveCodeOffset + 0x400) return {};
    c.padTo(kCaveCodeOffset + 0x400);
    return c.buf;
}

std::vector<uint8_t> BuildX86Cave(uint32_t caveBase32, uint32_t targetFps, uint64_t ticksPerFrame,
                                  uint32_t pIatQpc, uint32_t pIatSleep,
                                  uint32_t switchJoinVa, const Crm6TimerBindings& tb,
                                  uint32_t presSyncMode, const AuthProof& proof,
                                  uint32_t origFpsLimit, uint32_t fpsLimVa) {
    (void)presSyncMode;
    const uint32_t magic = proof.deriveCaveMagic();
    if (magic == 0) return {};
    uint32_t dropFps = (origFpsLimit >= 30 && origFpsLimit < 60) ? origFpsLimit : 60u;

    CaveBuilder c(0x1820);
    uint32_t aTargetFps    = caveBase32 + 0x04;
    uint32_t aTicksLo      = caveBase32 + 0x08, aTicksHi      = caveBase32 + 0x0C;
    uint32_t aMarginLo     = caveBase32 + 0x10;
    uint32_t aOrigFps      = caveBase32 + 0x18;
    uint32_t aLeaseExpFlag = caveBase32 + 0x1C;
    uint32_t aQpcPtr       = caveBase32 + 0x20, aSlpPtr       = caveBase32 + 0x28;
    uint32_t aFpsLimVa     = caveBase32 + 0x30;
    uint32_t aSetWTEx      = caveBase32 + 0x38;
    uint32_t aWFSO         = caveBase32 + 0x40;
    uint32_t aScaleQ20     = caveBase32 + 0x48;
    uint32_t aLeaseLo      = caveBase32 + 0x50, aLeaseHi      = caveBase32 + 0x54;
    uint32_t aHTimerLoop   = caveBase32 + 0x58;
    uint32_t aWtCalls      = caveBase32 + 0x64;
    uint32_t aSpinCalls    = caveBase32 + 0x68;
    uint32_t aLoopCalls    = caveBase32 + 0x6C;
    uint32_t aLastLoopLo   = caveBase32 + 0x70, aLastLoopHi   = caveBase32 + 0x74;
    uint32_t aMaxGuardLo   = caveBase32 + 0x78;
    uint32_t aTrialSnap    = caveBase32 + 0x80;

    c.u32(magic); c.u32(targetFps);
    c.u64(ticksPerFrame); c.u64(tb.spinMargin);
    c.u32(dropFps); c.u32(0);
    c.u64(static_cast<uint64_t>(pIatQpc)); c.u64(static_cast<uint64_t>(pIatSleep));
    c.u64(static_cast<uint64_t>(fpsLimVa)); c.u64(tb.pSetWTEx);
    c.u64(tb.pWFSO); c.u64(tb.scaleQ20);
    c.u64(0); c.u64(tb.hTimerLoop);
    c.u32(0); c.u32(0);
    c.u32(0); c.u32(0);
    c.u64(0); c.u64(tb.maxGuardTicks ? tb.maxGuardTicks : 500000ULL);
    c.u32(0); c.u32(0);
    c.padZeroTo(kCaveCodeOffset);

    c.bytes({0x53, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x20});
    c.bytes({0x8B, 0x44, 0x24, 0x34, 0x89, 0x44, 0x24, 0x18});
    c.bytes({0x8B, 0x0D}); c.u32(aTicksLo);
    c.bytes({0x0B, 0x0D}); c.u32(aTicksHi);
    size_t lb_jz_fb = c.jcc32(0x84);
    c.bytes({0x83, 0x7C, 0x24, 0x18, 0x19});
    size_t lb_jae_fb = c.jcc32(0x83);

    c.bytes({0x8D, 0x04, 0x24, 0x50, 0xA1}); c.u32(aQpcPtr); c.bytes({0xFF, 0x10});
    c.bytes({0x8B, 0x44, 0x24, 0x00, 0x8B, 0x54, 0x24, 0x04});

    // Atomic 64-bit leaseQpc read on x86 (prevents torn read during 1s renewal or live license unlock)
    size_t lb_lrd = c.pos();
    c.bytes({0x8B, 0x1D}); c.u32(aLeaseHi); // mov ebx, [aLeaseHi]
    c.bytes({0x8B, 0x0D}); c.u32(aLeaseLo); // mov ecx, [aLeaseLo]
    c.bytes({0x3B, 0x1D}); c.u32(aLeaseHi); // cmp ebx, [aLeaseHi]
    size_t lb_jne_lrd = c.jcc32(0x85);      // jne lb_lrd
    c.patch32(lb_jne_lrd, lb_lrd);
    c.bytes({0x89, 0xCE, 0x09, 0xDE});
    size_t lb_jz_lok = c.jcc32(0x84);
    c.bytes({0x39, 0xDA});
    size_t lb_ja_lexp = c.jcc32(0x87);
    size_t lb_jb_lok  = c.jcc32(0x82);
    c.bytes({0x39, 0xC8});
    size_t lb_jae_lexp = c.jcc32(0x83);
    size_t lb_lok = c.pos();
    c.patch32(lb_jz_lok, lb_lok); c.patch32(lb_jb_lok, lb_lok);

    c.bytes({0x8B, 0x35}); c.u32(aLastLoopLo);
    c.bytes({0x8B, 0x3D}); c.u32(aLastLoopHi);
    c.bytes({0x89, 0xF1, 0x09, 0xF9});
    size_t lb_jz_st = c.jcc32(0x84);
    c.bytes({0x03, 0x35}); c.u32(aTicksLo);
    c.bytes({0x13, 0x3D}); c.u32(aTicksHi);
    c.bytes({0x89, 0x74, 0x24, 0x10, 0x89, 0x7C, 0x24, 0x14});
    c.bytes({0x39, 0xFA});
    size_t lb_ja_st = c.jcc32(0x87);
    size_t lb_jb_nw = c.jcc32(0x82);
    c.bytes({0x39, 0xF0});
    size_t lb_jae_st = c.jcc32(0x83);

    size_t lb_nw = c.pos();
    c.patch32(lb_jb_nw, lb_nw);
    c.bytes({0x89, 0xF3, 0x89, 0xF9, 0x29, 0xC3, 0x19, 0xD1});
    c.bytes({0x85, 0xC9});
    size_t lb_jnz_st = c.jcc32(0x85);
    c.bytes({0x3B, 0x1D}); c.u32(aMaxGuardLo);
    size_t lb_ja_st2 = c.jcc32(0x87);

    c.bytes({0x83, 0x3D}); c.u32(aHTimerLoop); c.u8(0x00);
    size_t lb_jz_sp1 = c.jcc32(0x84);
    c.bytes({0x83, 0x3D}); c.u32(aSetWTEx); c.u8(0x00);
    size_t lb_jz_sp2 = c.jcc32(0x84);
    c.bytes({0x83, 0x3D}); c.u32(aWFSO); c.u8(0x00);
    size_t lb_jz_sp3 = c.jcc32(0x84);
    c.bytes({0xA1}); c.u32(aMarginLo);
    c.bytes({0x39, 0xC3});
    size_t lb_jbe_sp = c.jcc32(0x86);
    c.bytes({0x29, 0xC3, 0x89, 0xD8});
    c.bytes({0xF7, 0x25}); c.u32(aScaleQ20);
    c.bytes({0x0F, 0xAC, 0xD0, 0x14});
    c.bytes({0x3D, 0x88, 0x13, 0x00, 0x00});
    size_t lb_jb_sp = c.jcc32(0x82);
    c.bytes({0xF7, 0xD8});
    c.bytes({0x89, 0x44, 0x24, 0x08});
    c.bytes({0xC7, 0x44, 0x24, 0x0C, 0xFF, 0xFF, 0xFF, 0xFF});
    c.bytes({0x8D, 0x6C, 0x24, 0x08});
    c.bytes({0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x55});
    c.bytes({0xFF, 0x35}); c.u32(aHTimerLoop);
    c.bytes({0xFF, 0x15}); c.u32(aSetWTEx);
    c.bytes({0x85, 0xC0});
    size_t lb_jz_sp4 = c.jcc32(0x84);
    c.bytes({0x6A, 0x32});
    c.bytes({0xFF, 0x35}); c.u32(aHTimerLoop);
    c.bytes({0xFF, 0x15}); c.u32(aWFSO);
    c.bytes({0xFF, 0x05}); c.u32(aWtCalls);
    size_t lb_jmp_rd = c.jmp32();

    size_t lb_spin_enter = c.pos();
    c.patch32(lb_jz_sp1, lb_spin_enter); c.patch32(lb_jz_sp2, lb_spin_enter);
    c.patch32(lb_jz_sp3, lb_spin_enter); c.patch32(lb_jbe_sp, lb_spin_enter);
    c.patch32(lb_jb_sp, lb_spin_enter);  c.patch32(lb_jz_sp4, lb_spin_enter);
    c.bytes({0xFF, 0x05}); c.u32(aSpinCalls);

    size_t lb_spin = c.pos();
    c.bytes({0xF3, 0x90});
    size_t lb_rd = c.pos();
    c.patch32(lb_jmp_rd, lb_rd);
    c.bytes({0x8D, 0x04, 0x24, 0x50, 0xA1}); c.u32(aQpcPtr); c.bytes({0xFF, 0x10});
    c.bytes({0x8B, 0x44, 0x24, 0x00, 0x8B, 0x54, 0x24, 0x04});
    c.bytes({0x8B, 0x74, 0x24, 0x10, 0x8B, 0x7C, 0x24, 0x14});
    c.bytes({0x39, 0xFA});
    size_t lb_jb_sp2 = c.jcc32(0x82);
    size_t lb_ja_st3 = c.jcc32(0x87);
    c.bytes({0x39, 0xF0});
    size_t lb_jb_sp3 = c.jcc32(0x82);
    c.patch32(lb_jb_sp2, lb_spin); c.patch32(lb_jb_sp3, lb_spin);

    size_t lb_st = c.pos();
    c.patch32(lb_jz_st, lb_st);  c.patch32(lb_ja_st, lb_st);
    c.patch32(lb_jae_st, lb_st); c.patch32(lb_jnz_st, lb_st);
    c.patch32(lb_ja_st2, lb_st); c.patch32(lb_ja_st3, lb_st);
    c.bytes({0xA3}); c.u32(aLastLoopLo);
    c.bytes({0x89, 0x15}); c.u32(aLastLoopHi);
    c.bytes({0xFF, 0x05}); c.u32(aLoopCalls);

    size_t lb_done = c.pos();
    c.bytes({0x83, 0xC4, 0x20, 0x5D, 0x5F, 0x5E, 0x5B, 0xC2, 0x04, 0x00});

    size_t lb_lexp = c.pos();
    c.patch32(lb_ja_lexp, lb_lexp); c.patch32(lb_jae_lexp, lb_lexp);
    // CM70 W^X lease-expiry handler (x86: RW Page 0 + RW .data only, zero VirtualProtect)
    c.bytes({0xA1}); c.u32(aOrigFps);
    c.bytes({0xA3}); c.u32(aTargetFps);
    c.bytes({0xC7, 0x05}); c.u32(aLeaseExpFlag); c.u32(1u);
    c.bytes({0x31, 0xD2});
    c.bytes({0x89, 0x15}); c.u32(aTicksLo);
    c.bytes({0x89, 0x15}); c.u32(aTicksHi);
    c.bytes({0xC7, 0x05}); c.u32(aTrialSnap); c.u32(0x3DCCCCCDu);
    c.bytes({0x8B, 0x15}); c.u32(aFpsLimVa);
    c.bytes({0x85, 0xD2});
    size_t lb_jz_nofpsva = c.jcc32(0x84);
    c.bytes({0x89, 0x02});

    size_t lb_fb = c.pos();
    c.patch32(lb_jz_fb, lb_fb); c.patch32(lb_jae_fb, lb_fb); c.patch32(lb_jz_nofpsva, lb_fb);
    c.bytes({0xFF, 0x74, 0x24, 0x18, 0xA1}); c.u32(aSlpPtr); c.bytes({0xFF, 0x10});
    size_t lb_jmp_d = c.jmp32();
    c.patch32(lb_jmp_d, lb_done);

    if (c.pos() > kCaveSwitchOffset) return {};
    c.padTo(kCaveSwitchOffset);
    // Load targetFps dynamically from Page 0 (RW) so Page 1 stays permanently RX on re-attach
    c.bytes({0x8B, 0x3D}); c.u32(aTargetFps);
    uint32_t jmpNext = caveBase32 + static_cast<uint32_t>(c.pos()) + 5;
    c.u8(0xE9); c.u32(switchJoinVa - jmpNext);
    return c.buf;
}

uintptr_t AllocNearModule(HANDLE hp, uintptr_t targetAddr, SIZE_T size) {
    uintptr_t minAddr = (targetAddr > 0x60000000ULL) ? (targetAddr - 0x60000000ULL) : 0x10000ULL;
    uintptr_t maxAddr = targetAddr + 0x60000000ULL;
    MEMORY_BASIC_INFORMATION mbi{};
    for (uintptr_t addr = minAddr; addr < maxAddr; ) {
        if (!VirtualQueryEx(hp, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi))) break;
        if (mbi.State == MEM_FREE && mbi.RegionSize >= 0x10000) {
            uintptr_t tryAddr = (reinterpret_cast<uintptr_t>(mbi.BaseAddress) + 0xFFFFULL) & ~0xFFFFULL;
            if (tryAddr + size <= reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize) {
                LPVOID p = VirtualAllocEx(hp, reinterpret_cast<LPVOID>(tryAddr), size,
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                if (p) return reinterpret_cast<uintptr_t>(p);
            }
        }
        addr = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (addr <= reinterpret_cast<uintptr_t>(mbi.BaseAddress)) break;
    }
    return 0;
}

} // namespace cr1m
