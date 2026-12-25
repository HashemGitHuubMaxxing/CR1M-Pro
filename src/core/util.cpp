// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/util.hpp"
#include <mmsystem.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace cr1m {

namespace {
std::atomic<bool> gHighResTimerActive{ false };
} // namespace

void WipeStr(std::string& s) {
    if (!s.empty()) SecureZeroMemory(&s[0], s.size());
    s.clear();
}

void WipeWStr(std::wstring& s) {
    if (!s.empty()) SecureZeroMemory(&s[0], s.size() * sizeof(wchar_t));
    s.clear();
}

std::string StripWhitespace(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (i + 2 < s.size() && c == 0xEF && static_cast<unsigned char>(s[i + 1]) == 0xBB &&
            static_cast<unsigned char>(s[i + 2]) == 0xBF) {
            i += 3;
            continue;
        }
        if (i + 2 < s.size() && c == 0xE2 && static_cast<unsigned char>(s[i + 1]) == 0x80 &&
            ((static_cast<unsigned char>(s[i + 2]) >= 0x8B && static_cast<unsigned char>(s[i + 2]) <= 0x8F) ||
             (static_cast<unsigned char>(s[i + 2]) >= 0xAA && static_cast<unsigned char>(s[i + 2]) <= 0xAE))) {
            i += 3;
            continue;
        }
        if (i + 2 < s.size() && c == 0xE2 && static_cast<unsigned char>(s[i + 1]) == 0x81 &&
            static_cast<unsigned char>(s[i + 2]) >= 0xA6 && static_cast<unsigned char>(s[i + 2]) <= 0xA9) {
            i += 3;
            continue;
        }
        if (i + 1 < s.size() && c == 0xC2 && static_cast<unsigned char>(s[i + 1]) == 0xA0) {
            i += 2;
            continue;
        }
        if (c <= 0x20 || std::isspace(c)) {
            ++i;
            continue;
        }
        out += static_cast<char>(c);
        ++i;
    }
    return out;
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b) {
        if (a + 2 < b && static_cast<unsigned char>(s[a]) == 0xEF &&
            static_cast<unsigned char>(s[a + 1]) == 0xBB &&
            static_cast<unsigned char>(s[a + 2]) == 0xBF) {
            a += 3;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(s[a])) || static_cast<unsigned char>(s[a]) <= 0x1F) {
            ++a;
            continue;
        }
        break;
    }
    while (b > a && (std::isspace(static_cast<unsigned char>(s[b - 1])) ||
                     static_cast<unsigned char>(s[b - 1]) <= 0x1F)) {
        --b;
    }
    return s.substr(a, b - a);
}

std::string ToUpperAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? static_cast<size_t>(n) : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n > 0 ? static_cast<size_t>(n) : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

std::string GetEnvVarUtf8(const std::string& name) {
    std::wstring wn = Utf8ToWide(name);
    DWORD need = GetEnvironmentVariableW(wn.c_str(), NULL, 0);
    if (need == 0) return "";
    std::vector<wchar_t> buf(need + 1, L'\0');
    DWORD n = GetEnvironmentVariableW(wn.c_str(), buf.data(), need);
    if (n == 0 || n >= need) return "";
    return WideToUtf8(std::wstring(buf.data(), n));
}

void CreateDirW(const std::wstring& dir) {
    if (dir.empty()) return;
    if (CreateDirectoryW(dir.c_str(), NULL)) return;
    DWORD err = GetLastError();
    if (err == ERROR_ALREADY_EXISTS) return;
    if (err == ERROR_PATH_NOT_FOUND) {
        size_t pos = dir.find_last_of(L"\\/");
        if (pos != std::wstring::npos && pos > 2) {
            CreateDirW(dir.substr(0, pos));
            CreateDirectoryW(dir.c_str(), NULL);
        }
    }
}

bool ReadFileUtf8W(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > (16LL * 1024 * 1024)) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t total = 0;
    while (total < out.size()) {
        DWORD chunk = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - total, 1024 * 1024));
        if (!ReadFile(h, &out[total], want, &chunk, NULL) || chunk == 0) break;
        total += chunk;
    }
    CloseHandle(h);
    out.resize(total);
    if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB && static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

bool WriteFileUtf8W(const std::wstring& path, const std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    size_t total = 0;
    bool ok = true;
    while (total < data.size()) {
        DWORD wr = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(data.size() - total, 1024 * 1024));
        if (!WriteFile(h, data.data() + total, want, &wr, NULL) || wr == 0) {
            ok = false;
            break;
        }
        total += wr;
    }
    CloseHandle(h);
    return ok && total == data.size();
}

bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out, bool& exists) {
    exists = false;
    out.clear();
    std::wstring wp = Utf8ToWide(path);
    DWORD attr = GetFileAttributesW(wp.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    exists = true;
    HANDLE h = CreateFileW(wp.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > (16LL * 1024 * 1024)) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t total = 0;
    while (total < out.size()) {
        DWORD chunk = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - total, 1024 * 1024));
        if (!ReadFile(h, &out[total], want, &chunk, NULL) || chunk == 0) break;
        total += chunk;
    }
    CloseHandle(h);
    out.resize(total);
    return total == static_cast<size_t>(sz.QuadPart);
}

bool SaveLicenseKeyAtomic(const std::string& licDir, const std::string& licPath, const std::string& content) {
    CreateDirW(Utf8ToWide(licDir));
    std::string tmpPath = licPath + ".tmp";
    std::wstring wTmp = Utf8ToWide(tmpPath);
    std::wstring wDst = Utf8ToWide(licPath);
    SetFileAttributesW(wDst.c_str(), FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW(wTmp.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (WriteFileUtf8W(wTmp, content)) {
        if (MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        DeleteFileW(wTmp.c_str());
    }
    return WriteFileUtf8W(wDst, content);
}

std::string CleanKeyPaste(const std::string& raw) {
    std::string s = StripWhitespace(raw);
    auto stripUtf8Wrap = [&]() -> bool {
        if (s.size() >= 3) {
            const unsigned char* b = reinterpret_cast<const unsigned char*>(s.data());
            if (b[0] == 0xE2 && b[1] == 0x80 && (b[2] >= 0x98 && b[2] <= 0x9D)) { s.erase(0, 3); return true; }
            size_t n = s.size();
            if (b[n - 3] == 0xE2 && b[n - 2] == 0x80 && (b[n - 1] >= 0x98 && b[n - 1] <= 0x9D)) { s.erase(n - 3, 3); return true; }
        }
        if (s.size() >= 2) {
            const unsigned char* b = reinterpret_cast<const unsigned char*>(s.data());
            if (b[0] == 0xC2 && (b[1] == 0xAB || b[1] == 0xBB)) { s.erase(0, 2); return true; }
            size_t n = s.size();
            if (b[n - 2] == 0xC2 && (b[n - 1] == 0xAB || b[n - 1] == 0xBB)) { s.erase(n - 2, 2); return true; }
        }
        return false;
    };
    auto isAsciiWrap = [](char c) -> bool {
        return c == '"' || c == '\'' || c == '`' || c == '<' || c == '>' ||
               c == '[' || c == ']' || c == '(' || c == ')' || c == '{' || c == '}' ||
               c == ',' || c == '.' || c == ';' || c == ':';
    };
    bool changed = true;
    while (changed && !s.empty()) {
        changed = stripUtf8Wrap();
        while (!s.empty() && isAsciiWrap(s.front())) { s.erase(s.begin()); changed = true; }
        while (!s.empty() && isAsciiWrap(s.back()))  { s.pop_back(); changed = true; }
    }
    return StripWhitespace(s);
}

std::string GetAppDataBaseDir() {
    std::string appData = GetEnvVarUtf8("APPDATA");
    if (appData.empty()) {
        std::string profile = GetEnvVarUtf8("USERPROFILE");
        if (!profile.empty()) appData = profile + "\\AppData\\Roaming";
    }
    if (appData.empty()) return "CR1M_Pro_Mod";
    return appData + "\\CR1M_Pro_Mod";
}

std::string GetLocalAppDataBaseDir() {
    std::string localApp = GetEnvVarUtf8("LOCALAPPDATA");
    if (localApp.empty()) {
        std::string profile = GetEnvVarUtf8("USERPROFILE");
        if (!profile.empty()) localApp = profile + "\\AppData\\Local";
    }
    if (localApp.empty()) return "";
    return localApp + "\\CR1M_Pro_Mod";
}

std::string GetProgramDataBaseDir() {
    std::string progData = GetEnvVarUtf8("PROGRAMDATA");
    if (progData.empty()) return "";
    return progData + "\\CR1M_Pro_Mod";
}

bool ReadRegCr1mStringW(const std::wstring& valName, std::string& outVal) {
    outVal.clear();
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\CR1MPro", 0, KEY_READ, &hk) != ERROR_SUCCESS) {
        return false;
    }
    DWORD ty = 0, cb = 0;
    bool ok = false;
    if (RegQueryValueExW(hk, valName.c_str(), NULL, &ty, NULL, &cb) == ERROR_SUCCESS &&
        ty == REG_SZ && cb > sizeof(wchar_t) && cb <= 16384) {
        std::wstring wBuf(cb / sizeof(wchar_t), L'\0');
        if (RegQueryValueExW(hk, valName.c_str(), NULL, &ty, reinterpret_cast<LPBYTE>(wBuf.data()), &cb) == ERROR_SUCCESS) {
            while (!wBuf.empty() && wBuf.back() == L'\0') wBuf.pop_back();
            if (!wBuf.empty()) {
                outVal = WideToUtf8(wBuf);
                ok = true;
            }
        }
    }
    RegCloseKey(hk);
    return ok;
}

bool WriteRegCr1mStringW(const std::wstring& valName, const std::string& val) {
    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\CR1MPro", 0, NULL, 0, KEY_SET_VALUE, NULL, &hk, NULL) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring wVal = Utf8ToWide(val);
    LONG r = RegSetValueExW(hk, valName.c_str(), 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(wVal.c_str()),
                            static_cast<DWORD>((wVal.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hk);
    return r == ERROR_SUCCESS;
}

void DeleteRegCr1mValueW(const std::wstring& valName) {
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\CR1MPro", 0, KEY_SET_VALUE, &hk) == ERROR_SUCCESS) {
        RegDeleteValueW(hk, valName.c_str());
        RegCloseKey(hk);
    }
}

bool IsPathInTempDirW(const std::wstring& path) {
    if (path.empty()) return false;
    std::string up = ToUpperAscii(WideToUtf8(path));
    for (char& c : up) if (c == '/') c = '\\';
    if (up.find("\\TEMP\\") != std::string::npos) return true;
    wchar_t tmpBuf[MAX_PATH * 2]{};
    DWORD tn = GetTempPathW(static_cast<DWORD>(sizeof(tmpBuf) / sizeof(tmpBuf[0])), tmpBuf);
    if (tn > 0 && tn < sizeof(tmpBuf) / sizeof(tmpBuf[0])) {
        std::string tmpUp = ToUpperAscii(WideToUtf8(std::wstring(tmpBuf, tn)));
        for (char& c : tmpUp) if (c == '/') c = '\\';
        while (!tmpUp.empty() && tmpUp.back() == '\\') tmpUp.pop_back();
        if (!tmpUp.empty() && up.rfind(tmpUp + "\\", 0) == 0) return true;
    }
    return false;
}

bool IsRunningFromTempZipW() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(NULL, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]))) return false;
    std::wstring wpath(buf, n);
    if (!IsPathInTempDirW(wpath)) return false;
    std::string p = ToUpperAscii(WideToUtf8(wpath));
    return (p.find(".ZIP\\") != std::string::npos) ||
           (p.find("\\7Z") != std::string::npos) ||
           (p.find("\\RAR$") != std::string::npos);
}

void PurgeLegacyDebugLogs() {
    std::string base = GetAppDataBaseDir();
    if (base.empty()) return;
    std::string logsDir = base + "\\logs";
    std::string logFile = logsDir + "\\cr1m_debug.log";
    std::string oldFile = logFile + ".old";
    DeleteFileW(Utf8ToWide(logFile).c_str());
    DeleteFileW(Utf8ToWide(oldFile).c_str());
    RemoveDirectoryW(Utf8ToWide(logsDir).c_str());
}

void SetColor(WORD attr) {
    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), attr);
}

std::string BytesToLowerHex(const BYTE* b, size_t n) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        out.push_back(kHex[(b[i] >> 4) & 0x0F]);
        out.push_back(kHex[b[i] & 0x0F]);
    }
    return out;
}

std::string BytesToUpperHex(const BYTE* b, size_t n) {
    std::ostringstream os;
    for (size_t i = 0; i < n; ++i) {
        os << std::hex << std::setw(2) << std::setfill('0') << std::uppercase << static_cast<int>(b[i]);
    }
    return os.str();
}

bool HexDecode(const std::string& hex, std::vector<BYTE>& out) {
    out.clear();
    if (hex.empty() || (hex.size() & 1u) != 0) return false;
    out.reserve(hex.size() / 2);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nibble(hex[i]);
        int lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) {
            out.clear();
            return false;
        }
        out.push_back(static_cast<BYTE>((hi << 4) | lo));
    }
    return true;
}

bool CtEqualStr(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

bool IsValidLicenseKeyChar(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '2' && c <= '9');
}

bool IsValidLicenseKeyFormat(const std::string& key) {
    if (key.size() != 19) return false;
    if (key[0] != 'C' || key[1] != 'R' || key[2] != '1' || key[3] != 'M' || key[4] != '-') return false;
    if (key[9] != '-' || key[14] != '-') return false;
    for (size_t i = 5; i < 19; ++i) {
        if (i == 9 || i == 14) continue;
        if (!IsValidLicenseKeyChar(key[i])) return false;
    }
    return true;
}

std::string NormalizeLicenseKeyPaste(const std::string& raw) {
    std::string norm;
    norm.reserve(raw.size());
    for (size_t i = 0; i < raw.size();) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        // Strip UTF-8 BOM (EF BB BF) and bidi/zero-width marks (U+200B..U+200F, U+202A..U+202E, U+2066..U+2069)
        // while keeping ASCII spacing/punctuation intact so surrounding-text extraction works cleanly too.
        if (i + 2 < raw.size() && c == 0xEF && static_cast<unsigned char>(raw[i + 1]) == 0xBB &&
            static_cast<unsigned char>(raw[i + 2]) == 0xBF) {
            i += 3;
            continue;
        }
        if (i + 2 < raw.size() && c == 0xE2 && static_cast<unsigned char>(raw[i + 1]) == 0x80 &&
            ((static_cast<unsigned char>(raw[i + 2]) >= 0x8B && static_cast<unsigned char>(raw[i + 2]) <= 0x8F) ||
             (static_cast<unsigned char>(raw[i + 2]) >= 0xAA && static_cast<unsigned char>(raw[i + 2]) <= 0xAE))) {
            i += 3;
            continue;
        }
        if (i + 2 < raw.size() && c == 0xE2 && static_cast<unsigned char>(raw[i + 1]) == 0x81 &&
            static_cast<unsigned char>(raw[i + 2]) >= 0xA6 && static_cast<unsigned char>(raw[i + 2]) <= 0xA9) {
            i += 3;
            continue;
        }
        if (i + 1 < raw.size() && c == 0xC2 && static_cast<unsigned char>(raw[i + 1]) == 0xA0) {
            norm.push_back(' ');
            i += 2;
            continue;
        }
        if (i + 2 < raw.size() && c == 0xE2 && static_cast<unsigned char>(raw[i + 1]) == 0x80 &&
            (static_cast<unsigned char>(raw[i + 2]) >= 0x90 && static_cast<unsigned char>(raw[i + 2]) <= 0x95)) {
            norm.push_back('-');
            i += 3;
            continue;
        }
        if (i + 2 < raw.size() && c == 0xE2 && static_cast<unsigned char>(raw[i + 1]) == 0x88 &&
            static_cast<unsigned char>(raw[i + 2]) == 0x92) {
            norm.push_back('-');
            i += 3;
            continue;
        }
        norm.push_back(static_cast<char>(c));
        ++i;
    }

    std::string cleaned = ToUpperAscii(CleanKeyPaste(norm));
    if (IsValidLicenseKeyFormat(cleaned)) return cleaned;

    // Support dashless or space-separated copy-paste (e.g. "CR1M XXXX XXXX XXXX" -> "CR1M-XXXX-XXXX-XXXX")
    auto tryFormatCompact16 = [](const std::string& compact) -> std::string {
        if (compact.size() == 16 && compact.rfind("CR1M", 0) == 0) {
            std::string formatted = "CR1M-" + compact.substr(4, 4) + "-" +
                                    compact.substr(8, 4) + "-" + compact.substr(12, 4);
            if (IsValidLicenseKeyFormat(formatted)) return formatted;
        }
        return "";
    };
    if (std::string fmt = tryFormatCompact16(cleaned); !fmt.empty()) return fmt;

    std::string upperRaw = ToUpperAscii(norm);
    for (size_t pos = 0; pos + 19 <= upperRaw.size(); ++pos) {
        if (upperRaw[pos] == 'C' && upperRaw[pos + 1] == 'R' &&
            upperRaw[pos + 2] == '1' && upperRaw[pos + 3] == 'M' &&
            (upperRaw[pos + 4] == '-' || upperRaw[pos + 4] == ' ')) {
            std::string cand = upperRaw.substr(pos, 19);
            if (cand[4] == ' ') cand[4] = '-';
            if (cand[9] == ' ') cand[9] = '-';
            if (cand[14] == ' ') cand[14] = '-';
            if (IsValidLicenseKeyFormat(cand)) return cand;
        }
    }
    // Extract CR1M + 12 valid alphanumeric characters ignoring spaces/dashes within surrounding text
    for (size_t pos = 0; pos + 16 <= upperRaw.size(); ++pos) {
        if (upperRaw[pos] == 'C' && upperRaw[pos + 1] == 'R' &&
            upperRaw[pos + 2] == '1' && upperRaw[pos + 3] == 'M') {
            std::string compact = "CR1M";
            for (size_t j = pos + 4; j < upperRaw.size() && compact.size() < 16 && (j - pos) < 32; ++j) {
                char ch = upperRaw[j];
                if (ch == '-' || ch == ' ' || ch == '\t' || ch == '_') continue;
                if (IsValidLicenseKeyChar(ch)) compact.push_back(ch);
                else break;
            }
            if (std::string fmt = tryFormatCompact16(compact); !fmt.empty()) return fmt;
        }
    }
    return cleaned;
}

std::string MaskLicenseKeyForDisplay(const std::string& key) {
    if (key.size() == 19) {
        return key.substr(0, 10) + "****" + key.substr(14);
    }
    return "CR1M-****";
}

bool JsonFindValueStart(const std::string& json, const std::string& key, size_t& outPos) {
    const size_t n = json.size();
    size_t i = 0;
    while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n')) ++i;
    if (i >= n || json[i] != '{') return false;
    ++i;
    while (i < n) {
        while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n' || json[i] == ',')) ++i;
        if (i >= n || json[i] == '}') return false;
        if (json[i] != '"') return false;
        size_t keyStart = i + 1;
        size_t j = keyStart;
        while (j < n) {
            if (json[j] == '\\' && j + 1 < n) { j += 2; continue; }
            if (json[j] == '"') break;
            ++j;
        }
        if (j >= n) return false;
        std::string foundKey = json.substr(keyStart, j - keyStart);
        i = j + 1;
        while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n')) ++i;
        if (i >= n || json[i] != ':') return false;
        ++i;
        while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n')) ++i;
        if (i >= n) return false;
        if (foundKey == key) {
            outPos = i;
            return true;
        }
        if (json[i] == '"') {
            ++i;
            while (i < n) {
                if (json[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (json[i] == '"') { ++i; break; }
                ++i;
            }
        } else if (json[i] == '{' || json[i] == '[') {
            int depth = 0;
            bool inS = false;
            while (i < n) {
                char c = json[i++];
                if (inS) {
                    if (c == '\\' && i < n) { ++i; continue; }
                    if (c == '"') inS = false;
                } else {
                    if (c == '"') inS = true;
                    else if (c == '{' || c == '[') ++depth;
                    else if (c == '}' || c == ']') { if (--depth == 0) break; }
                }
            }
        } else {
            while (i < n && json[i] != ',' && json[i] != '}') ++i;
        }
    }
    return false;
}

bool JsonExtractStringField(const std::string& json, const std::string& key, std::string& outVal) {
    outVal.clear();
    size_t pos = 0;
    if (!JsonFindValueStart(json, key, pos)) return false;
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') return true;
        if (c == '\\' && pos < json.size()) {
            char esc = json[pos++];
            if (esc == '"' || esc == '\\' || esc == '/') outVal.push_back(esc);
            else if (esc == 'n') outVal.push_back('\n');
            else if (esc == 'r') outVal.push_back('\r');
            else if (esc == 't') outVal.push_back('\t');
            else outVal.push_back(esc);
        } else {
            outVal.push_back(c);
        }
    }
    outVal.clear();
    return false;
}

bool JsonExtractBoolField(const std::string& json, const std::string& key, bool& outVal) {
    outVal = false;
    size_t pos = 0;
    if (!JsonFindValueStart(json, key, pos)) return false;
    auto isTerm = [&](size_t idx) -> bool {
        if (idx >= json.size()) return true;
        char c = json[idx];
        return c == ',' || c == '}' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    if (pos + 4 <= json.size() && json.compare(pos, 4, "true") == 0 && isTerm(pos + 4)) {
        outVal = true;
        return true;
    }
    if (pos + 5 <= json.size() && json.compare(pos, 5, "false") == 0 && isTerm(pos + 5)) {
        outVal = false;
        return true;
    }
    return false;
}

bool JsonExtractUint64Field(const std::string& json, const std::string& key, uint64_t& outVal) {
    outVal = 0;
    size_t pos = 0;
    if (!JsonFindValueStart(json, key, pos)) return false;
    if (pos >= json.size() || json[pos] < '0' || json[pos] > '9') return false;
    uint64_t v = 0;
    size_t i = pos;
    while (i < json.size() && json[i] >= '0' && json[i] <= '9') {
        uint64_t d = static_cast<uint64_t>(json[i] - '0');
        if (v > (UINT64_MAX - d) / 10ULL) return false;
        v = v * 10ULL + d;
        ++i;
    }
    if (i < json.size()) {
        char c = json[i];
        if (c != ',' && c != '}' && c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
    }
    outVal = v;
    return true;
}

void AcquireHighResTimerPeriod() {
    bool expected = false;
    if (gHighResTimerActive.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        timeBeginPeriod(1);
    }
}

void ReleaseHighResTimerPeriod() {
    bool expected = true;
    if (gHighResTimerActive.compare_exchange_strong(expected, false, std::memory_order_acq_rel)) {
        timeEndPeriod(1);
    }
}

bool RelaunchSelfWithArgs(const std::wstring& args, bool withConsole) {
    wchar_t exePath[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(NULL, exePath, static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0])));
    if (n == 0 || n >= static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0]))) {
        return false;
    }
    std::wstring curExe(exePath, n);
    size_t slash = curExe.find_last_of(L"\\/");
    std::wstring curDir = (slash != std::wstring::npos) ? curExe.substr(0, slash) : L".";

    std::wstring cmdLine = L"\"" + curExe + L"\"";
    if (!args.empty()) {
        cmdLine += L" ";
        cmdLine += args;
    }
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD flags = withConsole ? CREATE_NEW_CONSOLE : 0u;
    if (CreateProcessW(curExe.c_str(), cmdBuf.data(), NULL, NULL, FALSE,
                       flags, NULL, curDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    HINSTANCE r = ShellExecuteW(NULL, L"open", curExe.c_str(),
                                args.empty() ? NULL : args.c_str(), curDir.c_str(), SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(r) > 32;
}

bool RelaunchSelfForTrialEnded(const std::string& cliLang,
                               const std::string& trialStore,
                               bool preserveCli) {
    std::wstring args = preserveCli ? L"--cli --trial-ended" : L"--trial-ended";
    if (cliLang == "EN") args += L" --lang=en";
    else if (cliLang == "RU") args += L" --lang=ru";
    if (trialStore == "MSSTORE") args += L" --trial-store=MSSTORE";
    else if (trialStore == "STEAM") args += L" --trial-store=STEAM";
    else if (trialStore == "WGC") args += L" --trial-store=WGC";
    return RelaunchSelfWithArgs(args, preserveCli);
}

} // namespace cr1m
