// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include "cr1m/i18n.hpp"
#include "cr1m/util.hpp"
#include <algorithm>
#include <cwctype>
#include <iostream>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace cr1m {

namespace {

UiLang gLang = UiLang::EN;
bool   gHeadlessSilent = false;
int    gInteractiveStdoutCache = -1;

bool LangFromPrimaryLangId(LANGID lid, UiLang& out) {
    switch (PRIMARYLANGID(lid)) {
        case 0x19: // Russian
        case 0x22: // Ukrainian
        case 0x23: // Belarusian
        case 0x28: // Tajik
        case 0x3F: // Kazakh
        case 0x40: // Kyrgyz
        case 0x43: // Uzbek
            out = UiLang::RU;
            return true;
        case 0x0C: // French
            out = UiLang::FR;
            return true;
        case 0x1F: // Turkish
            out = UiLang::TR;
            return true;
        case 0x01: // Arabic
            out = UiLang::AR;
            return true;
        case 0x15: // Polish
            out = UiLang::PL;
            return true;
        default:
            return false;
    }
}

bool LangFromLocaleTag(std::wstring tag, UiLang& out) {
    for (wchar_t& c : tag) c = static_cast<wchar_t>(towlower(c));
    auto hasPrefix = [&](const wchar_t* p) -> bool {
        size_t n = wcslen(p);
        return tag.size() >= n && tag.compare(0, n, p) == 0 &&
               (tag.size() == n || tag[n] == L'-' || tag[n] == L'_');
    };
    auto hasRegion = [&](const wchar_t* r) -> bool {
        size_t pos = tag.find(r);
        if (pos == std::wstring::npos) return false;
        size_t end = pos + wcslen(r);
        return (end == tag.size() || tag[end] == L'-' || tag[end] == L'_');
    };

    static const wchar_t* kCisPrefixes[] = { L"ru", L"uk", L"be", L"kk", L"ky", L"uz", L"tg" };
    for (const wchar_t* p : kCisPrefixes) {
        if (hasPrefix(p)) { out = UiLang::RU; return true; }
    }
    if (hasPrefix(L"fr")) { out = UiLang::FR; return true; }
    if (hasPrefix(L"tr")) { out = UiLang::TR; return true; }
    if (hasPrefix(L"ar")) { out = UiLang::AR; return true; }
    if (hasPrefix(L"pl")) { out = UiLang::PL; return true; }

    static const wchar_t* kCisRegions[] = { L"-ru", L"-ua", L"-by", L"-kz", L"-kg", L"-uz", L"-tj" };
    for (const wchar_t* r : kCisRegions) {
        if (hasRegion(r)) { out = UiLang::RU; return true; }
    }
    if (hasRegion(L"-fr") || hasRegion(L"-mc")) { out = UiLang::FR; return true; }
    if (hasRegion(L"-tr")) { out = UiLang::TR; return true; }
    if (hasRegion(L"-pl")) { out = UiLang::PL; return true; }

    static const wchar_t* kArRegions[] = {
        L"-sa", L"-ae", L"-eg", L"-iq", L"-jo", L"-kw", L"-qa", L"-bh",
        L"-om", L"-lb", L"-sy", L"-ye", L"-ps", L"-ly", L"-sd", L"-ma", L"-dz", L"-tn"
    };
    for (const wchar_t* r : kArRegions) {
        if (hasRegion(r)) { out = UiLang::AR; return true; }
    }
    return false;
}

std::string GetLanguagePrefPath() {
    return GetAppDataBaseDir() + "\\language.cfg";
}

std::string LoadSavedLangPref() {
    std::string text;
    if (!ReadFileUtf8W(Utf8ToWide(GetLanguagePrefPath()), text)) return "";
    std::istringstream iss(text);
    std::string line;
    std::getline(iss, line);
    std::string u = ToUpperAscii(Trim(line));
    if (IsValidExplicitLangCode(u)) return u;
    return "";
}

void SaveLangPref(UiLang lang) {
    std::string base = GetAppDataBaseDir();
    CreateDirW(Utf8ToWide(base));
    WriteFileUtf8W(Utf8ToWide(GetLanguagePrefPath()), std::string(UiLangToCode(lang)) + "\n");
}

} // namespace

UiLang GetUiLang() { return gLang; }
void   SetUiLang(UiLang lang) { gLang = lang; }
bool   IsRu() { return gLang == UiLang::RU; }

const char* UiLangToCode(UiLang lang) {
    switch (lang) {
        case UiLang::EN: return "EN";
        case UiLang::RU: return "RU";
        case UiLang::FR: return "FR";
        case UiLang::TR: return "TR";
        case UiLang::AR: return "AR";
        case UiLang::PL: return "PL";
    }
    return "EN";
}

bool IsValidExplicitLangCode(const std::string& code) {
    std::string u = ToUpperAscii(Trim(code));
    return (u == "EN" || u == "RU" || u == "FR" || u == "TR" || u == "AR" || u == "PL");
}

UiLang UiLangFromCode(const std::string& code, UiLang fallback) {
    std::string u = ToUpperAscii(Trim(code));
    if (u == "EN") return UiLang::EN;
    if (u == "RU") return UiLang::RU;
    if (u == "FR") return UiLang::FR;
    if (u == "TR") return UiLang::TR;
    if (u == "AR") return UiLang::AR;
    if (u == "PL") return UiLang::PL;
    return fallback;
}

void SetHeadlessSilentConsole(bool silent) { gHeadlessSilent = silent; }
void ResetStdoutInteractiveCache() { gInteractiveStdoutCache = -1; }

bool IsInteractiveStdout() {
    if (gHeadlessSilent) return false;
    if (gInteractiveStdoutCache < 0) {
        HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        gInteractiveStdoutCache = (h != INVALID_HANDLE_VALUE && h != NULL &&
                                   GetFileType(h) == FILE_TYPE_CHAR && GetConsoleMode(h, &mode)) ? 1 : 0;
    }
    return gInteractiveStdoutCache == 1;
}

void ConPrint(const std::string& utf8) {
    if (utf8.empty() || gHeadlessSilent) return;
    if (IsInteractiveStdout()) {
        std::wstring w = Utf8ToWide(utf8);
        if (!w.empty()) {
            DWORD written = 0;
            WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), w.c_str(), static_cast<DWORD>(w.size()), &written, nullptr);
            return;
        }
    }
    std::cout << utf8 << std::flush;
}

void ConClearInteractiveScreen() {
    if (!IsInteractiveStdout()) return;
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!GetConsoleScreenBufferInfo(h, &csbi)) return;
    DWORD cells = static_cast<DWORD>(csbi.dwSize.X) * static_cast<DWORD>(csbi.dwSize.Y);
    COORD home{ 0, 0 };
    DWORD written = 0;
    FillConsoleOutputCharacterW(h, L' ', cells, home, &written);
    FillConsoleOutputAttribute(h, csbi.wAttributes, cells, home, &written);
    SetConsoleCursorPosition(h, home);
}

UiLang DetectOsLocaleLang() {
    UiLang detected = UiLang::EN;
    if (LangFromPrimaryLangId(GetUserDefaultUILanguage(), detected)) return detected;
    if (LangFromPrimaryLangId(LANGIDFROMLCID(GetUserDefaultLCID()), detected)) return detected;

    wchar_t locName[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(locName, LOCALE_NAME_MAX_LENGTH) > 0 &&
        LangFromLocaleTag(locName, detected)) {
        return detected;
    }

    ULONG numLangs = 0, bufLen = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numLangs, nullptr, &bufLen) && bufLen > 0) {
        std::vector<wchar_t> buf(bufLen, L'\0');
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numLangs, buf.data(), &bufLen) && numLangs > 0) {
            if (LangFromLocaleTag(buf.data(), detected)) return detected;
        }
    }
    if (LangFromPrimaryLangId(GetSystemDefaultUILanguage(), detected)) return detected;
    return UiLang::EN;
}

bool DetectRussianOsLocale() {
    return DetectOsLocaleLang() == UiLang::RU;
}

UiLang MapCountryCodeToLang(const std::string& iso2Country, UiLang osFallback) {
    std::string cc = ToUpperAscii(Trim(iso2Country));
    if (cc.size() != 2) return osFallback;

    // CIS / Russian-speaking regions
    if (cc == "RU" || cc == "BY" || cc == "KZ" || cc == "KG" ||
        cc == "TJ" || cc == "UZ" || cc == "MD" || cc == "AM" ||
        cc == "AZ" || cc == "TM" || cc == "UA") {
        return UiLang::RU;
    }
    // Turkish-speaking regions
    if (cc == "TR" || cc == "CY") {
        return UiLang::TR;
    }
    // Polish-speaking region
    if (cc == "PL") {
        return UiLang::PL;
    }
    // Arabic-speaking MENA regions
    if (cc == "SA" || cc == "AE" || cc == "EG" || cc == "IQ" || cc == "JO" ||
        cc == "KW" || cc == "QA" || cc == "BH" || cc == "OM" || cc == "LB" ||
        cc == "SY" || cc == "YE" || cc == "PS" || cc == "LY" || cc == "SD" ||
        cc == "MA" || cc == "DZ" || cc == "TN" || cc == "MR" || cc == "SO" ||
        cc == "DJ" || cc == "KM") {
        return UiLang::AR;
    }
    // Francophone regions
    if (cc == "FR" || cc == "MC" || cc == "LU" || cc == "RE" || cc == "GP" ||
        cc == "MQ" || cc == "GF" || cc == "YT" || cc == "NC" || cc == "PF" ||
        cc == "PM" || cc == "WF" || cc == "SN" || cc == "CI" || cc == "CM" ||
        cc == "ML" || cc == "BF" || cc == "NE" || cc == "TG" || cc == "BJ" ||
        cc == "GA" || cc == "CG" || cc == "CD" || cc == "MG" || cc == "HT") {
        return UiLang::FR;
    }
    // Multilingual countries: honor French OS locale in BE/CH/CA, otherwise English
    if (cc == "BE" || cc == "CH" || cc == "CA") {
        return (osFallback == UiLang::FR) ? UiLang::FR : UiLang::EN;
    }
    return UiLang::EN;
}

namespace {

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool ContainsAnyToken(const std::string& haystack, const char* const* needles, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (haystack.find(needles[i]) != std::string::npos) return true;
    }
    return false;
}

bool HasWordVpn(const std::string& s) {
    size_t pos = 0;
    while ((pos = s.find("vpn", pos)) != std::string::npos) {
        bool leftOk = (pos == 0) || !((s[pos - 1] >= 'a' && s[pos - 1] <= 'z') || (s[pos - 1] >= '0' && s[pos - 1] <= '9'));
        size_t end = pos + 3;
        bool rightOk = (end == s.size()) || !((s[end] >= 'a' && s[end] <= 'z') || (s[end] >= '0' && s[end] <= '9'));
        if (leftOk || rightOk) return true;
        pos = end;
    }
    return false;
}

bool HasActiveWindowsSystemProxy() {
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings",
                      0, KEY_READ, &hk) != ERROR_SUCCESS) {
        return false;
    }
    DWORD enabled = 0;
    DWORD ty = 0;
    DWORD cb = sizeof(enabled);
    bool proxyOn = (RegQueryValueExW(hk, L"ProxyEnable", NULL, &ty,
                                     reinterpret_cast<LPBYTE>(&enabled), &cb) == ERROR_SUCCESS &&
                    ty == REG_DWORD && enabled != 0);
    bool hasServer = false;
    if (proxyOn) {
        DWORD sTy = 0, sCb = 0;
        if (RegQueryValueExW(hk, L"ProxyServer", NULL, &sTy, NULL, &sCb) == ERROR_SUCCESS &&
            sTy == REG_SZ && sCb > sizeof(wchar_t) && sCb <= 4096) {
            std::wstring srv(sCb / sizeof(wchar_t), L'\0');
            if (RegQueryValueExW(hk, L"ProxyServer", NULL, &sTy,
                                 reinterpret_cast<LPBYTE>(srv.data()), &sCb) == ERROR_SUCCESS) {
                while (!srv.empty() && srv.back() == L'\0') srv.pop_back();
                hasServer = !Trim(WideToUtf8(srv)).empty();
            }
        }
    }
    RegCloseKey(hk);
    return proxyOn && hasServer;
}

bool IsUsableUnicastSockaddr(const SOCKET_ADDRESS& sa) {
    if (!sa.lpSockaddr) return false;
    if (sa.lpSockaddr->sa_family == AF_INET) {
        const auto* sin = reinterpret_cast<const sockaddr_in*>(sa.lpSockaddr);
        const uint8_t* b = reinterpret_cast<const uint8_t*>(&sin->sin_addr);
        if (b[0] == 127) return false;                    // loopback 127.0.0.0/8
        if (b[0] == 169 && b[1] == 254) return false;     // APIPA link-local 169.254.0.0/16
        if (b[0] == 0) return false;                      // unspecified
        return true;
    }
    if (sa.lpSockaddr->sa_family == AF_INET6) {
        const auto* sin6 = reinterpret_cast<const sockaddr_in6*>(sa.lpSockaddr);
        const uint8_t* b = reinterpret_cast<const uint8_t*>(&sin6->sin6_addr);
        bool allZero = true;
        for (int i = 0; i < 15; ++i) if (b[i] != 0) { allZero = false; break; }
        if (allZero && (b[15] == 0 || b[15] == 1)) return false; // :: or ::1
        if (b[0] == 0xFE && (b[1] & 0xC0) == 0x80) return false; // fe80::/10 link-local
        return true;
    }
    return false;
}

} // namespace

bool IsVpnAdapterMatch(const VpnAdapterSample& sample) {
    if (!sample.operUp || !sample.hasUnicastIp) return false;

    const std::string combined = ToLowerAscii(sample.friendlyName + " " + sample.description);

    // Exclude local VM, container, loopback, and Windows built-in IPv6 transition interfaces
    static const char* const kIgnoredAdapters[] = {
        "loopback", "teredo", "isatap", "6to4", "ip-https", "iphttps",
        "hyper-v", "vethernet", "wsl", "docker", "vmware", "vmnet",
        "virtualbox", "vbox", "npcap", "bluetooth", "wi-fi direct",
        "kernel debug", "hosted network", "microsoft km-test"
    };
    if (ContainsAnyToken(combined, kIgnoredAdapters, sizeof(kIgnoredAdapters) / sizeof(kIgnoredAdapters[0]))) {
        return false;
    }

    // Mesh LAN / private overlay tools only count as VPN if actively carrying default internet traffic
    static const char* const kMeshOverlays[] = {
        "tailscale", "zerotier", "hamachi", "radmin"
    };
    if (ContainsAnyToken(combined, kMeshOverlays, sizeof(kMeshOverlays) / sizeof(kMeshOverlays[0]))) {
        return sample.hasDefaultRoute;
    }

    // Windows built-in dial-up / IKEv2 / L2TP / SSTP / PPTP VPN (IF_TYPE_PPP == 23)
    if (sample.ifType == 23u) {
        return sample.hasDefaultRoute || sample.hasGateway;
    }

    // Known consumer, open-source, proxy-tun, and enterprise VPN drivers/adapters
    static const char* const kKnownVpnSignatures[] = {
        "wintun", "wireguard", "tap-windows", "openvpn", "ovpn", "dco-win",
        "tun2socks", "sing-tun", "sing-box", "clash", "mihomo", "flclash",
        "v2ray", "xray", "nekoray", "nekobox", "hiddify", "amnezia", "outline",
        "nordlynx", "nordvpn", "protonvpn", "proton vpn", "mullvad", "surfshark",
        "expressvpn", "lightway", "cyberghost", "windscribe", "private internet access",
        "ivpn", "hide.me", "hotspot shield", "catapult", "tunnelbear", "adguard vpn",
        "kaspersky vpn", "cloudflarewarp", "cloudflare warp", "psiphon", "lantern",
        "softether", "anyconnect", "cisco secure client", "globalprotect", "pangp",
        "fortinet", "fortissl", "forticlient", "pulse secure", "ivanti", "juniper",
        "check point", "checkpoint", "sonicwall", "netextender", "sophos",
        "watchguard", "big-ip", "citrix", "zscaler", "netskope", "twingate",
        "perimeter 81"
    };
    if (ContainsAnyToken(combined, kKnownVpnSignatures, sizeof(kKnownVpnSignatures) / sizeof(kKnownVpnSignatures[0]))) {
        return true;
    }
    if (HasWordVpn(combined)) {
        return true;
    }

    // Any other non-ignored virtual or tunnel interface actively routing default internet traffic
    if ((sample.ifType == 53u || sample.ifType == 131u) && sample.hasDefaultRoute) {
        return true;
    }

    return false;
}

bool DetectActiveVpn() {
    if (HasActiveWindowsSystemProxy()) {
        return true;
    }

    // Collect interfaces carrying an active default internet route (0.0.0.0/0, split 0.0.0.0/1 + 128.0.0.0/1,
    // ::/0, or split ::/1 + 8000::/1)
    struct RouteBits {
        bool v4Default = false;
        bool v4LowHalf = false;
        bool v4HighHalf = false;
        bool v6Default = false;
        bool v6LowHalf = false;
        bool v6HighHalf = false;
        bool hasDefault() const {
            return v4Default || (v4LowHalf && v4HighHalf) || v6Default || (v6LowHalf && v6HighHalf);
        }
    };
    std::unordered_map<uint64_t, RouteBits> routeMap;

    PMIB_IPFORWARD_TABLE2 fwdTable = nullptr;
    if (GetIpForwardTable2(AF_UNSPEC, &fwdTable) == NO_ERROR && fwdTable) {
        for (ULONG i = 0; i < fwdTable->NumEntries; ++i) {
            const MIB_IPFORWARD_ROW2& row = fwdTable->Table[i];
            uint64_t luid = row.InterfaceLuid.Value;
            const auto& pfx = row.DestinationPrefix;
            if (pfx.Prefix.si_family == AF_INET) {
                const uint8_t* b = reinterpret_cast<const uint8_t*>(&pfx.Prefix.Ipv4.sin_addr);
                if (pfx.PrefixLength == 0) {
                    routeMap[luid].v4Default = true;
                } else if (pfx.PrefixLength == 1) {
                    if (b[0] == 0) routeMap[luid].v4LowHalf = true;
                    else if (b[0] == 128) routeMap[luid].v4HighHalf = true;
                }
            } else if (pfx.Prefix.si_family == AF_INET6) {
                const uint8_t* b = reinterpret_cast<const uint8_t*>(&pfx.Prefix.Ipv6.sin6_addr);
                if (pfx.PrefixLength == 0) {
                    routeMap[luid].v6Default = true;
                } else if (pfx.PrefixLength == 1) {
                    if (b[0] == 0x00) routeMap[luid].v6LowHalf = true;
                    else if (b[0] == 0x80) routeMap[luid].v6HighHalf = true;
                }
            }
        }
        FreeMibTable(fwdTable);
    }

    ULONG bufLen = 16384;
    std::vector<uint8_t> buf(bufLen);
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                  GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG rc = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
                                    reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &bufLen);
    if (rc == ERROR_BUFFER_OVERFLOW && bufLen > 0 && bufLen <= (2u * 1024u * 1024u)) {
        buf.resize(bufLen);
        rc = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
                                  reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &bufLen);
    }
    if (rc != ERROR_SUCCESS) {
        return false;
    }

    for (PIP_ADAPTER_ADDRESSES aa = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
         aa != nullptr;
         aa = aa->Next) {
        if (aa->OperStatus != IfOperStatusUp) continue;
        if (aa->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;

        bool hasUnicast = false;
        for (PIP_ADAPTER_UNICAST_ADDRESS ua = aa->FirstUnicastAddress; ua; ua = ua->Next) {
            if (IsUsableUnicastSockaddr(ua->Address)) {
                hasUnicast = true;
                break;
            }
        }
        if (!hasUnicast) continue;

        VpnAdapterSample sample{};
        sample.ifType = static_cast<uint32_t>(aa->IfType);
        sample.operUp = true;
        sample.hasUnicastIp = true;
        sample.hasGateway = (aa->FirstGatewayAddress != nullptr);
        auto it = routeMap.find(aa->Luid.Value);
        if (it != routeMap.end()) {
            sample.hasDefaultRoute = it->second.hasDefault();
        }
        if (aa->FriendlyName) sample.friendlyName = WideToUtf8(aa->FriendlyName);
        if (aa->Description)  sample.description  = WideToUtf8(aa->Description);

        if (IsVpnAdapterMatch(sample)) {
            return true;
        }
    }

    return false;
}

void ResolveUiLanguageSilent(const std::string& cfgLang,
                             const std::string& cliLang,
                             bool resetLang,
                             const std::string& cachedCountry,
                             bool vpnActive) {
    if (resetLang) {
        DeleteFileW(Utf8ToWide(GetLanguagePrefPath()).c_str());
    }
    if (IsValidExplicitLangCode(cliLang)) {
        gLang = UiLangFromCode(cliLang);
        return;
    }
    if (IsValidExplicitLangCode(cfgLang)) {
        gLang = UiLangFromCode(cfgLang);
        return;
    }

    // VPN users on AUTO default to English so VPN exit countries never force a random language
    if (vpnActive) {
        gLang = UiLang::EN;
        return;
    }

    UiLang osLang = DetectOsLocaleLang();
    if (!cachedCountry.empty()) {
        gLang = MapCountryCodeToLang(cachedCountry, osLang);
        return;
    }
    gLang = osLang;
}

void SaveAndApplyUiLanguage(UiLang lang) {
    gLang = lang;
    SaveLangPref(lang);
}

void ResolveUiLanguage(const std::string& cfgLang,
                       const std::string& cliLang,
                       bool resetLang,
                       bool nonInteractive) {
    if (resetLang) {
        DeleteFileW(Utf8ToWide(GetLanguagePrefPath()).c_str());
    }
    if (IsValidExplicitLangCode(cliLang)) { gLang = UiLangFromCode(cliLang); return; }
    if (IsValidExplicitLangCode(cfgLang)) { gLang = UiLangFromCode(cfgLang); return; }

    std::string saved = LoadSavedLangPref();
    if (!saved.empty()) { gLang = UiLangFromCode(saved); return; }

    bool osRu = DetectRussianOsLocale();
    if (nonInteractive) {
        gLang = DetectActiveVpn() ? UiLang::EN : DetectOsLocaleLang();
        return;
    }

    SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    ConPrint("============================================================================\n");
    ConPrint("                        CR1M Pro Mod  |  Language / \xD0\xAF\xD0\xB7\xD1\x8B\xD0\xBA\n");
    ConPrint("============================================================================\n\n");
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);

    ConPrint("  Choose preferred interface language / \xD0\x92\xD1\x8B\xD0\xB1\xD0\xB5\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5 \xD1\x8F\xD0\xB7\xD1\x8B\xD0\xBA \xD0\xB8\xD0\xBD\xD1\x82\xD0\xB5\xD1\x80\xD1\x84\xD0\xB5\xD0\xB9\xD1\x81\xD0\xB0:\n\n");
    ConPrint("    [1] English\n");
    ConPrint("    [2] \xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9  (RU / UA / BY / KZ)\n\n");
    ConPrint(std::string("  Detected PC Language / \xD0\xAF\xD0\xB7\xD1\x8B\xD0\xBA \xD0\x9F\xD0\x9A : ") +
             (osRu ? "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9 (RU)" : "English (EN)") + "\n");
    ConPrint("  Asked once & saved / \xD0\xA1\xD0\xBF\xD1\x80\xD0\xB0\xD1\x88\xD0\xB8\xD0\xB2\xD0\xB0\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F \xD0\xBE\xD0\xB4\xD0\xB8\xD0\xBD \xD1\x80\xD0\xB0\xD0\xB7 \xD0\xB8 \xD1\x81\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD1\x8F\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F\n\n");
    ConPrint(std::string("  Select / \xD0\x92\xD1\x8B\xD0\xB1\xD0\xB5\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5 [1/2] (ENTER = ") +
             (osRu ? "2 \xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9" : "1 English") + "): ");

    std::string line;
    UiLang chosen = osRu ? UiLang::RU : UiLang::EN;
    if (std::getline(std::cin, line)) {
        std::string t = ToUpperAscii(Trim(line));
        if (!t.empty()) {
            if (t[0] == '1' || t[0] == 'E') chosen = UiLang::EN;
            else if (t[0] == '2' || t[0] == 'R') chosen = UiLang::RU;
            else if (t.find("\xD0\xA0") == 0 || t.find("\xD1\x80") == 0) chosen = UiLang::RU;
        }
    }
    gLang = chosen;
    SaveLangPref(chosen);
    ConClearInteractiveScreen();
}

} // namespace cr1m
