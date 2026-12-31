// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/auth_proof.hpp"
#include "cr1m/build_config.hpp"
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace cr1m {

struct CaveBuilder {
    std::vector<uint8_t> buf;
    explicit CaveBuilder(size_t r = 512) { buf.reserve(r); }
    size_t pos() const { return buf.size(); }
    void u8(uint8_t v) { buf.push_back(v); }
    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) buf.push_back(static_cast<uint8_t>(v >> (i * 8))); }
    void u64(uint64_t v) { for (int i = 0; i < 8; ++i) buf.push_back(static_cast<uint8_t>(v >> (i * 8))); }
    void bytes(const std::initializer_list<uint8_t>& il) { buf.insert(buf.end(), il.begin(), il.end()); }
    void padTo(size_t n) { while (buf.size() < n) buf.push_back(0x90); }
    void padZeroTo(size_t n) { while (buf.size() < n) buf.push_back(0x00); }
    size_t jcc32(uint8_t cc) { u8(0x0F); u8(cc); size_t p = pos(); u32(0); return p; }
    size_t jmp32() { u8(0xE9); size_t p = pos(); u32(0); return p; }
    void patch32(size_t off, size_t target) {
        int32_t d = static_cast<int32_t>(target) - static_cast<int32_t>(off + 4);
        memcpy(&buf[off], &d, 4);
    }
    void rip32(uint32_t dataOff) {
        int32_t disp = static_cast<int32_t>(dataOff) - static_cast<int32_t>(buf.size() + 4);
        u32(static_cast<uint32_t>(disp));
    }
    void rip32_imm1(uint32_t dataOff) {
        int32_t disp = static_cast<int32_t>(dataOff) - static_cast<int32_t>(buf.size() + 5);
        u32(static_cast<uint32_t>(disp));
    }
    void rip32_imm4(uint32_t dataOff) {
        int32_t disp = static_cast<int32_t>(dataOff) - static_cast<int32_t>(buf.size() + 8);
        u32(static_cast<uint32_t>(disp));
    }
};

inline constexpr size_t   kCaveTotalSize    = 0x2000u; // Page 0 (RW data) + Page 1 (RX code)
inline constexpr size_t   kCaveCodeOffset   = 0x1000u;
inline constexpr size_t   kCaveSwitchOffset = 0x1800u;

inline constexpr uint32_t kCaveMagicCrm69 = 0x39364D43u; // Legacy 2-page "CM69"
inline constexpr uint32_t kCaveMagicCrm68 = 0x38364D43u; // Legacy 2-page "CM68"
inline constexpr uint32_t kCaveMagicCrm67 = 0x37364D43u; // Legacy 2-page "CM67"
inline constexpr uint32_t kCaveMagicCrm66 = 0x36364D43u; // Legacy 2-page "CM66"
inline constexpr uint32_t kCaveMagicCrm65 = 0x35364D43u; // Legacy single-page "CM65"
inline constexpr uint32_t kCaveMagicCrm64 = 0x34364D43u; // Legacy "CM64"
inline constexpr uint32_t kCaveMagicCrm63 = 0x33364D43u;
inline constexpr uint32_t kCaveMagicCrm62 = 0x32364D43u;
inline constexpr uint32_t kCaveMagicCrm61 = 0x31364D43u;
inline constexpr uint32_t kCaveMagicCrm6  = 0x364D5243u;
inline constexpr uint32_t kCaveMagicCrm5  = 0x354D5243u;
inline constexpr uint32_t kCaveMagicV24   = 0x9E37A4B1u;
inline constexpr uint32_t kCaveMagicCrm4  = 0x344D5243u;

struct Crm6TimerBindings {
    uint64_t hTimerPres    = 0;
    uint64_t hTimerLoop    = 0;
    uint64_t pSetWTEx      = 0;
    uint64_t pWFSO         = 0;
    uint64_t scaleQ20      = 0;
    uint64_t spinMargin    = 0;
    uint64_t leadTicks     = 0;
    uint64_t maxGuardTicks = 500000;
};

uint64_t          ComputePacerTicksPerFrame(uint64_t qpcFreq, uint32_t targetFps);
uint64_t          ComputeAdaptiveSpinMarginTicks(uint64_t qpcFreq, uint32_t targetFps);
uint64_t          CreateHighResRemoteTimer(HANDLE hp);
Crm6TimerBindings PrepareCrm6Timers(HANDLE hp, DWORD pid, bool is64, uint64_t qpcFreq,
                                    bool forceSpin = false, uint32_t targetFps = 154);

std::vector<uint8_t> BuildX64Cave(uint32_t targetFps, uint64_t ticksPerFrame,
                                  uint64_t pIatQpc, uint64_t pIatSleep,
                                  const Crm6TimerBindings& tb, uint32_t presSyncMode,
                                  const AuthProof& proof,
                                  uint32_t origFpsLimit = 60, uint64_t fpsLimVa = 0);

std::vector<uint8_t> BuildX86Cave(uint32_t caveBase32, uint32_t targetFps, uint64_t ticksPerFrame,
                                  uint32_t pIatQpc, uint32_t pIatSleep,
                                  uint32_t switchJoinVa, const Crm6TimerBindings& tb,
                                  uint32_t presSyncMode, const AuthProof& proof,
                                  uint32_t origFpsLimit = 60, uint32_t fpsLimVa = 0);

uintptr_t AllocNearModule(HANDLE hp, uintptr_t targetAddr, SIZE_T size);

} // namespace cr1m
