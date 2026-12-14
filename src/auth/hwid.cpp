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

std::string ReadGpuHardwareSig() {
    std::string bestDiscreteSig;
    uint64_t bestDiscreteVram = 0;
    std::string bestFallbackSig;
    uint64_t bestFallbackVram = 0;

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
    if (!bestDiscreteSig.empty()) return bestDiscreteSig;
    if (!bestFallbackSig.empty()) return bestFallbackSig;
    return "NO_DXGI_GPU";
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

bool SpoofReport::hasTrialBlockFlag() const {
    return regVsSmbiosMismatch;
}

bool SpoofReport::hasPurchaseWarning() const {
    return regVsSmbiosMismatch || badSmbiosUuid;
}

std::string SpoofReport::summaryEn() const {
    std::vector<std::string> r;
    if (regVsSmbiosMismatch) r.push_back("Registry BIOS vs Raw SMBIOS mismatch");
    if (badSmbiosUuid)       r.push_back("Invalid/Zeroed/Synthetic SMBIOS System UUID");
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
    std::string out;
    for (size_t i = 0; i < r.size(); ++i) {
        if (i) out += "; ";
        out += r[i];
    }
    return out;
}

SmbiosSnapshot ReadSmbiosSnapshot() {
    SmbiosSnapshot snap;
    DWORD sz = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
    if (sz < 16 || sz > 1024 * 1024) return snap;
    std::vector<uint8_t> buf(sz);
    if (GetSystemFirmwareTable('RSMB', 0, buf.data(), sz) != sz) return snap;

    size_t i = 8;
    while (i + 4 <= buf.size()) {
        uint8_t type = buf[i];
        uint8_t len = buf[i + 1];
        if (len < 4 || i + len > buf.size()) break;
        size_t strStart = i + len;

        if (type == 1 && len >= 8) {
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
    return snap;
}

HwidBundle ComputeHwidBundle() {
    HwidBundle hb;

    // 1. Legacy V1 HWID
    std::string guid;
    {
        HKEY hKey = NULL;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography",
                          0, KEY_READ | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
            WCHAR buf[256]{};
            DWORD cb = sizeof(buf) - sizeof(WCHAR);
            if (RegQueryValueExW(hKey, L"MachineGuid", NULL, NULL, reinterpret_cast<LPBYTE>(buf), &cb) == ERROR_SUCCESS) {
                guid = WideToUtf8(buf);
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

    // 2. Physical Silicon Hardware Profile (V2 HWID + Trial Phys Anchor, 100% compatible with existing licenses)
    std::string cpuSig;
    ReadCpuHardware(cpuSig);

    SmbiosSnapshot smbios = ReadSmbiosSnapshot();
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
    if (diffNonEmpty(regSysProd, smbios.sysProd) ||
        diffNonEmpty(regBoardProd, smbios.boardProd) ||
        diffNonEmpty(regBoardMfr, smbios.boardMfr)) {
        hb.spoof.regVsSmbiosMismatch = true;
    }

    std::string gpuSig = ReadGpuHardwareSig();

    // Exclude volatile BIOS version so motherboard BIOS updates never break V2 keys
    std::string boardSig = ToUpperAscii(
        smbios.uuidHex + "|" + smbios.sysMfr + "|" + smbios.sysProd + "|" +
        smbios.boardMfr + "|" + smbios.boardProd + "|" + smbios.boardSerial
    );

    {
        std::string v2In = "CR1M_HWID_V2|" + cpuSig + "|" + boardSig + "|" + gpuSig;
        BYTE h2[32]{};
        ComputeSha256Bytes(v2In.data(), v2In.size(), h2);
        WipeStr(v2In);
        hb.v2 = FormatCr1mHwidFromHash(h2);
        SecureZeroMemory(h2, sizeof(h2));
    }

    {
        std::string ptIn = "CR1M_TRIAL_PHYS_V1|" + cpuSig + "|" + boardSig + "|" + gpuSig;
        BYTE ht[32]{};
        ComputeSha256Bytes(ptIn.data(), ptIn.size(), ht);
        WipeStr(ptIn);
        hb.physTrialId = BytesToUpperHex(ht, 32);
        SecureZeroMemory(ht, sizeof(ht));
    }

    WipeStr(cpuSig);
    WipeStr(boardSig);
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
