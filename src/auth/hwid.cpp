// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/hwid.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/util.hpp"
#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#include <dxgi1_6.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>

namespace cr1m {

namespace {

void QueryCpuid(unsigned int leaf, unsigned int subleaf,
                unsigned int& eax, unsigned int& ebx,
                unsigned int& ecx, unsigned int& edx) {
#if defined(_MSC_VER)
    int regs[4]{};
    __cpuidex(regs, static_cast<int>(leaf), static_cast<int>(subleaf));
    eax = static_cast<unsigned int>(regs[0]);
    ebx = static_cast<unsigned int>(regs[1]);
    ecx = static_cast<unsigned int>(regs[2]);
    edx = static_cast<unsigned int>(regs[3]);
#else
    eax = ebx = ecx = edx = 0;
    __cpuid_count(leaf, subleaf, eax, ebx, ecx, edx);
#endif
}

std::string FormatCr1mHwidFromHash(const BYTE hash[32]) {
    std::string h = BytesToUpperHex(hash, 6);
    return "CR1M-" + h.substr(0, 4) + "-" + h.substr(4, 4) + "-" + h.substr(8, 4);
}

std::string HashDomainLowerHex(const std::string& prefix, const std::string& payload) {
    if (payload.empty()) return "";
    std::string mat = prefix + payload;
    BYTE digest[32]{};
    bool ok = ComputeSha256Bytes(mat.data(), mat.size(), digest);
    WipeStr(mat);
    if (!ok) return "";
    std::string hex = BytesToLowerHex(digest, sizeof(digest));
    SecureZeroMemory(digest, sizeof(digest));
    return hex;
}

std::string ExtractSmbiosString(const std::vector<uint8_t>& buf, size_t strTableStart, uint8_t oneBasedIdx) {
    if (oneBasedIdx == 0) return "";
    size_t pos = strTableStart;
    uint8_t curIdx = 1;
    while (pos < buf.size() && buf[pos] != 0) {
        size_t end = pos;
        while (end < buf.size() && buf[end] != 0) ++end;
        if (curIdx == oneBasedIdx) {
            std::string raw(reinterpret_cast<const char*>(&buf[pos]), end - pos);
            return Trim(raw);
        }
        pos = end + 1;
        ++curIdx;
    }
    return "";
}

bool IsKnownIgpuVendorDesc(UINT vendorId, uint64_t vramMb, const std::string& upperName) {
    if (vendorId == 0x10DE) return false;
    if (vendorId == 0x8086) {
        if (upperName.find("130V") != std::string::npos || upperName.find("140V") != std::string::npos ||
            upperName.find("130T") != std::string::npos || upperName.find("140T") != std::string::npos) {
            return true;
        }
        return !(upperName.find("ARC") != std::string::npos && vramMb > 2048);
    }
    if (vendorId == 0x1002) {
        if (upperName.find("RX ") != std::string::npos || upperName.find("PRO ") != std::string::npos) return false;
        if (vramMb <= 2048) return true;
        if (upperName.find("840M") != std::string::npos || upperName.find("860M") != std::string::npos ||
            upperName.find("8040S") != std::string::npos || upperName.find("8050S") != std::string::npos ||
            upperName.find("8060S") != std::string::npos || upperName.find("RADEON(TM) 7") != std::string::npos ||
            upperName.find("RADEON(TM) 8") != std::string::npos || upperName.find("RADEON GRAPHICS") != std::string::npos) {
            return true;
        }
        if (upperName.find("610M") != std::string::npos || upperName.find("660M") != std::string::npos ||
            upperName.find("680M") != std::string::npos || upperName.find("740M") != std::string::npos ||
            upperName.find("760M") != std::string::npos || upperName.find("780M") != std::string::npos ||
            upperName.find("880M") != std::string::npos || upperName.find("890M") != std::string::npos ||
            upperName.find("GRAPHICS") != std::string::npos || upperName.find("VEGA") != std::string::npos) {
            return true;
        }
        return false;
    }
    return vramMb <= 1024;
}

void EnumerateGpuHardwareSigs(std::string& outPrimarySig, std::vector<std::string>& outAllSigs) {
    outPrimarySig.clear();
    outAllSigs.clear();

    std::string bestDiscreteSig;
    uint64_t bestDiscreteVram = 0;
    std::string bestFallbackSig;
    uint64_t bestFallbackVram = 0;
    std::vector<std::string> seen;

    auto pushUnique = [&](const std::string& sig) {
        if (sig.empty() || seen.size() >= 4) return;
        if (std::find(seen.begin(), seen.end(), sig) == seen.end()) {
            seen.push_back(sig);
        }
    };

    IDXGIFactory1* f1 = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&f1))) && f1) {
        for (UINT i = 0; ; ++i) {
            IDXGIAdapter1* ad = nullptr;
            if (f1->EnumAdapters1(i, &ad) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_ADAPTER_DESC1 d{};
            if (SUCCEEDED(ad->GetDesc1(&d)) && d.VendorId != 0x1414 && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                uint64_t vramMb = static_cast<uint64_t>(d.DedicatedVideoMemory / (1024ULL * 1024ULL));
                std::string up = ToUpperAscii(WideToUtf8(d.Description));
                bool isIgpu = IsKnownIgpuVendorDesc(d.VendorId, vramMb, up);
                std::ostringstream gs;
                gs << std::hex << std::uppercase << std::setfill('0')
                   << std::setw(4) << d.VendorId << ":"
                   << std::setw(4) << d.DeviceId << ":"
                   << std::setw(8) << d.SubSysId << ":"
                   << std::setw(2) << d.Revision;
                std::string s = gs.str();
                pushUnique(s);
                if (!isIgpu && (bestDiscreteSig.empty() || vramMb > bestDiscreteVram ||
                                (vramMb == bestDiscreteVram && s < bestDiscreteSig))) {
                    bestDiscreteVram = vramMb;
                    bestDiscreteSig = s;
                }
                uint64_t fbScore = ((d.VendorId == 0x10DE || d.VendorId == 0x1002 || d.VendorId == 0x8086)
                                        ? (1ULL << 40) : 0ULL) + vramMb;
                if (bestFallbackSig.empty() || fbScore > bestFallbackVram ||
                    (fbScore == bestFallbackVram && s < bestFallbackSig)) {
                    bestFallbackVram = fbScore;
                    bestFallbackSig = s;
                }
            }
            ad->Release();
        }
        f1->Release();
    }

    if (!bestDiscreteSig.empty()) outPrimarySig = bestDiscreteSig;
    else if (!bestFallbackSig.empty()) outPrimarySig = bestFallbackSig;
    else outPrimarySig = "NO_DXGI_GPU";

    // Order candidates: primary first, then other enumerated adapters, then NO_DXGI_GPU (capped at 4)
    outAllSigs.push_back(outPrimarySig);
    for (const auto& s : seen) {
        if (outAllSigs.size() >= 4) break;
        if (std::find(outAllSigs.begin(), outAllSigs.end(), s) == outAllSigs.end()) {
            outAllSigs.push_back(s);
        }
    }
    if (outAllSigs.size() < 4 &&
        std::find(outAllSigs.begin(), outAllSigs.end(), "NO_DXGI_GPU") == outAllSigs.end()) {
        outAllSigs.push_back("NO_DXGI_GPU");
    }
}

void ReadCpuHardware(std::string& outCpuSig) {
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    char vendor[13]{};
    QueryCpuid(0, 0, eax, ebx, ecx, edx);
    if (eax > 0) {
        memcpy(vendor + 0, &ebx, 4);
        memcpy(vendor + 4, &edx, 4);
        memcpy(vendor + 8, &ecx, 4);
    }

    unsigned int fms = 0;
    QueryCpuid(1, 0, eax, ebx, ecx, edx);
    fms = (eax & 0x0FFFFFFFu);

    char brand[49]{};
    unsigned int maxExt = 0;
    QueryCpuid(0x80000000u, 0, maxExt, ebx, ecx, edx);
    if (maxExt >= 0x80000004u) {
        for (unsigned int k = 0; k < 3; ++k) {
            unsigned int a2 = 0, b2 = 0, c2 = 0, d2 = 0;
            QueryCpuid(0x80000002u + k, 0, a2, b2, c2, d2);
            memcpy(brand + k * 16 + 0,  &a2, 4);
            memcpy(brand + k * 16 + 4,  &b2, 4);
            memcpy(brand + k * 16 + 8,  &c2, 4);
            memcpy(brand + k * 16 + 12, &d2, 4);
        }
    }

    std::ostringstream cs;
    cs << Trim(vendor) << "|" << std::hex << std::uppercase << fms << "|" << ToUpperAscii(Trim(brand));
    outCpuSig = cs.str();
}

std::string ReadRegBiosValue(const std::wstring& valName) {
    HKEY hKey = NULL;
    std::string res;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS",
                      0, KEY_READ | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
        WCHAR buf[256]{};
        DWORD cb = sizeof(buf) - sizeof(WCHAR);
        if (RegQueryValueExW(hKey, valName.c_str(), NULL, NULL, reinterpret_cast<LPBYTE>(buf), &cb) == ERROR_SUCCESS) {
            res = Trim(WideToUtf8(buf));
        }
        RegCloseKey(hKey);
    }
    return res;
}

} // namespace

bool IsGenericSmbiosToken(const std::string& raw) {
    std::string s = ToUpperAscii(Trim(raw));
    if (s.empty()) return true;
    static const char* kPlaceholders[] = {
        "TO BE FILLED BY O.E.M.",
        "TO BE FILLED BY OEM",
        "DEFAULT STRING",
        "SYSTEM SERIAL NUMBER",
        "SYSTEM PRODUCT NAME",
        "SYSTEM MANUFACTURER",
        "BASE BOARD SERIAL NUMBER",
        "BASEBOARD SERIAL NUMBER",
        "CHASSIS SERIAL NUMBER",
        "NONE",
        "N/A",
        "NA",
        "NULL",
        "UNKNOWN",
        "NOT SPECIFIED",
        "NOT APPLICABLE",
        "INVALID",
        "OEM",
        "123456789",
        "1234567890",
        "0123456789",
        "MB-1234567890"
    };
    for (const char* p : kPlaceholders) {
        if (s == p) return true;
    }
    bool allSame = true;
    char first = s[0];
    for (char c : s) {
        if (c != first && c != '-' && c != ' ') {
            allSame = false;
            break;
        }
    }
    if (allSame && (first == '0' || first == 'F' || first == 'X' || first == '?' || first == '*')) {
        return true;
    }
    return false;
}

bool SpoofReport::hasTrialBlockFlag() const {
    return regVsSmbiosMismatch || smbiosReadFailed;
}

bool SpoofReport::hasPurchaseWarning() const {
    return regVsSmbiosMismatch || badSmbiosUuid || smbiosReadFailed;
}

std::string SpoofReport::summaryEn() const {
    std::vector<std::string> r;
    if (regVsSmbiosMismatch) r.push_back("Registry BIOS vs Raw SMBIOS mismatch");
    if (badSmbiosUuid)       r.push_back("Invalid/Zeroed/Synthetic SMBIOS System UUID");
    if (smbiosReadFailed)    r.push_back("Could not read firmware SMBIOS table");
    std::string out;
    for (size_t i = 0; i < r.size(); ++i) {
        if (i) out += "; ";
        out += r[i];
    }
    return out;
}

std::string SpoofReport::summaryRu() const {
    std::vector<std::string> r;
    if (regVsSmbiosMismatch) r.push_back("\xD0\xA0\xD0\xB0\xD1\x81\xD1\x85\xD0\xBE\xD0\xB6\xD0\xB4\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD1\x80\xD0\xB5\xD0\xB5\xD1\x81\xD1\x82\xD1\x80\xD0\xB0 BIOS \xD0\xB8 SMBIOS");
    if (badSmbiosUuid)       r.push_back("\xD0\x9D\xD0\xB5\xD0\xBA\xD0\xBE\xD1\x80\xD1\x80\xD0\xB5\xD0\xBA\xD1\x82\xD0\xBD\xD1\x8B\xD0\xB9/\xD1\x84\xD0\xB8\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xBD\xD1\x8B\xD0\xB9 SMBIOS UUID");
    if (smbiosReadFailed)    r.push_back("\xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD0\xBF\xD1\x80\xD0\xBE\xD1\x87\xD0\xB8\xD1\x82\xD0\xB0\xD1\x82\xD1\x8C \xD1\x82\xD0\xB0\xD0\xB1\xD0\xBB\xD0\xB8\xD1\x86\xD1\x83 SMBIOS");
    std::string out;
    for (size_t i = 0; i < r.size(); ++i) {
        if (i) out += "; ";
        out += r[i];
    }
    return out;
}

SmbiosSnapshot ReadSmbiosSnapshot() {
    SmbiosSnapshot snap;
    std::vector<uint8_t> buf;
    for (int attempt = 0; attempt < 3; ++attempt) {
        DWORD sz = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
        if (sz >= 16 && sz <= 1024 * 1024) {
            buf.assign(sz, 0);
            if (GetSystemFirmwareTable('RSMB', 0, buf.data(), sz) == sz) {
                snap.readOk = true;
                break;
            }
            buf.clear();
        }
        if (attempt < 2) Sleep(50);
    }
    if (!snap.readOk || buf.size() < 16) {
        snap.readOk = false;
        return snap;
    }

    size_t i = 8;
    while (i + 4 <= buf.size()) {
        uint8_t type = buf[i];
        uint8_t len = buf[i + 1];
        if (len < 4 || i + len > buf.size()) break;
        size_t strStart = i + len;

        if (type == 1 && len >= 8) {
            snap.hasType1  = true;
            snap.sysMfr    = ExtractSmbiosString(buf, strStart, buf[i + 4]);
            snap.sysProd   = ExtractSmbiosString(buf, strStart, buf[i + 5]);
            snap.sysSerial = ExtractSmbiosString(buf, strStart, buf[i + 7]);
            if (len >= 24 && i + 24 <= buf.size()) {
                bool z = true, ff = true;
                int sameCount = 0;
                uint8_t firstB = buf[i + 8];
                for (int k = 0; k < 16; ++k) {
                    uint8_t b = buf[i + 8 + k];
                    if (b != 0x00) z = false;
                    if (b != 0xFF) ff = false;
                    if (b == firstB) ++sameCount;
                }
                snap.uuidAllZero   = z;
                snap.uuidAllFF     = ff;
                snap.uuidMalformed = (!z && !ff && sameCount >= 14);
                snap.uuidHex       = BytesToUpperHex(&buf[i + 8], 16);
            }
        } else if (type == 2 && len >= 8) {
            snap.hasType2    = true;
            snap.boardMfr    = ExtractSmbiosString(buf, strStart, buf[i + 4]);
            snap.boardProd   = ExtractSmbiosString(buf, strStart, buf[i + 5]);
            snap.boardSerial = ExtractSmbiosString(buf, strStart, buf[i + 7]);
        } else if (type == 3 && len >= 6 && snap.chassisType < 0) {
            snap.chassisType = static_cast<int>(buf[i + 5] & 0x7F);
        }

        size_t j = strStart;
        while (j + 1 < buf.size() && !(buf[j] == 0 && buf[j + 1] == 0)) ++j;
        i = j + 2;
        if (type == 127) break;
    }

    if (!snap.hasType1 && !snap.hasType2) {
        snap.readOk = false;
    }
    return snap;
}

HwidBundle ComputeHwidBundle() {
    HwidBundle hb;

    // 1. Legacy V1 HWID + Windows MachineGuid (used only for V1 compat, generic-SMBIOS fallback, and non-PII OS anchor)
    std::string guid;
    {
        HKEY hKey = NULL;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography",
                          0, KEY_READ | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
            WCHAR buf[256]{};
            DWORD cb = sizeof(buf) - sizeof(WCHAR);
            if (RegQueryValueExW(hKey, L"MachineGuid", NULL, NULL, reinterpret_cast<LPBYTE>(buf), &cb) == ERROR_SUCCESS) {
                guid = Trim(WideToUtf8(buf));
            }
            RegCloseKey(hKey);
        }
    }
    DWORD serial = 0;
    GetVolumeInformationW(L"C:\\", NULL, 0, &serial, NULL, NULL, NULL, 0);
    SYSTEM_INFO si{};
    GetSystemInfo(&si);

    {
        std::stringstream ss;
        ss << "CR1M_SALT_v1|" << guid << "|" << std::hex << std::uppercase << serial
           << "|" << std::dec << si.dwNumberOfProcessors;
        std::string raw = ss.str();
        BYTE h1[32]{};
        ComputeSha256Bytes(raw.data(), raw.size(), h1);
        WipeStr(raw);
        hb.v1 = FormatCr1mHwidFromHash(h1);
        SecureZeroMemory(h1, sizeof(h1));
    }

    // 2. Physical Silicon Hardware Profile (HWID V3 GPU-independent Core + Legacy V2 Multi-Adapter Bridge)
    std::string cpuSig;
    ReadCpuHardware(cpuSig);

    SmbiosSnapshot smbios = ReadSmbiosSnapshot();
    if (!smbios.readOk) {
        hb.spoof.smbiosReadFailed = true;
    }
    if (smbios.uuidAllZero || smbios.uuidAllFF || smbios.uuidMalformed) {
        hb.spoof.badSmbiosUuid = true;
    }

    auto diffNonEmpty = [](const std::string& a, const std::string& b) -> bool {
        if (a.empty() || b.empty()) return false;
        return ToUpperAscii(Trim(a)) != ToUpperAscii(Trim(b));
    };
    std::string regSysProd   = ReadRegBiosValue(L"SystemProductName");
    std::string regBoardProd = ReadRegBiosValue(L"BaseBoardProduct");
    std::string regBoardMfr  = ReadRegBiosValue(L"BaseBoardManufacturer");
    if (smbios.readOk && (diffNonEmpty(regSysProd, smbios.sysProd) ||
                          diffNonEmpty(regBoardProd, smbios.boardProd) ||
                          diffNonEmpty(regBoardMfr, smbios.boardMfr))) {
        hb.spoof.regVsSmbiosMismatch = true;
    }

    // Exclude volatile BIOS version so motherboard BIOS updates never break keys
    std::string boardSig = ToUpperAscii(
        smbios.uuidHex + "|" + smbios.sysMfr + "|" + smbios.sysProd + "|" +
        smbios.boardMfr + "|" + smbios.boardProd + "|" + smbios.boardSerial
    );

    // Normalized non-placeholder board identity for component-level self-healing anchors
    auto normToken = [](const std::string& s) -> std::string {
        return IsGenericSmbiosToken(s) ? std::string() : ToUpperAscii(Trim(s));
    };
    std::string normBoardSig =
        normToken(smbios.sysMfr) + "|" + normToken(smbios.sysProd) + "|" +
        normToken(smbios.boardMfr) + "|" + normToken(smbios.boardProd) + "|" +
        normToken(smbios.boardSerial) + "|" + normToken(smbios.sysSerial);

    bool hasValidUuid = smbios.readOk && smbios.uuidHex.size() == 32 &&
                        !smbios.uuidAllZero && !smbios.uuidAllFF && !smbios.uuidMalformed;
    bool hasUniqueSmbios = smbios.readOk &&
                           (hasValidUuid ||
                            !IsGenericSmbiosToken(smbios.boardSerial) ||
                            !IsGenericSmbiosToken(smbios.sysSerial));

    // Primary HWID V3 Core Anchor (CPU + SMBIOS; zero DXGI GPU dependency!)
    {
        std::string coreIn;
        if (hasUniqueSmbios || guid.empty()) {
            coreIn = "CR1M_HWID_CORE_V3|" + cpuSig + "|" + boardSig;
        } else {
            hb.usedMachineGuidFallback = true;
            coreIn = "CR1M_HWID_CORE_V3_MG|" + cpuSig + "|" + boardSig + "|" + ToUpperAscii(guid);
        }
        BYTE hc[32]{};
        ComputeSha256Bytes(coreIn.data(), coreIn.size(), hc);
        WipeStr(coreIn);
        hb.coreId = BytesToUpperHex(hc, 32);
        SecureZeroMemory(hc, sizeof(hc));
    }

    // Non-PII one-way component hashes (for bounded self-healing CPU/BIOS upgrade verification)
    hb.cpuHash = HashDomainLowerHex("CR1M_COMP_CPU_V1|", cpuSig);
    if (hasValidUuid) {
        hb.uuidHash = HashDomainLowerHex("CR1M_COMP_UUID_V1|", ToUpperAscii(smbios.uuidHex));
    }
    if (normBoardSig != "|||||") {
        hb.boardHash = HashDomainLowerHex("CR1M_COMP_BOARD_V1|", normBoardSig);
    }
    if (!guid.empty()) {
        hb.osGuidHash = HashDomainLowerHex("CR1M_COMP_OS_V1|", ToUpperAscii(guid));
    }

    // Legacy v2.6.0 DXGI GPU-coupled profile (kept ONLY for backward-compatible receipt check & auto-migration)
    std::string gpuSig;
    std::vector<std::string> allGpuSigs;
    EnumerateGpuHardwareSigs(gpuSig, allGpuSigs);

    {
        std::string v2In = "CR1M_HWID_V2|" + cpuSig + "|" + boardSig + "|" + gpuSig;
        BYTE h2[32]{};
        ComputeSha256Bytes(v2In.data(), v2In.size(), h2);
        WipeStr(v2In);
        hb.v2 = FormatCr1mHwidFromHash(h2);
        SecureZeroMemory(h2, sizeof(h2));
    }

    for (const auto& candGpu : allGpuSigs) {
        std::string ptIn = "CR1M_TRIAL_PHYS_V1|" + cpuSig + "|" + boardSig + "|" + candGpu;
        BYTE ht[32]{};
        ComputeSha256Bytes(ptIn.data(), ptIn.size(), ht);
        WipeStr(ptIn);
        std::string candId = BytesToUpperHex(ht, 32);
        SecureZeroMemory(ht, sizeof(ht));
        if (hb.physTrialId.empty()) {
            hb.physTrialId = candId;
        }
        if (hb.legacyCandidateIds.size() < 4 &&
            std::find(hb.legacyCandidateIds.begin(), hb.legacyCandidateIds.end(), candId) == hb.legacyCandidateIds.end()) {
            hb.legacyCandidateIds.push_back(std::move(candId));
        }
    }

    WipeStr(cpuSig);
    WipeStr(boardSig);
    WipeStr(normBoardSig);
    WipeStr(guid);
    return hb;
}

void PrintSpooferWarning(const SpoofReport& sp) {
    if (!sp.hasPurchaseWarning()) return;
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
    ConPrint(TR("\n  [!] HARDWARE / SPOOFER WARNING DETECTED:\n      ",
                "\n  [!] \xD0\x9E\xD0\x91\xD0\x9D\xD0\x90\xD0\xA0\xD0\xA3\xD0\x96\xD0\x95\xD0\x9D \xD0\xA1\xD0\x9F\xD0\xA3\xD0\xA4\xD0\x95\xD0\xA0 / \xD0\x98\xD0\x97\xD0\x9C\xD0\x95\xD0\x9D\xD0\x95\xD0\x9D\xD0\x98\xD0\x95 \xD0\x9E\xD0\x91\xD0\x9E\xD0\xA0\xD0\xA3\xD0\x94\xD0\x9E\xD0\x92\xD0\x90\xD0\x9D\xD0\x98\xD0\xAF:\n      ") +
             (IsRu() ? sp.summaryRu() : sp.summaryEn()) + "\n");
    ConPrint(TR("      If an HWID spoofer is active (e.g. from another game), DISABLE IT and\n"
                "      REBOOT before activating your license key, or your key will bind to a temporary ID!\n",
                "      \xD0\x95\xD1\x81\xD0\xBB\xD0\xB8 \xD1\x83 \xD0\xB2\xD0\xB0\xD1\x81 \xD0\xB2\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD1\x91\xD0\xBD HWID-\xD1\x81\xD0\xBF\xD1\x83\xD1\x84\xD0\xB5\xD1\x80 (\xD0\xB4\xD0\xBB\xD1\x8F \xD0\xB4\xD1\x80\xD1\x83\xD0\xB3\xD0\xBE\xD0\xB9 \xD0\xB8\xD0\xB3\xD1\x80\xD1\x8B), \xD0\x9E\xD0\xA2\xD0\x9A\xD0\x9B\xD0\xAE\xD0\xA7\xD0\x98\xD0\xA2\xD0\x95 \xD0\xB5\xD0\xB3\xD0\xBE \xD0\xB8\n"
                "      \xD0\x9F\xD0\x95\xD0\xA0\xD0\x95\xD0\x97\xD0\x90\xD0\x93\xD0\xA0\xD0\xA3\xD0\x97\xD0\x98\xD0\xA2\xD0\x95 \xD0\x9F\xD0\x9A \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB4 \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD0\xB5\xD0\xB9 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB0, \xD0\xB8\xD0\xBD\xD0\xB0\xD1\x87\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB6\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F \xD0\xBA \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xBD\xD0\xBE\xD0\xBC\xD1\x83 ID!\n"));
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

bool ConfirmSpooferBeforeBind(const HwidBundle& hb, bool nonInteractive) {
    if (!hb.spoof.hasPurchaseWarning()) return true;
    PrintSpooferWarning(hb.spoof);
    if (nonInteractive) return false;
    ConPrint(TR("  Continue binding this license key to your current hardware anyway? [Y/N]: ",
                "  \xD0\x92\xD1\x81\xD1\x91 \xD1\x80\xD0\xB0\xD0\xB2\xD0\xBD\xD0\xBE \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xB0\xD1\x82\xD1\x8C \xD1\x8D\xD1\x82\xD0\xBE\xD1\x82 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBA \xD1\x82\xD0\xB5\xD0\xBA\xD1\x83\xD1\x89\xD0\xB5\xD0\xBC\xD1\x83 \xD0\xBE\xD0\xB1\xD0\xBE\xD1\x80\xD1\x83\xD0\xB4\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x8E? [Y/N]: "));
    std::string ans;
    if (!std::getline(std::cin, ans)) return false;
    std::string trimmed = Trim(ans);
    std::string t = ToUpperAscii(trimmed);
    if (!t.empty() && (t[0] == 'Y' || trimmed.find("\xD0\x94") == 0 || trimmed.find("\xD0\xB4") == 0)) {
        return true;
    }
    ConPrint(TR("  [!] Activation cancelled. Disable spoofer, reboot, and paste your key again.\n\n",
                "  [!] \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F \xD0\xBE\xD1\x82\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xB0. \xD0\x9E\xD1\x82\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB8\xD1\x82\xD0\xB5 \xD1\x81\xD0\xBF\xD1\x83\xD1\x84\xD0\xB5\xD1\x80, \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD0\xB3\xD1\x80\xD1\x83\xD0\xB7\xD0\xB8\xD1\x82\xD0\xB5 \xD0\x9F\xD0\x9A \xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD1\x81\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xB0.\n\n"));
    return false;
}

} // namespace cr1m
