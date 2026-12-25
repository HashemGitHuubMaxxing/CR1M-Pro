// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/auth.hpp"
#include "cr1m/clients.hpp"
#include "cr1m/config.hpp"
#include "cr1m/i18n.hpp"
#include "cr1m/trial.hpp"
#include "cr1m/util.hpp"
#include <shellapi.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>

namespace cr1m {

namespace {

std::string GetRevocationCertPath(const std::string& licDir) {
    return licDir + "\\revoked.cert";
}

void SaveRevocationTombstone(const std::string& licDir, const std::string& certStr) {
    if (certStr.empty()) return;
    if (!licDir.empty()) {
        SaveLicenseKeyAtomic(licDir, GetRevocationCertPath(licDir), certStr);
    }
    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\CR1MPro", 0, NULL, 0, KEY_SET_VALUE, NULL, &hk, NULL) == ERROR_SUCCESS) {
        std::wstring wVal = Utf8ToWide(certStr);
        RegSetValueExW(hk, L"RevocationCert", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(wVal.c_str()),
                       static_cast<DWORD>((wVal.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hk);
    }
}

void ClearRevocationTombstone(const std::string& licDir) {
    if (!licDir.empty()) {
        DeleteFileW(Utf8ToWide(GetRevocationCertPath(licDir)).c_str());
    }
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\CR1MPro", 0, KEY_SET_VALUE, &hk) == ERROR_SUCCESS) {
        RegDeleteValueW(hk, L"RevocationCert");
        RegCloseKey(hk);
    }
}

bool ParseAndVerifySignedStatusCert(const std::string& certText,
                                    const std::string& expectedKey,
                                    const std::string& expectedHwidHash,
                                    const std::string& expectedNonce,
                                    std::string& outVerdict,
                                    std::string& outCheckedAt) {
    outVerdict.clear();
    outCheckedAt.clear();
    std::string clean = StripWhitespace(certText);
    if (clean.size() < 620 || clean.size() > 2400) return false;

    std::string parts[7];
    size_t start = 0;
    for (int p = 0; p < 7; ++p) {
        size_t sep = clean.find('|', start);
        if (p < 6) {
            if (sep == std::string::npos) return false;
            parts[p] = clean.substr(start, sep - start);
            start = sep + 1;
        } else {
            if (sep != std::string::npos) return false;
            parts[p] = clean.substr(start);
        }
    }

    if (!CtEqualStr(parts[0], "CR1M-STATUS-V1")) return false;
    if (!CtEqualStr(parts[1], expectedKey)) return false;
    if (!CtEqualStr(parts[2], expectedHwidHash)) return false;

    const std::string& verdict   = parts[3];
    const std::string& nonce     = parts[4];
    const std::string& checkedAt = parts[5];
    const std::string& sigHex    = parts[6];

    if (verdict != "active" && verdict != "revoked" && verdict != "hwid_mismatch") return false;
    if (nonce.size() < 16 || nonce.size() > 64) return false;
    if (!expectedNonce.empty() && !CtEqualStr(nonce, expectedNonce)) return false;
    if (checkedAt.size() < 10 || checkedAt.size() > 64) return false;
    if (sigHex.size() != 512) return false;

    std::string canonical = parts[0] + "|" + parts[1] + "|" + parts[2] + "|" +
                            verdict + "|" + nonce + "|" + checkedAt;
    bool sigOk = VerifyRsaSha256WithEmbeddedPub(canonical, sigHex, nullptr);
    WipeStr(canonical);
    if (!sigOk) return false;

    outVerdict = verdict;
    outCheckedAt = checkedAt;
    return true;
}

bool LoadValidLocalTombstone(const std::string& licDir,
                             const std::string& licenseKey,
                             const std::string& localHwidHash,
                             const std::string& receiptIssuedAt,
                             std::string& outVerdict,
                             std::string& outCheckedAt) {
    outVerdict.clear();
    outCheckedAt.clear();

    std::vector<std::string> candidates;
    if (!licDir.empty()) {
        std::string fileCert;
        if (ReadFileUtf8W(Utf8ToWide(GetRevocationCertPath(licDir)), fileCert) && !fileCert.empty()) {
            candidates.push_back(fileCert);
        }
    }

    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\CR1MPro", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        DWORD ty = 0, cb = 0;
        if (RegQueryValueExW(hk, L"RevocationCert", NULL, &ty, NULL, &cb) == ERROR_SUCCESS &&
            ty == REG_SZ && cb > sizeof(wchar_t) && cb <= 8192) {
            std::wstring wBuf(cb / sizeof(wchar_t), L'\0');
            if (RegQueryValueExW(hk, L"RevocationCert", NULL, &ty, reinterpret_cast<LPBYTE>(wBuf.data()), &cb) == ERROR_SUCCESS) {
                while (!wBuf.empty() && wBuf.back() == L'\0') wBuf.pop_back();
                if (!wBuf.empty()) candidates.push_back(WideToUtf8(wBuf));
            }
        }
        RegCloseKey(hk);
    }

    bool found = false;
    for (const auto& c : candidates) {
        std::string v, ts;
        if (ParseAndVerifySignedStatusCert(c, licenseKey, localHwidHash, "", v, ts)) {
            if ((v == "revoked" || v == "hwid_mismatch") && ts >= receiptIssuedAt) {
                if (!found || ts > outCheckedAt) {
                    outVerdict = v;
                    outCheckedAt = ts;
                    found = true;
                }
            }
        }
    }
    return found;
}

bool LoadAnyLocalRevocationTombstone(const std::string& licDir,
                                     const HwidBundle& hb,
                                     std::string& outKey,
                                     std::string& outVerdict) {
    outKey.clear();
    outVerdict.clear();

    std::string coreHash;
    ComputeCoreHwidHash(hb, coreHash);
    std::vector<std::string> legacyHashes;
    ComputeLegacyHwidHashes(hb, legacyHashes);

    std::vector<std::string> candidates;
    if (!licDir.empty()) {
        std::string fileCert;
        if (ReadFileUtf8W(Utf8ToWide(GetRevocationCertPath(licDir)), fileCert) && !fileCert.empty()) {
            candidates.push_back(fileCert);
        }
    }
    std::string regCert;
    if (ReadRegCr1mStringW(L"RevocationCert", regCert) && !regCert.empty()) {
        candidates.push_back(regCert);
    }

    std::string bestTs;
    bool found = false;
    for (const auto& c : candidates) {
        std::string clean = StripWhitespace(c);
        if (clean.size() < 620 || clean.size() > 2400) continue;
        size_t s1 = clean.find('|');
        if (s1 == std::string::npos) continue;
        size_t s2 = clean.find('|', s1 + 1);
        if (s2 == std::string::npos) continue;
        size_t s3 = clean.find('|', s2 + 1);
        if (s3 == std::string::npos) continue;

        std::string proto = clean.substr(0, s1);
        std::string candKey = clean.substr(s1 + 1, s2 - s1 - 1);
        std::string candHash = clean.substr(s2 + 1, s3 - s2 - 1);
        if (!CtEqualStr(proto, "CR1M-STATUS-V1") || !IsValidLicenseKeyFormat(candKey)) continue;

        bool hashMatches = (!coreHash.empty() && CtEqualStr(candHash, coreHash));
        if (!hashMatches) {
            for (const auto& lh : legacyHashes) {
                if (CtEqualStr(candHash, lh)) { hashMatches = true; break; }
            }
        }
        if (!hashMatches) continue;

        std::string v, ts;
        if (ParseAndVerifySignedStatusCert(clean, candKey, candHash, "", v, ts) &&
            (v == "revoked" || v == "hwid_mismatch")) {
            if (!found || ts > bestTs) {
                outKey = candKey;
                outVerdict = v;
                bestTs = ts;
                found = true;
            }
        }
    }
    WipeStr(coreHash);
    for (auto& lh : legacyHashes) WipeStr(lh);
    return found;
}

void PrintRevocationBlockMessage(const std::string& verdict) {
    SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
    if (verdict == "hwid_mismatch") {
        ConPrint(TR("\n  [X] This license key has been transferred to another PC.\n"
                    "      If you believe this is a mistake, contact support@cr1m.net.\n\n",
                    "\n  [X] \xD0\xAD\xD1\x82\xD0\xBE\xD1\x82 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xB1\xD1\x8B\xD0\xBB \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xBD\xD0\xB5\xD1\x81\xD1\x91\xD0\xBD \xD0\xBD\xD0\xB0 \xD0\xB4\xD1\x80\xD1\x83\xD0\xB3\xD0\xBE\xD0\xB9 \xD0\x9F\xD0\x9A.\n"
                    "      \xD0\x95\xD1\x81\xD0\xBB\xD0\xB8 \xD1\x8D\xD1\x82\xD0\xBE \xD0\xBE\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0, \xD0\xBD\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x88\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 support@cr1m.net.\n\n"));
    } else {
        ConPrint(TR("\n  [X] This license key has been revoked or invalidated.\n"
                    "      If you believe this is a mistake, contact support@cr1m.net.\n\n",
                    "\n  [X] \xD0\xAD\xD1\x82\xD0\xBE\xD1\x82 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xB1\xD1\x8B\xD0\xBB \xD0\xBE\xD1\x82\xD0\xBE\xD0\xB7\xD0\xB2\xD0\xB0\xD0\xBD \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB0\xD0\xBD\xD0\xBD\xD1\x83\xD0\xBB\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD.\n"
                    "      \xD0\x95\xD1\x81\xD0\xBB\xD0\xB8 \xD1\x8D\xD1\x82\xD0\xBE \xD0\xBE\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0, \xD0\xBD\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x88\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 support@cr1m.net.\n\n"));
    }
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

bool ExtractJsonObjectSubstr(const std::string& json, const std::string& key, std::string& outObj) {
    outObj.clear();
    size_t pos = 0;
    if (!JsonFindValueStart(json, key, pos)) return false;
    if (pos >= json.size() || json[pos] != '{') return false;
    size_t start = pos;
    int depth = 0;
    bool inStr = false;
    for (size_t i = pos; i < json.size(); ++i) {
        char c = json[i];
        if (inStr) {
            if (c == '\\' && i + 1 < json.size()) { ++i; continue; }
            if (c == '"') inStr = false;
        } else {
            if (c == '"') inStr = true;
            else if (c == '{') ++depth;
            else if (c == '}') {
                if (--depth == 0) {
                    outObj = json.substr(start, i - start + 1);
                    return true;
                }
            }
        }
    }
    return false;
}

std::string BuildJsonStringArray(const std::vector<std::string>& items) {
    std::string out = "[";
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) out += ",";
        out += "\"" + JsonEscape(items[i]) + "\"";
    }
    out += "]";
    return out;
}

std::optional<AuthProof> TryLoadOrActivateReceiptText(const HwidBundle& hb,
                                                      const std::string& rawText,
                                                      const std::string& sourceFilePath,
                                                      const std::string& licDir,
                                                      const std::string& cachedLicPath,
                                                      bool nonInteractive,
                                                      std::string& outLicenseKey,
                                                      bool& outRevoked,
                                                      std::string& outMismatchKey,
                                                      std::string* outPendingSpooferKey = nullptr,
                                                      bool* outSavedAny = nullptr) {
    outRevoked = false;
    outLicenseKey.clear();
    std::string raw = Trim(rawText);
    if (raw.empty()) return std::nullopt;

    if (raw.rfind("CR1M-V2|", 0) == 0) {
        std::string receiptIssuedAt;
        ReceiptVerifyStatus vStatus = ReceiptVerifyStatus::Invalid;
        auto proof = VerifySignedReceiptEx(hb, raw, outLicenseKey, &receiptIssuedAt, vStatus);
        if (vStatus == ReceiptVerifyStatus::ValidSigHwidMismatch) {
            if (outMismatchKey.empty() && IsValidLicenseKeyFormat(outLicenseKey)) {
                outMismatchKey = outLicenseKey;
            }
            outLicenseKey.clear();
            return std::nullopt;
        }
        if (!proof) return std::nullopt;

        bool upgraded = false;
        bool needUpgrade = (vStatus == ReceiptVerifyStatus::MatchedLegacy);
        if (!CheckLicenseRevocationFailOpen(hb, outLicenseKey, receiptIssuedAt, licDir,
                                            cachedLicPath, sourceFilePath, &upgraded, needUpgrade)) {
            outRevoked = true;
            outLicenseKey.clear();
            proof->revoke();
            return std::nullopt;
        }
        if (!upgraded) {
            SaveLicenseReceiptAllSlots(StripWhitespace(raw));
        }
        return proof;
    }

    if (!sourceFilePath.empty()) {
        std::string normKey = NormalizeLicenseKeyPaste(raw);
        if (IsValidLicenseKeyFormat(normKey)) {
            if (outPendingSpooferKey && hb.spoof.hasPurchaseWarning()) {
                *outPendingSpooferKey = normKey;
                return std::nullopt;
            }
            if (!ConfirmSpooferBeforeBind(hb, nonInteractive)) return std::nullopt;
            ConPrint(TR("  [+] Found license.key — activating online...\n",
                        "  [+] \xD0\x9D\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB5\xD0\xBD license.key \xE2\x80\x94 \xD0\xB2\xD1\x8B\xD0\xBF\xD0\xBE\xD0\xBB\xD0\xBD\xD1\x8F\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F \xD0\xBE\xD0\xBD\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD-\xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F...\n"));
            std::optional<AuthProof> proof;
            ActivateStatus st = ActivateLicenseKeyOnline(hb, normKey, licDir, cachedLicPath, outLicenseKey, proof, outSavedAny);
            if (st == ActivateStatus::Ok && proof) {
                SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                ConPrint(TR("  [OK] License activated and bound to this PC!\n\n",
                            "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBA \xD1\x8D\xD1\x82\xD0\xBE\xD0\xBC\xD1\x83 \xD0\x9F\xD0\x9A!\n\n"));
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                return proof;
            }
            PrintActivationError(st);
            if (st == ActivateStatus::Revoked) outRevoked = true;
        }
    }
    return std::nullopt;
}

std::optional<AuthProof> TryLoadOrActivateKeyFile(const HwidBundle& hb,
                                                  const std::string& filePath,
                                                  const std::string& licDir,
                                                  const std::string& cachedLicPath,
                                                  bool nonInteractive,
                                                  std::string& outLicenseKey,
                                                  bool& outRevoked,
                                                  std::string& outMismatchKey,
                                                  std::string* outPendingSpooferKey = nullptr,
                                                  bool* outSavedAny = nullptr) {
    outRevoked = false;
    outLicenseKey.clear();
    if (filePath.empty()) return std::nullopt;
    std::string text;
    if (!ReadFileUtf8W(Utf8ToWide(filePath), text)) return std::nullopt;
    return TryLoadOrActivateReceiptText(hb, text, filePath, licDir, cachedLicPath,
                                        nonInteractive, outLicenseKey, outRevoked, outMismatchKey,
                                        outPendingSpooferKey, outSavedAny);
}

} // namespace

bool ComputeSha256(BCRYPT_ALG_HANDLE hShaAlg, const void* data, size_t len, BYTE* outHash) {
    BCRYPT_HASH_HANDLE hHash = NULL;
    if (!BCRYPT_SUCCESS(BCryptCreateHash(hShaAlg, &hHash, NULL, 0, NULL, 0, 0))) return false;
    bool ok = BCRYPT_SUCCESS(BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<void*>(data)),
                                            static_cast<ULONG>(len), 0)) &&
              BCRYPT_SUCCESS(BCryptFinishHash(hHash, outHash, 32, 0));
    BCryptDestroyHash(hHash);
    return ok;
}

bool ComputeSha256Bytes(const void* data, size_t len, BYTE outHash[32]) {
    BCRYPT_ALG_HANDLE hShaAlg = NULL;
    bool ok = false;
    if (BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hShaAlg, BCRYPT_SHA256_ALGORITHM, NULL, 0))) {
        ok = ComputeSha256(hShaAlg, data, len, outHash);
        BCryptCloseAlgorithmProvider(hShaAlg, 0);
    }
    return ok;
}

bool ComputeCoreHwidHash(const HwidBundle& hb, std::string& outLowerHex) {
    outLowerHex.clear();
    const std::string& src = (hb.coreId.size() >= 8) ? hb.coreId : hb.physTrialId;
    if (src.size() < 8) return false;
    BYTE digest[32]{};
    if (!ComputeSha256Bytes(src.data(), src.size(), digest)) return false;
    outLowerHex = BytesToLowerHex(digest, sizeof(digest));
    SecureZeroMemory(digest, sizeof(digest));
    return outLowerHex.size() == 64;
}

bool ComputeLocalSiliconHwidHash(const HwidBundle& hb, std::string& outLowerHex) {
    return ComputeCoreHwidHash(hb, outLowerHex);
}

void ComputeLegacyHwidHashes(const HwidBundle& hb, std::vector<std::string>& outLowerHexList) {
    outLowerHexList.clear();
    std::string coreHash;
    ComputeCoreHwidHash(hb, coreHash);

    auto addRaw = [&](const std::string& rawId) {
        if (rawId.size() < 8 || outLowerHexList.size() >= 4) return;
        BYTE digest[32]{};
        if (!ComputeSha256Bytes(rawId.data(), rawId.size(), digest)) return;
        std::string hex = BytesToLowerHex(digest, sizeof(digest));
        SecureZeroMemory(digest, sizeof(digest));
        if (hex.size() != 64) return;
        if (!coreHash.empty() && CtEqualStr(hex, coreHash)) return;
        if (std::find(outLowerHexList.begin(), outLowerHexList.end(), hex) == outLowerHexList.end()) {
            outLowerHexList.push_back(std::move(hex));
        }
    };

    for (const auto& cand : hb.legacyCandidateIds) {
        addRaw(cand);
    }
    addRaw(hb.physTrialId);
    WipeStr(coreHash);
}

PersistentHttpsClient::~PersistentHttpsClient() {
    close();
}

void PersistentHttpsClient::close() {
    if (hConn_) {
        WinHttpCloseHandle(static_cast<HINTERNET>(hConn_));
        hConn_ = nullptr;
    }
    if (hSess_) {
        WinHttpCloseHandle(static_cast<HINTERNET>(hSess_));
        hSess_ = nullptr;
    }
    connectedHost_.clear();
}

bool PersistentHttpsClient::ensureConnected(const std::wstring& host, DWORD connectMs, DWORD rwMs) {
    if (hSess_ && hConn_ && connectedHost_ == host) {
        WinHttpSetTimeouts(static_cast<HINTERNET>(hSess_),
                           static_cast<int>(connectMs), static_cast<int>(connectMs),
                           static_cast<int>(rwMs), static_cast<int>(rwMs));
        return true;
    }
    close();
    HINTERNET hs = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hs) {
        hs = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hs) {
        hs = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_NO_PROXY,
                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hs) return false;

    WinHttpSetTimeouts(hs, static_cast<int>(connectMs), static_cast<int>(connectMs),
                       static_cast<int>(rwMs), static_cast<int>(rwMs));
    HINTERNET hc = WinHttpConnect(hs, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hc) {
        WinHttpCloseHandle(hs);
        return false;
    }
    hSess_ = hs;
    hConn_ = hc;
    connectedHost_ = host;
    return true;
}

bool PersistentHttpsClient::postJson(const std::wstring& host, const std::wstring& path,
                                     const std::string& jsonBody, DWORD connectMs, DWORD rwMs,
                                     DWORD& outHttpCode, std::string& outRespBody) {
    outHttpCode = 0;
    outRespBody.clear();

    for (int attempt = 0; attempt < 2; ++attempt) {
        bool wasWarm = (hSess_ != nullptr && hConn_ != nullptr && connectedHost_ == host);
        if (!ensureConnected(host, connectMs, rwMs)) return false;

        bool ok = false;
        HINTERNET hReq = WinHttpOpenRequest(static_cast<HINTERNET>(hConn_), L"POST", path.c_str(),
                                            NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq) {
            std::wstring hdrs = L"Content-Type: application/json\r\nAccept: application/json\r\n";
            BOOL sent = WinHttpSendRequest(hReq, hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                           const_cast<char*>(jsonBody.data()), static_cast<DWORD>(jsonBody.size()),
                                           static_cast<DWORD>(jsonBody.size()), 0);
            if (sent && WinHttpReceiveResponse(hReq, NULL)) {
                DWORD code = 0, codeLen = sizeof(code);
                if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        NULL, &code, &codeLen, NULL)) {
                    outHttpCode = code;
                    bool readOk = true;
                    while (outRespBody.size() < 65536) {
                        DWORD avail = 0;
                        if (!WinHttpQueryDataAvailable(hReq, &avail)) { readOk = false; break; }
                        if (avail == 0) break;
                        size_t room = 65536 - outRespBody.size();
                        DWORD want = (avail > room) ? static_cast<DWORD>(room) : avail;
                        size_t prev = outRespBody.size();
                        outRespBody.resize(prev + want);
                        DWORD got = 0;
                        if (!WinHttpReadData(hReq, &outRespBody[prev], want, &got)) {
                            outRespBody.resize(prev);
                            readOk = false;
                            break;
                        }
                        outRespBody.resize(prev + got);
                        if (got == 0) break;
                    }
                    ok = readOk;
                    if (!readOk) {
                        outRespBody.clear();
                        outHttpCode = 0;
                    }
                }
            }
            WinHttpCloseHandle(hReq);
        }
        if (ok) return true;
        close();
        if (!wasWarm) break;
    }
    return false;
}

bool SaveLicenseReceiptAllSlots(const std::string& receipt) {
    std::string clean = StripWhitespace(receipt);
    if (clean.empty()) return false;
    bool anyOk = false;

    auto syncFileSlot = [&](const std::string& dir) {
        if (dir.empty()) return;
        std::string path = dir + "\\license.key";
        std::string cur;
        if (ReadFileUtf8W(Utf8ToWide(path), cur) && StripWhitespace(cur) == clean) {
            anyOk = true;
            return;
        }
        if (SaveLicenseKeyAtomic(dir, path, clean)) anyOk = true;
    };

    std::string appDir = GetAppDataBaseDir();
    syncFileSlot(appDir);

    std::string localDir = GetLocalAppDataBaseDir();
    if (!localDir.empty() && localDir != appDir) {
        syncFileSlot(localDir);
    }

    std::string curReg;
    if (ReadRegCr1mStringW(L"LicenseReceipt", curReg) && StripWhitespace(curReg) == clean) {
        anyOk = true;
    } else if (WriteRegCr1mStringW(L"LicenseReceipt", clean)) {
        anyOk = true;
    }

    std::string progDir = GetProgramDataBaseDir();
    if (!progDir.empty() && progDir != appDir && progDir != localDir) {
        syncFileSlot(progDir);
    }
    return anyOk;
}

void DeleteLicenseReceiptAllSlots(const std::string& extraSourcePath) {
    auto rmFile = [](const std::string& path) {
        if (path.empty()) return;
        std::wstring wp = Utf8ToWide(path);
        SetFileAttributesW(wp.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(wp.c_str());
    };
    std::string appDir = GetAppDataBaseDir();
    if (!appDir.empty()) rmFile(appDir + "\\license.key");
    std::string localDir = GetLocalAppDataBaseDir();
    if (!localDir.empty()) rmFile(localDir + "\\license.key");
    std::string progDir = GetProgramDataBaseDir();
    if (!progDir.empty()) rmFile(progDir + "\\license.key");
    if (!extraSourcePath.empty()) rmFile(extraSourcePath);
    DeleteRegCr1mValueW(L"LicenseReceipt");
}

bool HttpsPostJson(const std::wstring& host, const std::wstring& path,
                   const std::string& jsonBody, DWORD connectMs, DWORD rwMs,
                   DWORD& outHttpCode, std::string& outRespBody) {
    outHttpCode = 0;
    outRespBody.clear();

    HINTERNET hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSess) {
        hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSess) {
        hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_NO_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSess) return false;

    WinHttpSetTimeouts(hSess, static_cast<int>(connectMs), static_cast<int>(connectMs),
                       static_cast<int>(rwMs), static_cast<int>(rwMs));

    bool ok = false;
    HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConn) {
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"POST", path.c_str(), NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq) {
            std::wstring hdrs = L"Content-Type: application/json\r\nAccept: application/json\r\n";
            BOOL sent = WinHttpSendRequest(hReq, hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                           const_cast<char*>(jsonBody.data()), static_cast<DWORD>(jsonBody.size()),
                                           static_cast<DWORD>(jsonBody.size()), 0);
            if (sent && WinHttpReceiveResponse(hReq, NULL)) {
                DWORD code = 0, codeLen = sizeof(code);
                if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        NULL, &code, &codeLen, NULL)) {
                    outHttpCode = code;
                    bool readOk = true;
                    while (outRespBody.size() < 65536) {
                        DWORD avail = 0;
                        if (!WinHttpQueryDataAvailable(hReq, &avail)) { readOk = false; break; }
                        if (avail == 0) break;
                        size_t room = 65536 - outRespBody.size();
                        DWORD want = (avail > room) ? static_cast<DWORD>(room) : avail;
                        size_t prev = outRespBody.size();
                        outRespBody.resize(prev + want);
                        DWORD got = 0;
                        if (!WinHttpReadData(hReq, &outRespBody[prev], want, &got)) {
                            outRespBody.resize(prev);
                            readOk = false;
                            break;
                        }
                        outRespBody.resize(prev + got);
                        if (got == 0) break;
                    }
                    ok = readOk;
                    if (!readOk) {
                        outRespBody.clear();
                        outHttpCode = 0;
                    }
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }
    WinHttpCloseHandle(hSess);
    return ok;
}

bool HttpsGetText(const std::wstring& host, const std::wstring& path,
                  DWORD connectMs, DWORD rwMs,
                  DWORD& outHttpCode, std::string& outRespBody) {
    outHttpCode = 0;
    outRespBody.clear();

    HINTERNET hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSess) {
        hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSess) {
        hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_NO_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSess) return false;

    WinHttpSetTimeouts(hSess, static_cast<int>(connectMs), static_cast<int>(connectMs),
                       static_cast<int>(rwMs), static_cast<int>(rwMs));

    bool ok = false;
    HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConn) {
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path.c_str(), NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq) {
            std::wstring hdrs = L"Accept: application/json\r\n";
            BOOL sent = WinHttpSendRequest(hReq, hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
            if (sent && WinHttpReceiveResponse(hReq, NULL)) {
                DWORD code = 0, codeLen = sizeof(code);
                if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        NULL, &code, &codeLen, NULL)) {
                    outHttpCode = code;
                    bool readOk = true;
                    while (outRespBody.size() < 16384) {
                        DWORD avail = 0;
                        if (!WinHttpQueryDataAvailable(hReq, &avail)) { readOk = false; break; }
                        if (avail == 0) break;
                        size_t room = 16384 - outRespBody.size();
                        DWORD want = (avail > room) ? static_cast<DWORD>(room) : avail;
                        size_t prev = outRespBody.size();
                        outRespBody.resize(prev + want);
                        DWORD got = 0;
                        if (!WinHttpReadData(hReq, &outRespBody[prev], want, &got)) {
                            outRespBody.resize(prev);
                            readOk = false;
                            break;
                        }
                        outRespBody.resize(prev + got);
                        if (got == 0) break;
                    }
                    ok = readOk;
                    if (!readOk) {
                        outRespBody.clear();
                        outHttpCode = 0;
                    }
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }
    WinHttpCloseHandle(hSess);
    return ok;
}

bool HttpsGetBytes(const std::wstring& host, const std::wstring& path,
                   DWORD connectMs, DWORD rwMs, size_t maxBytes,
                   DWORD& outHttpCode, std::vector<uint8_t>& outBody) {
    outHttpCode = 0;
    outBody.clear();

    HINTERNET hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSess) {
        hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSess) {
        hSess = WinHttpOpen(CR1M_USER_AGENT_W, WINHTTP_ACCESS_TYPE_NO_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSess) return false;

    WinHttpSetTimeouts(hSess, static_cast<int>(connectMs), static_cast<int>(connectMs),
                       static_cast<int>(rwMs), static_cast<int>(rwMs));

    bool ok = false;
    HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConn) {
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path.c_str(), NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq) {
            DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));
            BOOL sent = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
            if (sent && WinHttpReceiveResponse(hReq, NULL)) {
                DWORD code = 0, codeLen = sizeof(code);
                if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        NULL, &code, &codeLen, NULL)) {
                    outHttpCode = code;
                    bool readOk = true;
                    while (true) {
                        DWORD avail = 0;
                        if (!WinHttpQueryDataAvailable(hReq, &avail)) { readOk = false; break; }
                        if (avail == 0) break;
                        if (outBody.size() + avail > maxBytes) { readOk = false; break; }
                        size_t prev = outBody.size();
                        outBody.resize(prev + avail);
                        DWORD got = 0;
                        if (!WinHttpReadData(hReq, outBody.data() + prev, avail, &got)) {
                            readOk = false;
                            break;
                        }
                        outBody.resize(prev + got);
                        if (got == 0) break;
                    }
                    ok = readOk;
                    if (!readOk) {
                        outBody.clear();
                        outHttpCode = 0;
                    }
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }
    WinHttpCloseHandle(hSess);
    return ok;
}

namespace {

struct AsyncOtaState {
    HANDLE hThread = NULL;
    HANDLE hDoneEvent = NULL;
    std::atomic<bool> started{ false };
    DWORD httpCode = 0;
    std::string rawResp;
    bool consumed = false;
    bool hasVerified = false;
    SignedReleaseManifest verified{};
};

AsyncOtaState gOtaState;

DWORD WINAPI AsyncOtaWorkerProc(LPVOID) {
    DWORD code = 0;
    std::string resp;
    if (HttpsGetText(CR1M_API_HOST_W, L"/api/client/release", 800, 1200, code, resp)) {
        gOtaState.httpCode = code;
        gOtaState.rawResp = std::move(resp);
    }
    if (gOtaState.hDoneEvent) {
        SetEvent(gOtaState.hDoneEvent);
    }
    return 0;
}

std::wstring GetCurrentExePathW() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(NULL, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]))) return L"";
    return std::wstring(buf, n);
}

bool WriteBytesAtomicFileW(const std::wstring& path, const std::vector<uint8_t>& data) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return false;
    size_t writtenTotal = 0;
    bool ok = true;
    while (writtenTotal < data.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - writtenTotal, 65536u));
        DWORD bw = 0;
        if (!WriteFile(hf, data.data() + writtenTotal, chunk, &bw, NULL) || bw != chunk) {
            ok = false;
            break;
        }
        writtenTotal += bw;
    }
    if (ok) FlushFileBuffers(hf);
    CloseHandle(hf);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

} // namespace

bool CleanupOtaOldFileAtPathForTest(const std::wstring& exePath) {
    if (exePath.empty()) return false;
    std::wstring oldExe = exePath + L".old";
    if (GetFileAttributesW(oldExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (DeleteFileW(oldExe.c_str())) {
            return true;
        }
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND) return true;
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) break;
        Sleep(100);
    }
    return false;
}

void CleanupPreviousOtaBackup() {
    std::wstring curExe = GetCurrentExePathW();
    if (curExe.empty()) return;
    CleanupOtaOldFileAtPathForTest(curExe);
}

void StartAsyncOtaUpdateCheck() {
    bool expected = false;
    if (!gOtaState.started.compare_exchange_strong(expected, true)) return;
    gOtaState.hDoneEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!gOtaState.hDoneEvent) return;
    gOtaState.hThread = CreateThread(NULL, 0, AsyncOtaWorkerProc, NULL, 0, NULL);
    if (!gOtaState.hThread) {
        SetEvent(gOtaState.hDoneEvent);
    }
}

void ResetAsyncOtaUpdateCheck() {
    if (!gOtaState.started.load()) return;
    if (gOtaState.hDoneEvent && WaitForSingleObject(gOtaState.hDoneEvent, 0) != WAIT_OBJECT_0) {
        return; // still in flight
    }
    if (gOtaState.hThread) {
        WaitForSingleObject(gOtaState.hThread, 200);
        CloseHandle(gOtaState.hThread);
        gOtaState.hThread = NULL;
    }
    if (gOtaState.hDoneEvent) {
        CloseHandle(gOtaState.hDoneEvent);
        gOtaState.hDoneEvent = NULL;
    }
    gOtaState.httpCode = 0;
    gOtaState.rawResp.clear();
    gOtaState.consumed = false;
    gOtaState.hasVerified = false;
    gOtaState.verified = SignedReleaseManifest{};
    gOtaState.started.store(false);
}

bool TryConsumeVerifiedOtaUpdate(SignedReleaseManifest& outManifest, DWORD maxWaitMs) {
    outManifest = SignedReleaseManifest{};
    if (!gOtaState.started.load() || !gOtaState.hDoneEvent) return false;
    if (gOtaState.consumed) {
        if (gOtaState.hasVerified) {
            outManifest = gOtaState.verified;
            return true;
        }
        return false;
    }
    if (WaitForSingleObject(gOtaState.hDoneEvent, maxWaitMs) != WAIT_OBJECT_0) {
        return false;
    }
    if (gOtaState.hThread) {
        WaitForSingleObject(gOtaState.hThread, 100);
        CloseHandle(gOtaState.hThread);
        gOtaState.hThread = NULL;
    }
    gOtaState.consumed = true;
    if (gOtaState.httpCode == 200 && !gOtaState.rawResp.empty()) {
        bool apiOk = false;
        std::string proto, sigAlg, payload, sigHex;
        SignedReleaseManifest parsed{};
        if (JsonExtractBoolField(gOtaState.rawResp, "ok", apiOk) && apiOk &&
            JsonExtractStringField(gOtaState.rawResp, "protocol", proto) && proto == "CR1M-REL-V1" &&
            JsonExtractStringField(gOtaState.rawResp, "signatureAlg", sigAlg) && sigAlg == "rsa-sha256" &&
            JsonExtractStringField(gOtaState.rawResp, "payload", payload) &&
            JsonExtractStringField(gOtaState.rawResp, "signature", sigHex) &&
            VerifyRsaSha256WithEmbeddedPub(payload, sigHex, nullptr) &&
            ParseSignedReleaseManifestPayload(payload, parsed) &&
            CompareSemver(parsed.version, kModVersion) > 0) {
            parsed.sigHex = sigHex;
            gOtaState.verified = parsed;
            gOtaState.hasVerified = true;
            outManifest = parsed;
            return true;
        }
    }
    return false;
}

bool PerformVerifiedOtaUpdate(const SignedReleaseManifest& rel, bool launchWithConsole) {
    if (rel.version.empty() || rel.sha256.size() != 64 || rel.size < 100000ULL || rel.url.empty()) {
        return false;
    }
    std::wstring curExe = GetCurrentExePathW();
    if (curExe.empty()) return false;

    SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    ConPrint(TR("\n  [+] Downloading verified CR1M Pro Mod v", "\n  [+] \xD0\x97\xD0\xB0\xD0\xB3\xD1\x80\xD1\x83\xD0\xB7\xD0\xBA\xD0\xB0 CR1M Pro Mod v") +
             rel.version + TR(" from cr1m.net...\n", " \xD1\x81 cr1m.net...\n"));
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);

    DWORD httpCode = 0;
    std::vector<uint8_t> bin;
    bool got = HttpsGetBytes(CR1M_API_HOST_W, Utf8ToWide(rel.url), 3000, 12000,
                             static_cast<size_t>(rel.size) + 4096u, httpCode, bin);
    if (!got || httpCode != 200 || bin.size() != static_cast<size_t>(rel.size)) {
        DWORD lastErr = GetLastError();
        SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
        ConPrint(TR("  [X] OTA download failed (HTTP ", "  [X] \xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD0\xB7\xD0\xB0\xD0\xB3\xD1\x80\xD1\x83\xD0\xB7\xD0\xBA\xD0\xB8 (HTTP ") +
                 std::to_string(httpCode) + ", err " + std::to_string(lastErr) +
                 TR("). Download manually at https://cr1m.net/buy\n",
                    "). \xD0\xA1\xD0\xBA\xD0\xB0\xD1\x87\xD0\xB0\xD0\xB9\xD1\x82\xD0\xB5 \xD0\xB2\xD1\x80\xD1\x83\xD1\x87\xD0\xBD\xD1\x83\xD1\x8E: https://cr1m.net/buy\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        return false;
    }

    // Validate PE64 header and verify SHA 256 digest against the RSA signed manifest
    if (bin.size() < 0x200 || bin[0] != 'M' || bin[1] != 'Z') return false;
    uint32_t peOff = 0;
    memcpy(&peOff, bin.data() + 0x3C, 4);
    if (peOff + 26u > bin.size()) return false;
    uint32_t peSig = 0;
    uint16_t optMagic = 0;
    memcpy(&peSig, bin.data() + peOff, 4);
    memcpy(&optMagic, bin.data() + peOff + 24u, 2);
    if (peSig != 0x00004550u || optMagic != 0x020Bu) return false;

    BYTE digest[32]{};
    if (!ComputeSha256Bytes(bin.data(), bin.size(), digest)) return false;
    std::string actualHex = BytesToLowerHex(digest, sizeof(digest));
    SecureZeroMemory(digest, sizeof(digest));
    if (!CtEqualStr(actualHex, rel.sha256)) {
        SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
        ConPrint(TR("  [X] SHA 256 verification failed; update aborted safely.\n",
                    "  [X] \xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB8 SHA 256; \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xBE\xD1\x82\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xBE.\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        return false;
    }

    std::wstring newExe = curExe + L".new";
    std::wstring oldExe = curExe + L".old";
    if (!WriteBytesAtomicFileW(newExe, bin)) {
        SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
        ConPrint(TR("  [X] Cannot write update in this folder. Download manually at https://cr1m.net/buy\n",
                    "  [X] \xD0\x9D\xD0\xB5\xD1\x82 \xD0\xBF\xD1\x80\xD0\xB0\xD0\xB2 \xD0\xB7\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x81\xD0\xB8 \xD0\xB2 \xD1\x8D\xD1\x82\xD1\x83 \xD0\xBF\xD0\xB0\xD0\xBF\xD0\xBA\xD1\x83. \xD0\xA1\xD0\xBA\xD0\xB0\xD1\x87\xD0\xB0\xD0\xB9\xD1\x82\xD0\xB5: https://cr1m.net/buy\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        return false;
    }

    DeleteFileW(oldExe.c_str());
    if (!MoveFileExW(curExe.c_str(), oldExe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(newExe.c_str());
        return false;
    }
    if (!MoveFileExW(newExe.c_str(), curExe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        MoveFileExW(oldExe.c_str(), curExe.c_str(), MOVEFILE_REPLACE_EXISTING);
        DeleteFileW(newExe.c_str());
        return false;
    }

    SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
    ConPrint(TR("  [OK] Updated cleanly to CR1M Pro Mod v", "  [OK] \xD0\x9E\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xBE \xD0\xB4\xD0\xBE CR1M Pro Mod v") +
             rel.version + TR("! Launching new version...\n", "! \xD0\x97\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD0\xBA \xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB9 \xD0\xB2\xD0\xB5\xD1\x80\xD1\x81\xD0\xB8\xD0\xB8...\n"));
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);

    std::wstring curDir = curExe.substr(0, curExe.find_last_of(L"\\/"));
    std::wstring filteredArgs;
    if (launchWithConsole) {
        if (const wchar_t* rawCmd = GetCommandLineW()) {
            const wchar_t* p = rawCmd;
            while (*p == L' ' || *p == L'\t') ++p;
            if (*p == L'"') {
                ++p;
                while (*p && *p != L'"') ++p;
                if (*p == L'"') ++p;
            } else {
                while (*p && *p != L' ' && *p != L'\t') ++p;
            }
            while (*p == L' ' || *p == L'\t') ++p;
            filteredArgs = p;
        }
    } else {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int i = 1; i < argc; ++i) {
                std::wstring a = argv[i];
                if (_wcsicmp(a.c_str(), L"--start-minimized") == 0 ||
                    _wcsicmp(a.c_str(), L"--quick-launch") == 0 ||
                    _wcsicmp(a.c_str(), L"--trial-ended") == 0 ||
                    _wcsicmp(a.c_str(), L"--ota-restart") == 0 ||
                    _wcsnicmp(a.c_str(), L"--trial-store=", 14) == 0) {
                    continue;
                }
                if (!filteredArgs.empty()) filteredArgs += L" ";
                if (a.find(L' ') != std::wstring::npos) {
                    filteredArgs += L"\"" + a + L"\"";
                } else {
                    filteredArgs += a;
                }
            }
            LocalFree(argv);
        }
        if (!filteredArgs.empty()) filteredArgs += L" ";
        filteredArgs += L"--ota-restart";
    }
    std::wstring cmdLine = L"\"" + curExe + L"\"";
    if (!filteredArgs.empty()) {
        cmdLine += L" ";
        cmdLine += filteredArgs;
    }
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD createFlags = launchWithConsole ? CREATE_NEW_CONSOLE : 0u;
    if (CreateProcessW(curExe.c_str(), cmdBuf.data(), NULL, NULL, FALSE,
                       createFlags, NULL, curDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    ShellExecuteW(NULL, L"open", curExe.c_str(),
                  filteredArgs.empty() ? NULL : filteredArgs.c_str(), curDir.c_str(), SW_SHOWNORMAL);
    return true;
}

bool LoadOrFetchSignedSigManifest(bool is64, bool allowNetwork, SignedSigManifest& outManifest) {
    outManifest = SignedSigManifest{};
    std::string dir = GetAppDataBaseDir();
    std::string cachePath = dir + (is64 ? "\\sigs_cache_x64.dat" : "\\sigs_cache_x86.dat");

    SignedSigManifest cached{};
    bool hasCached = false;
    {
        std::string raw;
        if (ReadFileUtf8W(Utf8ToWide(cachePath), raw) && raw.size() > 520 && raw.size() <= 17408) {
            size_t nl = raw.find('\n');
            if (nl == 512) {
                std::string sigHex = raw.substr(0, 512);
                std::string payload = raw.substr(513);
                if (VerifyRsaSha256WithEmbeddedPub(payload, sigHex, nullptr) &&
                    ParseSignedSigManifestPayload(payload, is64, cached)) {
                    cached.sigHex = sigHex;
                    hasCached = true;
                }
            }
        }
    }

    if (!allowNetwork) {
        if (hasCached) {
            outManifest = std::move(cached);
            return true;
        }
        return false;
    }

    std::wstring host = CR1M_API_HOST_W;
    std::wstring path = is64 ? L"/api/client/sigs?arch=x64" : L"/api/client/sigs?arch=x86";
    DWORD httpCode = 0;
    std::string resp;
    bool gotHttp = HttpsGetText(host, path, 1500, 2500, httpCode, resp);
    if (gotHttp && httpCode == 200) {
        bool apiOk = false;
        std::string proto, sigAlg, payload, sigHex;
        SignedSigManifest fresh{};
        if (JsonExtractBoolField(resp, "ok", apiOk) && apiOk &&
            JsonExtractStringField(resp, "protocol", proto) && proto == "CR1M-SIGS-V1" &&
            JsonExtractStringField(resp, "signatureAlg", sigAlg) && sigAlg == "rsa-sha256" &&
            JsonExtractStringField(resp, "payload", payload) &&
            JsonExtractStringField(resp, "signature", sigHex) &&
            VerifyRsaSha256WithEmbeddedPub(payload, sigHex, nullptr) &&
            ParseSignedSigManifestPayload(payload, is64, fresh)) {
            if (!hasCached || fresh.version >= cached.version) {
                fresh.sigHex = sigHex;
                if (!hasCached || fresh.version > cached.version || fresh.rawPayload != cached.rawPayload) {
                    SaveLicenseKeyAtomic(dir, cachePath, sigHex + "\n" + payload);
                }
                outManifest = std::move(fresh);
                return true;
            }
        }
    }

    if (hasCached) {
        outManifest = std::move(cached);
        return true;
    }
    return false;
}

bool VerifyRsaSha256WithEmbeddedPub(const std::string& payload,
                                    const std::string& sigHex,
                                    uint64_t* outPubHash) {
    if (outPubHash) *outPubHash = 0;
    if (sigHex.size() != 512) return false;

    std::vector<BYTE> sigBytes;
    if (!HexDecode(sigHex, sigBytes) || sigBytes.size() != 256) return false;

    BCRYPT_ALG_HANDLE hRsaAlg = NULL, hShaAlg = NULL;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hRsaAlg, BCRYPT_RSA_ALGORITHM, NULL, 0))) {
        SecureZeroMemory(sigBytes.data(), sigBytes.size());
        return false;
    }
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hShaAlg, BCRYPT_SHA256_ALGORITHM, NULL, 0))) {
        BCryptCloseAlgorithmProvider(hRsaAlg, 0);
        SecureZeroMemory(sigBytes.data(), sigBytes.size());
        return false;
    }

    BYTE pubBlob[detail::kRsaPubBlob.size()]{};
    memcpy(pubBlob, detail::kRsaPubBlob.data(), sizeof(pubBlob));
    uint64_t pubHash = detail::ComputeFnv1a64(std::span<const uint8_t>(pubBlob, sizeof(pubBlob)));
    if (pubHash != (detail::kExpPubX ^ detail::kPubMask)) {
        SecureZeroMemory(pubBlob, sizeof(pubBlob));
        BCryptCloseAlgorithmProvider(hShaAlg, 0);
        BCryptCloseAlgorithmProvider(hRsaAlg, 0);
        SecureZeroMemory(sigBytes.data(), sigBytes.size());
        return false;
    }

    BCRYPT_KEY_HANDLE hPubKey = NULL;
    NTSTATUS st = BCryptImportKeyPair(hRsaAlg, NULL, BCRYPT_RSAPUBLIC_BLOB, &hPubKey, pubBlob, sizeof(pubBlob), 0);
    SecureZeroMemory(pubBlob, sizeof(pubBlob));
    if (!BCRYPT_SUCCESS(st)) {
        BCryptCloseAlgorithmProvider(hShaAlg, 0);
        BCryptCloseAlgorithmProvider(hRsaAlg, 0);
        SecureZeroMemory(sigBytes.data(), sigBytes.size());
        return false;
    }

    BYTE hash[32]{};
    bool ok = false;
    if (ComputeSha256(hShaAlg, payload.data(), payload.size(), hash)) {
        BCRYPT_PKCS1_PADDING_INFO pad{ BCRYPT_SHA256_ALGORITHM };
        st = BCryptVerifySignature(hPubKey, &pad, hash, sizeof(hash),
                                   sigBytes.data(), static_cast<ULONG>(sigBytes.size()), BCRYPT_PAD_PKCS1);
        ok = BCRYPT_SUCCESS(st);
        if (ok && outPubHash) {
            *outPubHash = pubHash;
        }
    }
    SecureZeroMemory(hash, sizeof(hash));
    SecureZeroMemory(sigBytes.data(), sigBytes.size());

    BCryptDestroyKey(hPubKey);
    BCryptCloseAlgorithmProvider(hShaAlg, 0);
    BCryptCloseAlgorithmProvider(hRsaAlg, 0);
    return ok;
}

std::optional<AuthProof> VerifySignedReceiptEx(const HwidBundle& hb,
                                               const std::string& receiptText,
                                               std::string& outLicenseKey,
                                               std::string* outIssuedAt,
                                               ReceiptVerifyStatus& outStatus) {
    outLicenseKey.clear();
    if (outIssuedAt) outIssuedAt->clear();
    outStatus = ReceiptVerifyStatus::Invalid;

    std::string clean = StripWhitespace(receiptText);
    if (clean.size() < 600 || clean.size() > 2048) return std::nullopt;

    std::string parts[5];
    size_t start = 0;
    for (int p = 0; p < 5; ++p) {
        size_t sep = clean.find('|', start);
        if (p < 4) {
            if (sep == std::string::npos) return std::nullopt;
            parts[p] = clean.substr(start, sep - start);
            start = sep + 1;
        } else {
            if (sep != std::string::npos) return std::nullopt;
            parts[p] = clean.substr(start);
        }
    }

    if (!CtEqualStr(parts[0], "CR1M-V2")) return std::nullopt;

    const std::string& licenseKey      = parts[1];
    const std::string& receiptHwidHash = parts[2];
    const std::string& issuedAt        = parts[3];
    const std::string& sigHex          = parts[4];

    if (!IsValidLicenseKeyFormat(licenseKey)) return std::nullopt;
    if (receiptHwidHash.size() != 64) return std::nullopt;
    if (issuedAt.size() < 10 || issuedAt.size() > 64) return std::nullopt;
    if (sigHex.size() != 512) return std::nullopt;

    // Verify RSA-2048 signature FIRST so we can safely distinguish a genuine receipt
    // facing a hardware/HWID drift from a forged or corrupted file.
    std::string payload = licenseKey + "|" + receiptHwidHash + "|" + issuedAt;
    uint64_t pubHash = 0;
    bool sigOk = VerifyRsaSha256WithEmbeddedPub(payload, sigHex, &pubHash);
    WipeStr(payload);
    if (!sigOk) return std::nullopt;

    std::string coreHwidHash;
    if (ComputeCoreHwidHash(hb, coreHwidHash)) {
        bool coreMatch = CtEqualStr(coreHwidHash, receiptHwidHash);
        WipeStr(coreHwidHash);
        if (coreMatch) {
            outLicenseKey = licenseKey;
            if (outIssuedAt) *outIssuedAt = issuedAt;
            outStatus = ReceiptVerifyStatus::MatchedCore;
            return AuthProof(pubHash ^ detail::kTokSalt, false, 0);
        }
    }

    std::vector<std::string> legacyHashes;
    ComputeLegacyHwidHashes(hb, legacyHashes);
    bool legacyMatch = false;
    for (auto& lh : legacyHashes) {
        if (CtEqualStr(lh, receiptHwidHash)) legacyMatch = true;
        WipeStr(lh);
    }
    if (legacyMatch) {
        outLicenseKey = licenseKey;
        if (outIssuedAt) *outIssuedAt = issuedAt;
        outStatus = ReceiptVerifyStatus::MatchedLegacy;
        return AuthProof(pubHash ^ detail::kTokSalt, false, 0);
    }

    outLicenseKey = licenseKey;
    if (outIssuedAt) *outIssuedAt = issuedAt;
    outStatus = ReceiptVerifyStatus::ValidSigHwidMismatch;
    return std::nullopt;
}

std::optional<AuthProof> VerifySignedReceipt(const HwidBundle& hb,
                                             const std::string& receiptText,
                                             std::string& outLicenseKey,
                                             std::string* outIssuedAt) {
    ReceiptVerifyStatus st = ReceiptVerifyStatus::Invalid;
    return VerifySignedReceiptEx(hb, receiptText, outLicenseKey, outIssuedAt, st);
}

bool CheckLicenseRevocationFailOpen(const HwidBundle& hb,
                                    const std::string& licenseKey,
                                    const std::string& receiptIssuedAt,
                                    const std::string& licDir,
                                    const std::string& cachedLicPath,
                                    const std::string& sourceFilePath,
                                    bool* outUpgradedReceipt,
                                    bool needsReceiptUpgrade) {
    if (outUpgradedReceipt) *outUpgradedReceipt = false;
    if (!IsValidLicenseKeyFormat(licenseKey)) return true;

    std::string coreHwidHash;
    if (!ComputeCoreHwidHash(hb, coreHwidHash)) return true;
    std::vector<std::string> legacyHashes;
    ComputeLegacyHwidHashes(hb, legacyHashes);

    std::string tombVerdict, tombCheckedAt;
    bool hasTombstone = LoadValidLocalTombstone(licDir, licenseKey, coreHwidHash, receiptIssuedAt,
                                                tombVerdict, tombCheckedAt);
    if (!hasTombstone) {
        for (const auto& lh : legacyHashes) {
            if (LoadValidLocalTombstone(licDir, licenseKey, lh, receiptIssuedAt, tombVerdict, tombCheckedAt)) {
                hasTombstone = true;
                break;
            }
        }
    }

    BYTE nonceBytes[16]{};
    if (!BCRYPT_SUCCESS(BCryptGenRandom(NULL, nonceBytes, sizeof(nonceBytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
        WipeStr(coreHwidHash);
        if (hasTombstone) {
            DeleteLicenseReceiptAllSlots(sourceFilePath);
            PrintRevocationBlockMessage(tombVerdict);
            return false;
        }
        return true;
    }
    std::string nonce = BytesToLowerHex(nonceBytes, sizeof(nonceBytes));
    SecureZeroMemory(nonceBytes, sizeof(nonceBytes));

    std::string body = "{\"licenseKey\":\"" + JsonEscape(licenseKey) +
                       "\",\"hwidHash\":\"" + JsonEscape(coreHwidHash) +
                       "\",\"nonce\":\"" + JsonEscape(nonce) + "\"";
    if (!legacyHashes.empty()) {
        body += ",\"legacyHwidHash\":\"" + JsonEscape(legacyHashes[0]) + "\"";
        body += ",\"legacyHwidHashes\":" + BuildJsonStringArray(legacyHashes);
    }
    if (!hb.cpuHash.empty())    body += ",\"cpuHash\":\"" + JsonEscape(hb.cpuHash) + "\"";
    if (!hb.uuidHash.empty())   body += ",\"uuidHash\":\"" + JsonEscape(hb.uuidHash) + "\"";
    if (!hb.boardHash.empty())  body += ",\"boardHash\":\"" + JsonEscape(hb.boardHash) + "\"";
    if (!hb.osGuidHash.empty()) body += ",\"osGuidHash\":\"" + JsonEscape(hb.osGuidHash) + "\"";
    if (needsReceiptUpgrade)    body += ",\"needsReceiptUpgrade\":true";
    body += "}";

    DWORD httpCode = 0;
    std::string resp;
    bool gotHttp = HttpsPostJson(CR1M_API_HOST_W, L"/api/license/status", body, 1500, 2000, httpCode, resp);
    WipeStr(body);

    if (gotHttp && httpCode == 200) {
        bool apiOk = false;
        std::string proto, respKey, respHwidHash, verdict, respNonce, checkedAt, sigAlg, signature;
        if (JsonExtractBoolField(resp, "ok", apiOk) && apiOk &&
            JsonExtractStringField(resp, "protocol", proto) &&
            JsonExtractStringField(resp, "licenseKey", respKey) &&
            JsonExtractStringField(resp, "hwidHash", respHwidHash) &&
            JsonExtractStringField(resp, "verdict", verdict) &&
            JsonExtractStringField(resp, "nonce", respNonce) &&
            JsonExtractStringField(resp, "checkedAt", checkedAt) &&
            JsonExtractStringField(resp, "signatureAlg", sigAlg) &&
            JsonExtractStringField(resp, "signature", signature) &&
            sigAlg == "rsa-sha256") {

            std::string certStr = proto + "|" + respKey + "|" + respHwidHash + "|" +
                                  verdict + "|" + respNonce + "|" + checkedAt + "|" + signature;
            std::string verifiedVerdict, verifiedCheckedAt;
            if (ParseAndVerifySignedStatusCert(certStr, licenseKey, coreHwidHash, nonce,
                                               verifiedVerdict, verifiedCheckedAt)) {
                if (verifiedVerdict == "revoked" || verifiedVerdict == "hwid_mismatch") {
                    if (verifiedCheckedAt >= receiptIssuedAt) {
                        SaveRevocationTombstone(licDir, certStr);
                        DeleteLicenseReceiptAllSlots(sourceFilePath);
                        if (!cachedLicPath.empty()) {
                            std::wstring wp = Utf8ToWide(cachedLicPath);
                            SetFileAttributesW(wp.c_str(), FILE_ATTRIBUTE_NORMAL);
                            DeleteFileW(wp.c_str());
                        }
                        WipeStr(certStr);
                        WipeStr(coreHwidHash);
                        WipeStr(nonce);
                        PrintRevocationBlockMessage(verifiedVerdict);
                        return false;
                    }
                } else if (verifiedVerdict == "active") {
                    if (hasTombstone && verifiedCheckedAt > tombCheckedAt) {
                        ClearRevocationTombstone(licDir);
                    }
                    // Silently upgrade local persistence slots to HWID V3 if server issued an upgraded receipt
                    std::string upgObj;
                    if (ExtractJsonObjectSubstr(resp, "upgradedReceipt", upgObj)) {
                        std::string uHwid, uIssued, uSigAlg, uSig;
                        if (JsonExtractStringField(upgObj, "hwidHash", uHwid) &&
                            JsonExtractStringField(upgObj, "issuedAt", uIssued) &&
                            JsonExtractStringField(upgObj, "signatureAlg", uSigAlg) &&
                            JsonExtractStringField(upgObj, "signature", uSig) &&
                            uSigAlg == "rsa-sha256") {
                            std::string upgReceipt = "CR1M-V2|" + licenseKey + "|" + uHwid + "|" + uIssued + "|" + uSig;
                            std::string dummyKey;
                            ReceiptVerifyStatus upgStatus = ReceiptVerifyStatus::Invalid;
                            auto upgProof = VerifySignedReceiptEx(hb, upgReceipt, dummyKey, nullptr, upgStatus);
                            if (upgProof && upgStatus == ReceiptVerifyStatus::MatchedCore) {
                                SaveLicenseReceiptAllSlots(upgReceipt);
                                if (outUpgradedReceipt) *outUpgradedReceipt = true;
                            }
                            WipeStr(upgReceipt);
                        }
                    }
                    WipeStr(certStr);
                    WipeStr(coreHwidHash);
                    WipeStr(nonce);
                    return true;
                }
            }
            WipeStr(certStr);
        }
    }

    WipeStr(coreHwidHash);
    WipeStr(nonce);

    if (hasTombstone) {
        DeleteLicenseReceiptAllSlots(sourceFilePath);
        PrintRevocationBlockMessage(tombVerdict);
        return false;
    }

    return true;
}

ActivateStatus ActivateLicenseKeyOnline(const HwidBundle& hb,
                                        const std::string& rawInput,
                                        const std::string& licDir,
                                        const std::string& licPath,
                                        std::string& outLicenseKey,
                                        std::optional<AuthProof>& outProof,
                                        bool* outSavedAny) {
    outLicenseKey.clear();
    outProof.reset();
    if (outSavedAny) *outSavedAny = true;

    std::string key = NormalizeLicenseKeyPaste(rawInput);
    if (!IsValidLicenseKeyFormat(key)) {
        return ActivateStatus::InvalidFormat;
    }

    const std::string& primaryHwid = (hb.coreId.size() >= 8) ? hb.coreId : hb.physTrialId;
    std::string reqJson = "{\"licenseKey\":\"" + JsonEscape(key) +
                          "\",\"hwid\":\"" + JsonEscape(primaryHwid) +
                          "\",\"hwidVersion\":3";
    if (!hb.physTrialId.empty() && hb.physTrialId != primaryHwid) {
        reqJson += ",\"legacyHwid\":\"" + JsonEscape(hb.physTrialId) + "\"";
    }
    if (!hb.legacyCandidateIds.empty()) {
        reqJson += ",\"legacyHwids\":" + BuildJsonStringArray(hb.legacyCandidateIds);
    }
    if (!hb.cpuHash.empty())    reqJson += ",\"cpuHash\":\"" + JsonEscape(hb.cpuHash) + "\"";
    if (!hb.uuidHash.empty())   reqJson += ",\"uuidHash\":\"" + JsonEscape(hb.uuidHash) + "\"";
    if (!hb.boardHash.empty())  reqJson += ",\"boardHash\":\"" + JsonEscape(hb.boardHash) + "\"";
    if (!hb.osGuidHash.empty()) reqJson += ",\"osGuidHash\":\"" + JsonEscape(hb.osGuidHash) + "\"";
    reqJson += "}";

    DWORD httpCode = 0;
    std::string resp;
    bool gotHttp = HttpsPostJson(CR1M_API_HOST_W, L"/api/license/activate", reqJson, 8000, 10000, httpCode, resp);
    if (!gotHttp) {
        Sleep(350);
        gotHttp = HttpsPostJson(CR1M_API_HOST_W, L"/api/license/activate", reqJson, 8000, 10000, httpCode, resp);
    }
    WipeStr(reqJson);

    if (!gotHttp) return ActivateStatus::NetworkError;

    std::string errCode;
    JsonExtractStringField(resp, "error", errCode);

    if (httpCode == 400) {
        if (errCode == "INVALID_KEY_FORMAT") return ActivateStatus::InvalidFormat;
        return ActivateStatus::ServerError;
    }
    if (httpCode == 404) {
        if (errCode == "LICENSE_NOT_FOUND") return ActivateStatus::NotFound;
        return ActivateStatus::ServerError;
    }
    if (httpCode == 429) return ActivateStatus::RateLimited;
    if (httpCode == 403) {
        if (errCode == "LICENSE_REVOKED") return ActivateStatus::Revoked;
        if (errCode == "HWID_MISMATCH") return ActivateStatus::HwidMismatch;
        return ActivateStatus::ServerError;
    }
    if (httpCode != 200) return ActivateStatus::ServerError;

    bool apiOk = false;
    std::string respKey, hwidHash, issuedAt, signature, sigAlg;
    if (!JsonExtractBoolField(resp, "ok", apiOk) || !apiOk ||
        !JsonExtractStringField(resp, "licenseKey", respKey) ||
        !JsonExtractStringField(resp, "hwidHash", hwidHash) ||
        !JsonExtractStringField(resp, "issuedAt", issuedAt) ||
        !JsonExtractStringField(resp, "signature", signature) ||
        !JsonExtractStringField(resp, "signatureAlg", sigAlg)) {
        return ActivateStatus::ServerError;
    }

    if (respKey != key || sigAlg != "rsa-sha256") {
        return ActivateStatus::BadSignature;
    }

    std::string receipt = "CR1M-V2|" + respKey + "|" + hwidHash + "|" + issuedAt + "|" + signature;
    std::string verifiedKey;
    ReceiptVerifyStatus vStatus = ReceiptVerifyStatus::Invalid;
    auto proof = VerifySignedReceiptEx(hb, receipt, verifiedKey, nullptr, vStatus);
    if (!proof || (vStatus != ReceiptVerifyStatus::MatchedCore && vStatus != ReceiptVerifyStatus::MatchedLegacy)) {
        WipeStr(receipt);
        return ActivateStatus::BadSignature;
    }

    bool savedAny = SaveLicenseReceiptAllSlots(receipt);
    if (!licPath.empty() && licPath != (GetAppDataBaseDir() + "\\license.key")) {
        if (SaveLicenseKeyAtomic(licDir, licPath, receipt)) savedAny = true;
    }
    if (!savedAny) {
        if (outSavedAny) *outSavedAny = false;
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        ConPrint(TR("  [!] Warning: Windows security blocked saving the offline license file.\n"
                    "      Your key is active for this session; add CR1M Pro.exe to Defender Controlled Folder Access if prompted again.\n",
                    "  [!] \xD0\x92\xD0\xBD\xD0\xB8\xD0\xBC\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5: \xD0\xB7\xD0\xB0\xD1\x89\xD0\xB8\xD1\x82\xD0\xB0 Windows \xD0\xB7\xD0\xB0\xD0\xB1\xD0\xBB\xD0\xBE\xD0\xBA\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBB\xD0\xB0 \xD1\x81\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xBE\xD1\x84\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD-\xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8.\n"
                    "      \xD0\x9A\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB5\xD0\xBD \xD0\xB2 \xD1\x8D\xD1\x82\xD0\xBE\xD0\xB9 \xD1\x81\xD0\xB5\xD1\x81\xD1\x81\xD0\xB8\xD0\xB8; \xD0\xB4\xD0\xBE\xD0\xB1\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 CR1M Pro.exe \xD0\xB2 \xD0\xB8\xD1\x81\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F \xD0\xB7\xD0\xB0\xD1\x89\xD0\xB8\xD1\x82\xD0\xBD\xD0\xB8\xD0\xBA\xD0\xB0.\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
    }
    ClearRevocationTombstone(licDir);
    WipeStr(receipt);
    outLicenseKey = verifiedKey;
    outProof = std::move(proof);
    return ActivateStatus::Ok;
}

void PrintActivationError(ActivateStatus st) {
    SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
    if (st == ActivateStatus::InvalidFormat) {
        ConPrint(TR("  [X] Invalid license key format. Expected: CR1M-XXXX-XXXX-XXXX\n",
                    "  [X] \xD0\x9D\xD0\xB5\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBD\xD1\x8B\xD0\xB9 \xD1\x84\xD0\xBE\xD1\x80\xD0\xBC\xD0\xB0\xD1\x82 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB0. \xD0\x9E\xD0\xB6\xD0\xB8\xD0\xB4\xD0\xB0\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F: CR1M-XXXX-XXXX-XXXX\n"));
    } else if (st == ActivateStatus::NotFound) {
        ConPrint(TR("  [X] License key not found. Please check for typos and try again.\n",
                    "  [X] \xD0\x9A\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB5 \xD0\xBD\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB5\xD0\xBD. \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBE\xD0\xBF\xD0\xB5\xD1\x87\xD0\xB0\xD1\x82\xD0\xBA\xD0\xB8 \xD0\xB8 \xD0\xBF\xD0\xBE\xD0\xBF\xD1\x80\xD0\xBE\xD0\xB1\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 \xD1\x81\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xB0.\n"));
    } else if (st == ActivateStatus::HwidMismatch) {
        ConPrint(TR("  [X] This license key is already bound to another PC.\n"
                    "      If you upgraded your hardware, contact support@cr1m.net.\n",
                    "  [X] \xD0\xAD\xD1\x82\xD0\xBE\xD1\x82 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD1\x83\xD0\xB6\xD0\xB5 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xB0\xD0\xBD \xD0\xBA \xD0\xB4\xD1\x80\xD1\x83\xD0\xB3\xD0\xBE\xD0\xBC\xD1\x83 \xD0\x9F\xD0\x9A.\n"
                    "      \xD0\x95\xD1\x81\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x8B \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBA\xD0\xBE\xD0\xBC\xD0\xBF\xD0\xBB\xD0\xB5\xD0\xBA\xD1\x82\xD1\x83\xD1\x8E\xD1\x89\xD0\xB8\xD0\xB5, \xD0\xBD\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x88\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 support@cr1m.net.\n"));
    } else if (st == ActivateStatus::Revoked) {
        ConPrint(TR("  [X] This license key has been revoked. Contact support@cr1m.net for help.\n",
                    "  [X] \xD0\xAD\xD1\x82\xD0\xBE\xD1\x82 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBE\xD1\x82\xD0\xBE\xD0\xB7\xD0\xB2\xD0\xB0\xD0\xBD. \xD0\x94\xD0\xBB\xD1\x8F \xD0\xBF\xD0\xBE\xD0\xBC\xD0\xBE\xD1\x89\xD0\xB8 \xD0\xBD\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x88\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 support@cr1m.net.\n"));
    } else if (st == ActivateStatus::RateLimited) {
        ConPrint(TR("  [X] Too many activation attempts. Please wait 1 minute and try again.\n",
                    "  [X] \xD0\xA1\xD0\xBB\xD0\xB8\xD1\x88\xD0\xBA\xD0\xBE\xD0\xBC \xD0\xBC\xD0\xBD\xD0\xBE\xD0\xB3\xD0\xBE \xD0\xBF\xD0\xBE\xD0\xBF\xD1\x8B\xD1\x82\xD0\xBE\xD0\xBA \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD0\xB8. \xD0\x9F\xD0\xBE\xD0\xB4\xD0\xBE\xD0\xB6\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 1 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82\xD1\x83 \xD0\xB8 \xD0\xBF\xD0\xBE\xD0\xB2\xD1\x82\xD0\xBE\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5.\n"));
    } else if (st == ActivateStatus::NetworkError) {
        ConPrint(TR("  [X] Could not connect to ",
                    "  [X] \xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD0\xBF\xD0\xBE\xD0\xB4\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB8\xD1\x82\xD1\x8C\xD1\x81\xD1\x8F \xD0\xBA ") +
                 std::string(CR1M_API_HOST) +
                 TR(" for first-time activation.\n"
                    "      Check your internet connection / VPN and try again (future launches work offline).\n",
                    " \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB2\xD0\xB8\xD1\x87\xD0\xBD\xD0\xBE\xD0\xB9 \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD0\xB8.\n"
                    "      \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xB8\xD0\xBD\xD1\x82\xD0\xB5\xD1\x80\xD0\xBD\xD0\xB5\xD1\x82 / VPN \xD0\xB8 \xD0\xBF\xD0\xBE\xD0\xB2\xD1\x82\xD0\xBE\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBF\xD0\xBE\xD0\xBF\xD1\x8B\xD1\x82\xD0\xBA\xD1\x83 (\xD0\xB4\xD0\xB0\xD0\xBB\xD1\x8C\xD0\xBD\xD0\xB5\xD0\xB9\xD1\x88\xD0\xB8\xD0\xB5 \xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD0\xBA\xD0\xB8 \xD1\x80\xD0\xB0\xD0\xB1\xD0\xBE\xD1\x82\xD0\xB0\xD1\x8E\xD1\x82 \xD0\xBE\xD1\x84\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD).\n"));
    } else if (st == ActivateStatus::BadSignature) {
        ConPrint(TR("  [X] License signature verification failed. Ensure you are running the official build from cr1m.net.\n",
                    "  [X] \xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB8 \xD1\x86\xD0\xB8\xD1\x84\xD1\x80\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB9 \xD0\xBF\xD0\xBE\xD0\xB4\xD0\xBF\xD0\xB8\xD1\x81\xD0\xB8 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8. \xD0\x98\xD1\x81\xD0\xBF\xD0\xBE\xD0\xBB\xD1\x8C\xD0\xB7\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 \xD0\xBE\xD1\x84\xD0\xB8\xD1\x86\xD0\xB8\xD0\xB0\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x83\xD1\x8E \xD1\x81\xD0\xB1\xD0\xBE\xD1\x80\xD0\xBA\xD1\x83 \xD1\x81 cr1m.net.\n"));
    } else {
        ConPrint(TR("  [X] Activation server temporarily unavailable. Please try again in a moment.\n",
                    "  [X] \xD0\xA1\xD0\xB5\xD1\x80\xD0\xB2\xD0\xB5\xD1\x80 \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD0\xB8 \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xBD\xD0\xBE \xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xB5\xD0\xBD. \xD0\x9F\xD0\xBE\xD0\xBF\xD1\x80\xD0\xBE\xD0\xB1\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 \xD1\x87\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7 \xD0\xBD\xD0\xB5\xD1\x81\xD0\xBA\xD0\xBE\xD0\xBB\xD1\x8C\xD0\xBA\xD0\xBE \xD1\x81\xD0\xB5\xD0\xBA\xD1\x83\xD0\xBD\xD0\xB4.\n"));
    }
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

AuthProbeResult ProbeAuthAndTrialStatus(AuthSession& outAuth,
                                        std::optional<AuthProof>& outProof) {
    AuthProbeResult res{};
    outAuth = AuthSession{};
    outProof.reset();

    HwidBundle hb = ComputeHwidBundle();
    outAuth.hb = hb;
    outAuth.trialKeyId = (hb.coreId.size() >= 8) ? hb.coreId : hb.physTrialId;

    std::string licDir = GetAppDataBaseDir();
    std::string licPath = licDir + "\\license.key";

    std::string activeKey;
    std::string mismatchCandidateKey;
    std::string pendingSpooferKey;
    bool savedAny = true;
    bool wasRevoked = false;

    auto tryFileSlot = [&](const std::string& p) -> std::optional<AuthProof> {
        if (p.empty()) return std::nullopt;
        return TryLoadOrActivateKeyFile(hb, p, licDir, licPath, true,
                                        activeKey, wasRevoked, mismatchCandidateKey,
                                        &pendingSpooferKey, &savedAny);
    };

    if (auto proof = tryFileSlot(licPath)) {
        outAuth.licensed = true;
        outAuth.licenseKey = activeKey;
        outProof = std::move(proof);
        res.state = AuthProbeState::Licensed;
        res.storageSaveBlockedWarning = !savedAny;
        return res;
    }
    if (!wasRevoked) {
        std::string localDir = GetLocalAppDataBaseDir();
        if (!localDir.empty() && localDir != licDir) {
            if (auto proof = tryFileSlot(localDir + "\\license.key")) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                outProof = std::move(proof);
                res.state = AuthProbeState::Licensed;
                res.storageSaveBlockedWarning = !savedAny;
                return res;
            }
        }
    }
    if (!wasRevoked) {
        std::string regReceipt;
        if (ReadRegCr1mStringW(L"LicenseReceipt", regReceipt) && !regReceipt.empty()) {
            if (auto proof = TryLoadOrActivateReceiptText(hb, regReceipt, "", licDir, licPath,
                                                          true, activeKey, wasRevoked, mismatchCandidateKey)) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                outProof = std::move(proof);
                res.state = AuthProbeState::Licensed;
                return res;
            }
        }
    }
    if (!wasRevoked) {
        std::string progDir = GetProgramDataBaseDir();
        if (!progDir.empty() && progDir != licDir) {
            if (auto proof = tryFileSlot(progDir + "\\license.key")) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                outProof = std::move(proof);
                res.state = AuthProbeState::Licensed;
                res.storageSaveBlockedWarning = !savedAny;
                return res;
            }
        }
    }
    if (!wasRevoked) {
        std::string keyCandidates[2] = { GetExeDirA() + "\\license.key", "license.key" };
        for (const auto& kp : keyCandidates) {
            if (kp == licPath) continue;
            if (auto proof = tryFileSlot(kp)) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                outProof = std::move(proof);
                res.state = AuthProbeState::Licensed;
                res.storageSaveBlockedWarning = !savedAny;
                return res;
            }
            if (wasRevoked) break;
        }
    }

    if (!wasRevoked && !mismatchCandidateKey.empty()) {
        std::optional<AuthProof> reboundProof;
        ActivateStatus st = ActivateLicenseKeyOnline(hb, mismatchCandidateKey, licDir, licPath,
                                                     activeKey, reboundProof, &savedAny);
        if (st == ActivateStatus::Ok && reboundProof) {
            outAuth.licensed = true;
            outAuth.licenseKey = activeKey;
            outProof = std::move(reboundProof);
            res.state = AuthProbeState::Licensed;
            res.storageSaveBlockedWarning = !savedAny;
            return res;
        }
        if (st == ActivateStatus::Revoked) {
            wasRevoked = true;
            DeleteLicenseReceiptAllSlots();
        } else if (st == ActivateStatus::NetworkError || st == ActivateStatus::ServerError ||
                   st == ActivateStatus::RateLimited) {
            // Preserve local receipt so user does not lose their key when temporarily offline
            res.state = (st == ActivateStatus::RateLimited)
                ? AuthProbeState::TrialRateLimited
                : ((st == ActivateStatus::ServerError) ? AuthProbeState::TrialServerError : AuthProbeState::TrialOffline);
            return res;
        }
    }

    if (!wasRevoked) {
        std::string tombKey, tombVerdict;
        if (LoadAnyLocalRevocationTombstone(licDir, hb, tombKey, tombVerdict)) {
            wasRevoked = true;
        }
    }

    if (!pendingSpooferKey.empty()) {
        res.pendingPortableSpooferKey = true;
        res.portableRawKey = pendingSpooferKey;
    }

    if (wasRevoked) {
        res.state = AuthProbeState::LicenseRevoked;
        return res;
    }

    bool spoofBlocked = hb.spoof.hasTrialBlockFlag();
    ServerTrialStatus srvTrial = QueryServerTrialPeek(hb);
    res.httpCode = srvTrial.httpCode;

    uint64_t localUsed = LoadLocalTrialUsedSeconds(outAuth.trialKeyId);
    if (!hb.physTrialId.empty() && hb.physTrialId != outAuth.trialKeyId) {
        localUsed = std::max(localUsed, LoadLocalTrialUsedSeconds(hb.physTrialId));
    }
    uint64_t mergedUsed = std::max(srvTrial.usedSeconds, localUsed);
    if (mergedUsed > TRIAL_BUDGET_SECONDS) mergedUsed = TRIAL_BUDGET_SECONDS;
    if (srvTrial.networkOk && localUsed > srvTrial.usedSeconds && localUsed > 0 && !srvTrial.blockedByIpLimit) {
        SyncServerTrialUsageEx(hb, "", mergedUsed, false, nullptr, 1500, 2000);
    }
    if (srvTrial.networkOk && mergedUsed > 0 && !srvTrial.blockedByIpLimit) {
        SaveLocalTrialUsedSeconds(outAuth.trialKeyId, mergedUsed);
    }

    bool trialOffline = !srvTrial.networkOk;
    bool locallyExhausted = (localUsed >= TRIAL_BUDGET_SECONDS) ||
                            (srvTrial.expired && !srvTrial.blockedByIpLimit && !srvTrial.blockedByRevokedLicense);
    uint64_t remaining = (srvTrial.expired || mergedUsed >= TRIAL_BUDGET_SECONDS)
        ? 0ULL
        : (TRIAL_BUDGET_SECONDS - mergedUsed);
    res.trialRemainingSec = remaining;

    if (remaining > 0 && !spoofBlocked && !trialOffline && !srvTrial.updateRequired) {
        auto trialProof = ActivateTrialTokenFromPub();
        if (trialProof) {
            uint64_t sysWall = GetUnixUtcSeconds();
            outAuth.trialActive = true;
            outAuth.trialUsedSec = mergedUsed;
            outAuth.trialRemainingSec = remaining;
            outAuth.maxWallSec = sysWall;
            outAuth.firstWallSec = sysWall;
            outProof = std::move(trialProof);
            res.state = AuthProbeState::TrialAvailable;
            return res;
        }
    }

    if (srvTrial.updateRequired) {
        StartAsyncOtaUpdateCheck();
        if (TryConsumeVerifiedOtaUpdate(res.requiredOta, 1500u)) {
            res.hasRequiredOta = true;
        }
        res.state = AuthProbeState::UpdateRequired;
    } else if (srvTrial.blockedByIpLimit) {
        res.state = AuthProbeState::TrialIpLimit;
    } else if (srvTrial.blockedByRevokedLicense) {
        res.state = AuthProbeState::TrialRevokedHw;
    } else if (trialOffline && !locallyExhausted) {
        if (srvTrial.httpCode == 429) res.state = AuthProbeState::TrialRateLimited;
        else if (srvTrial.httpCode >= 500) res.state = AuthProbeState::TrialServerError;
        else res.state = AuthProbeState::TrialOffline;
    } else if (spoofBlocked && !locallyExhausted) {
        res.state = AuthProbeState::TrialSpoofBlocked;
    } else {
        res.state = AuthProbeState::TrialExpired;
    }
    return res;
}

UiActivateOutcome ActivateLicenseKeyFromUi(const HwidBundle& hb,
                                           const std::string& rawInput,
                                           bool spooferConfirmed,
                                           AuthSession& ioAuth,
                                           std::optional<AuthProof>& outProof,
                                           ActivateStatus& outErr,
                                           bool* outSavedAny) {
    outErr = ActivateStatus::Ok;
    if (outSavedAny) *outSavedAny = true;
    std::string normKey = NormalizeLicenseKeyPaste(rawInput);
    if (!IsValidLicenseKeyFormat(normKey)) {
        outErr = ActivateStatus::InvalidFormat;
        return UiActivateOutcome::Error;
    }
    if (hb.spoof.hasPurchaseWarning() && !spooferConfirmed) {
        return UiActivateOutcome::NeedsSpooferConfirm;
    }
    std::string licDir = GetAppDataBaseDir();
    std::string licPath = licDir + "\\license.key";
    std::string activeKey;
    std::optional<AuthProof> proof;
    ActivateStatus st = ActivateLicenseKeyOnline(hb, normKey, licDir, licPath, activeKey, proof, outSavedAny);
    if (st == ActivateStatus::Ok && proof) {
        ioAuth.licensed = true;
        ioAuth.trialActive = false;
        ioAuth.licenseKey = activeKey;
        outProof = std::move(proof);
        return UiActivateOutcome::Ok;
    }
    outErr = st;
    return UiActivateOutcome::Error;
}

std::optional<AuthProof> EnsureAuthOrTrial(bool nonInteractive, AuthSession& outAuth,
                                           bool trialJustEnded,
                                           const std::string& trialStoreHint,
                                           HANDLE* singleInstMutex) {
    outAuth = AuthSession{};
    HwidBundle hb = ComputeHwidBundle();
    outAuth.hb = hb;
    outAuth.trialKeyId = (hb.coreId.size() >= 8) ? hb.coreId : hb.physTrialId;

    std::string licDir = GetAppDataBaseDir();
    std::string licPath = licDir + "\\license.key";

    std::string activeKey;
    std::string mismatchCandidateKey;
    bool wasRevoked = false;

    auto tryFileSlot = [&](const std::string& p) -> std::optional<AuthProof> {
        if (p.empty()) return std::nullopt;
        return TryLoadOrActivateKeyFile(hb, p, licDir, licPath, nonInteractive,
                                        activeKey, wasRevoked, mismatchCandidateKey);
    };

    // Search all 4 redundant persistence slots + portable exe/working directory
    if (auto proof = tryFileSlot(licPath)) {
        outAuth.licensed = true;
        outAuth.licenseKey = activeKey;
        return proof;
    }
    if (!wasRevoked) {
        std::string localDir = GetLocalAppDataBaseDir();
        if (!localDir.empty() && localDir != licDir) {
            if (auto proof = tryFileSlot(localDir + "\\license.key")) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                return proof;
            }
        }
    }
    if (!wasRevoked) {
        std::string regReceipt;
        if (ReadRegCr1mStringW(L"LicenseReceipt", regReceipt) && !regReceipt.empty()) {
            if (auto proof = TryLoadOrActivateReceiptText(hb, regReceipt, "", licDir, licPath,
                                                          nonInteractive, activeKey, wasRevoked, mismatchCandidateKey)) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                return proof;
            }
        }
    }
    if (!wasRevoked) {
        std::string progDir = GetProgramDataBaseDir();
        if (!progDir.empty() && progDir != licDir) {
            if (auto proof = tryFileSlot(progDir + "\\license.key")) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                return proof;
            }
        }
    }
    if (!wasRevoked) {
        std::string keyCandidates[2] = { GetExeDirA() + "\\license.key", "license.key" };
        for (const auto& kp : keyCandidates) {
            if (kp == licPath) continue;
            if (auto proof = tryFileSlot(kp)) {
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                return proof;
            }
            if (wasRevoked) break;
        }
    }

    // Auto-heal genuine RSA receipts whose hardware fingerprint shifted (admin HWID reset, GPU switch, or CPU/BIOS upgrade)
    if (!wasRevoked && !mismatchCandidateKey.empty()) {
        SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
        ConPrint(TR("  [*] Hardware profile changed — verifying automatic license rebind with cr1m.net...\n",
                    "  [*] \xD0\x9F\xD1\x80\xD0\xBE\xD1\x84\xD0\xB8\xD0\xBB\xD1\x8C \xD0\xBE\xD0\xB1\xD0\xBE\xD1\x80\xD1\x83\xD0\xB4\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x8F \xD0\xB8\xD0\xB7\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xBB\xD1\x81\xD1\x8F \xE2\x80\x94 \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB0 \xD0\xB0\xD0\xB2\xD1\x82\xD0\xBE-\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xBA\xD0\xB8 \xD1\x81 cr1m.net...\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        std::optional<AuthProof> reboundProof;
        ActivateStatus st = ActivateLicenseKeyOnline(hb, mismatchCandidateKey, licDir, licPath, activeKey, reboundProof);
        if (st == ActivateStatus::Ok && reboundProof) {
            SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            ConPrint(TR("  [OK] License automatically refreshed for this PC!\n\n",
                        "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xB2\xD1\x82\xD0\xBE\xD0\xBC\xD0\xB0\xD1\x82\xD0\xB8\xD1\x87\xD0\xB5\xD1\x81\xD0\xBA\xD0\xB8 \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB0 \xD0\xB4\xD0\xBB\xD1\x8F \xD1\x8D\xD1\x82\xD0\xBE\xD0\xB3\xD0\xBE \xD0\x9F\xD0\x9A!\n\n"));
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            outAuth.licensed = true;
            outAuth.licenseKey = activeKey;
            return reboundProof;
        }
        if (st == ActivateStatus::Revoked) {
            wasRevoked = true;
            DeleteLicenseReceiptAllSlots();
            PrintActivationError(st);
        } else if (st == ActivateStatus::NetworkError || st == ActivateStatus::ServerError || st == ActivateStatus::RateLimited) {
            // Preserve local receipt so the user can reconnect without losing their key
            PrintActivationError(st);
            if (nonInteractive) return std::nullopt;
        } else {
            PrintActivationError(st);
        }
    }

    // Check persisted RSA-2048 revocation/transfer tombstone even after local license slots were wiped
    if (!wasRevoked) {
        std::string tombKey, tombVerdict;
        if (LoadAnyLocalRevocationTombstone(licDir, hb, tombKey, tombVerdict)) {
            wasRevoked = true;
            PrintRevocationBlockMessage(tombVerdict);
        }
    }

    // If a previously saved license was revoked/transferred, allow entering a replacement key (block Test Drive)
    if (wasRevoked) {
        if (nonInteractive) return std::nullopt;
        ConPrint(TR("  You can paste a new CR1M-XXXX-XXXX-XXXX license key below, or type EXIT.\n",
                    "  \xD0\x92\xD1\x8B \xD0\xBC\xD0\xBE\xD0\xB6\xD0\xB5\xD1\x82\xD0\xB5 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD0\xB8\xD1\x82\xD1\x8C \xD0\xBD\xD0\xBE\xD0\xB2\xD1\x8B\xD0\xB9 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 CR1M-XXXX-XXXX-XXXX \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD0\xB2\xD0\xB5\xD1\x81\xD1\x82\xD0\xB8 EXIT.\n"));
        for (;;) {
            ConPrint(TR("\n  Paste your CR1M-XXXX-XXXX-XXXX License Key (or type EXIT): ",
                        "\n  \xD0\x92\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 CR1M-XXXX-XXXX-XXXX (\xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 EXIT): "));
            std::string inKey;
            if (!std::getline(std::cin, inKey)) return std::nullopt;
            std::string trimmed = Trim(inKey);
            if (trimmed.empty()) continue;
            std::string up = ToUpperAscii(trimmed);
            if (up == "EXIT" || trimmed == "\xD0\x92\xD0\xAB\xD0\xA5\xD0\x9E\xD0\x94" ||
                trimmed == "\xD0\xB2\xD1\x8B\xD1\x85\xD0\xBE\xD0\xB4") {
                return std::nullopt;
            }
            std::string normKey = NormalizeLicenseKeyPaste(trimmed);
            if (!IsValidLicenseKeyFormat(normKey)) {
                PrintActivationError(ActivateStatus::InvalidFormat);
                continue;
            }
            if (!ConfirmSpooferBeforeBind(hb, nonInteractive)) continue;
            ConPrint(TR("  [*] Activating license key online...\n",
                        "  [*] \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBE\xD0\xBD\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD...\n"));
            std::optional<AuthProof> proof;
            ActivateStatus st = ActivateLicenseKeyOnline(hb, normKey, licDir, licPath, activeKey, proof);
            if (st == ActivateStatus::Ok && proof) {
                SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                ConPrint(TR("  [OK] License activated & bound to this PC! Future launches work offline.\n\n",
                            "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBA \xD1\x8D\xD1\x82\xD0\xBE\xD0\xBC\xD1\x83 \xD0\x9F\xD0\x9A! \xD0\x94\xD0\xB0\xD0\xBB\xD1\x8C\xD1\x88\xD0\xB5 \xD1\x80\xD0\xB0\xD0\xB1\xD0\xBE\xD1\x82\xD0\xB0\xD0\xB5\xD1\x82 \xD0\xBE\xD1\x84\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD.\n\n"));
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                outAuth.licensed = true;
                outAuth.licenseKey = activeKey;
                return proof;
            }
            PrintActivationError(st);
        }
    }

    bool spoofBlocked = hb.spoof.hasTrialBlockFlag();
    // Read-only peek (0 D1 writes) until the user chooses Test Drive and patches succeed
    ServerTrialStatus srvTrial = QueryServerTrialPeek(hb);
    uint64_t localUsed = LoadLocalTrialUsedSeconds(outAuth.trialKeyId);
    if (!hb.physTrialId.empty() && hb.physTrialId != outAuth.trialKeyId) {
        localUsed = std::max(localUsed, LoadLocalTrialUsedSeconds(hb.physTrialId));
    }
    uint64_t mergedUsed = std::max(srvTrial.usedSeconds, localUsed);
    if (mergedUsed > TRIAL_BUDGET_SECONDS) mergedUsed = TRIAL_BUDGET_SECONDS;
    if (srvTrial.networkOk && localUsed > srvTrial.usedSeconds && localUsed > 0 && !srvTrial.blockedByIpLimit) {
        SyncServerTrialUsageEx(hb, "", mergedUsed, false, nullptr, 1500, 2000);
    }
    if (srvTrial.networkOk && mergedUsed > 0 && !srvTrial.blockedByIpLimit) {
        SaveLocalTrialUsedSeconds(outAuth.trialKeyId, mergedUsed);
    }

    uint64_t sysWall = GetUnixUtcSeconds();
    bool trialOffline = !srvTrial.networkOk;
    bool trialBlocked = spoofBlocked || trialOffline || srvTrial.updateRequired;
    uint64_t remaining = (srvTrial.expired || mergedUsed >= TRIAL_BUDGET_SECONDS)
        ? 0ULL
        : (TRIAL_BUDGET_SECONDS - mergedUsed);

    if (remaining > 0 && !trialBlocked) {
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        ConPrint(TR("\n  [!] NO LICENSE FOUND: 15 MINUTE FREE TEST DRIVE AVAILABLE\n",
                    "\n  [!] \xD0\x9B\xD0\x98\xD0\xA6\xD0\x95\xD0\x9D\xD0\x97\xD0\x98\xD0\xAF \xD0\x9D\xD0\x95 \xD0\x9D\xD0\x90\xD0\x99\xD0\x94\xD0\x95\xD0\x9D\xD0\x90: \xD0\x94\xD0\x9E\xD0\xA1\xD0\xA2\xD0\xA3\xD0\x9F\xD0\x95\xD0\x9D \xD0\x91\xD0\x95\xD0\xA1\xD0\x9F\xD0\x9B\xD0\x90\xD0\xA2\xD0\x9D\xD0\xAB\xD0\x99 \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92 (15 \xD0\x9C\xD0\x98\xD0\x9D)\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        {
            std::ostringstream os;
            os << TR("  Test Drive Time Remaining : ",
                     "  \xD0\x9E\xD1\x81\xD1\x82\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD1\x82\xD0\xB5\xD1\x81\xD1\x82 \xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0      : ")
               << std::setw(2) << std::setfill('0') << (remaining / 60) << ":"
               << std::setw(2) << std::setfill('0') << (remaining % 60)
               << TR(" (15:00 max)\n", " (\xD0\xBC\xD0\xB0\xD0\xBA\xD1\x81. 15:00)\n");
            ConPrint(os.str());
        }
        ConPrint(TR("  Get a full license key at : https://cr1m.net/buy\n"
                    "  Note: This same CR1M Pro.exe unlocks full lifetime mode once activated (no separate download).\n",
                    "  \xD0\x9F\xD0\xBE\xD0\xBB\xD1\x83\xD1\x87\xD0\xB8\xD1\x82\xD1\x8C \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8    : https://cr1m.net/buy\n"
                    "  \xD0\x9F\xD1\x80\xD0\xB8\xD0\xBC\xD0\xB5\xD1\x87\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5: \xD1\x8D\xD1\x82\xD0\xBE\xD1\x82 \xD0\xB6\xD0\xB5 CR1M Pro.exe \xD1\x80\xD0\xB0\xD0\xB7\xD0\xB1\xD0\xBB\xD0\xBE\xD0\xBA\xD0\xB8\xD1\x80\xD1\x83\xD0\xB5\xD1\x82 \xD0\xBF\xD0\xBE\xD0\xBB\xD0\xBD\xD1\x83\xD1\x8E \xD0\xB2\xD0\xB5\xD1\x80\xD1\x81\xD0\xB8\xD1\x8E (\xD0\xBE\xD1\x82\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB9 \xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB \xD0\xBD\xD0\xB5 \xD0\xBD\xD1\x83\xD0\xB6\xD0\xB5\xD0\xBD).\n"));

        if (!nonInteractive) {
            for (;;) {
                ConPrint(TR("\n  Press [ENTER] for Free Test Drive, paste your CR1M-XXXX-XXXX-XXXX key, or type EXIT: ",
                            "\n  \xD0\x9D\xD0\xB0\xD0\xB6\xD0\xBC\xD0\xB8\xD1\x82\xD0\xB5 [ENTER] \xD0\xB4\xD0\xBB\xD1\x8F \xD1\x82\xD0\xB5\xD1\x81\xD1\x82 \xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0, \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 CR1M-XXXX-XXXX-XXXX \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 EXIT: "));
                std::string line;
                if (!std::getline(std::cin, line)) return std::nullopt;
                std::string trimmed = Trim(line);
                if (trimmed.empty()) break;

                std::string up = ToUpperAscii(trimmed);
                if (up == "EXIT" || trimmed == "\xD0\x92\xD0\xAB\xD0\xA5\xD0\x9E\xD0\x94" ||
                    trimmed == "\xD0\xB2\xD1\x8B\xD1\x85\xD0\xBE\xD0\xB4") {
                    return std::nullopt;
                }

                std::string normKey = NormalizeLicenseKeyPaste(trimmed);
                if (!IsValidLicenseKeyFormat(normKey)) {
                    PrintActivationError(ActivateStatus::InvalidFormat);
                    continue;
                }
                if (!ConfirmSpooferBeforeBind(hb, nonInteractive)) continue;

                ConPrint(TR("  [*] Activating license key online...\n",
                            "  [*] \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBE\xD0\xBD\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD...\n"));
                std::optional<AuthProof> proof;
                ActivateStatus st = ActivateLicenseKeyOnline(hb, normKey, licDir, licPath, activeKey, proof);
                if (st == ActivateStatus::Ok && proof) {
                    SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                    ConPrint(TR("  [OK] License activated & bound to this PC! Future launches work offline.\n\n",
                                "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBA \xD1\x8D\xD1\x82\xD0\xBE\xD0\xBC\xD1\x83 \xD0\x9F\xD0\x9A! \xD0\x94\xD0\xB0\xD0\xBB\xD1\x8C\xD1\x88\xD0\xB5 \xD1\x80\xD0\xB0\xD0\xB1\xD0\xBE\xD1\x82\xD0\xB0\xD0\xB5\xD1\x82 \xD0\xBE\xD1\x84\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD.\n\n"));
                    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                    outAuth.licensed = true;
                    outAuth.licenseKey = activeKey;
                    return proof;
                }
                PrintActivationError(st);
            }
        }

        auto trialProof = ActivateTrialTokenFromPub();
        if (!trialProof) return std::nullopt;
        outAuth.trialActive = true;
        outAuth.trialUsedSec = mergedUsed;
        outAuth.trialRemainingSec = remaining;
        outAuth.maxWallSec = sysWall;
        outAuth.firstWallSec = sysWall;
        return trialProof;
    }

    SignedReleaseManifest requiredOtaRel{};
    bool requiredOtaAvailable = false;
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
    bool locallyExhausted = (localUsed >= TRIAL_BUDGET_SECONDS) ||
                            (srvTrial.expired && !srvTrial.blockedByIpLimit && !srvTrial.blockedByRevokedLicense);
    if (srvTrial.updateRequired) {
        ConPrint(TR("\n  [!] UPDATE REQUIRED FOR FREE TEST DRIVE\n",
                    "\n  [!] \xD0\xA2\xD0\xA0\xD0\x95\xD0\x91\xD0\xA3\xD0\x95\xD0\xA2\xD0\xA1\xD0\xAF \xD0\x9E\xD0\x91\xD0\x9D\xD0\x9E\xD0\x92\xD0\x9B\xD0\x95\xD0\x9D\xD0\x98\xD0\x95 \xD0\x94\xD0\x9B\xD0\xAF \xD0\x91\xD0\x95\xD0\xA1\xD0\x9F\xD0\x9B\xD0\x90\xD0\xA2\xD0\x9D\xD0\x9E\xD0\x93\xD0\x9E \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92\xD0\x90\n"));
        SetColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
        StartAsyncOtaUpdateCheck();
        requiredOtaAvailable = TryConsumeVerifiedOtaUpdate(requiredOtaRel, 1500u);
        if (requiredOtaAvailable) {
            ConPrint(TR("      Verified update ready: CR1M Pro Mod v",
                        "      \xD0\x9F\xD0\xBE\xD0\xB4\xD0\xBF\xD0\xB8\xD1\x81\xD0\xB0\xD0\xBD\xD0\xBD\xD0\xBE\xD0\xB5 \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xB3\xD0\xBE\xD1\x82\xD0\xBE\xD0\xB2\xD0\xBE: CR1M Pro Mod v") +
                     requiredOtaRel.version + "\n");
            ConPrint(TR("      Press U + ENTER to update automatically now, or paste a license key below.\n",
                        "      \xD0\x9D\xD0\xB0\xD0\xB6\xD0\xBC\xD0\xB8\xD1\x82\xD0\xB5 U + ENTER \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xB0\xD0\xB2\xD1\x82\xD0\xBE\xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5.\n"));
        } else {
            ConPrint(TR("      Download the latest CR1M Pro.zip at https://cr1m.net/buy or paste your license key below.\n",
                        "      \xD0\xA1\xD0\xBA\xD0\xB0\xD1\x87\xD0\xB0\xD0\xB9\xD1\x82\xD0\xB5 \xD1\x81\xD0\xB2\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xB9 CR1M Pro.zip \xD0\xBD\xD0\xB0 https://cr1m.net/buy \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5.\n"));
        }
    } else if (srvTrial.blockedByIpLimit) {
        ConPrint(TR("\n  [!] NETWORK TEST DRIVE DEVICE LIMIT REACHED: LICENSE ACTIVATION REQUIRED\n",
                    "\n  [!] \xD0\x94\xD0\x9E\xD0\xA1\xD0\xA2\xD0\x98\xD0\x93\xD0\x9D\xD0\xA3\xD0\xA2 \xD0\x9B\xD0\x98\xD0\x9C\xD0\x98\xD0\xA2 \xD0\xA3\xD0\xA1\xD0\xA2\xD0\xA0\xD0\x9E\xD0\x99\xD0\xA1\xD0\xA2\xD0\x92 \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92\xD0\x90 \xD0\x92 \xD0\xAD\xD0\xA2\xD0\x9E\xD0\x99 \xD0\xA1\xD0\x95\xD0\xA2\xD0\x98\n"));
        ConPrint(TR("      This network already used the maximum Free Test Drive sessions for this period.\n"
                    "      Activate a lifetime license key below or purchase at https://cr1m.net/buy.\n",
                    "      \xD0\x92 \xD1\x8D\xD1\x82\xD0\xBE\xD0\xB9 \xD1\x81\xD0\xB5\xD1\x82\xD0\xB8 \xD1\x83\xD0\xB6\xD0\xB5 \xD0\xB8\xD1\x81\xD0\xBF\xD0\xBE\xD0\xBB\xD1\x8C\xD0\xB7\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD \xD0\xBB\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82 \xD0\xB1\xD0\xB5\xD1\x81\xD0\xBF\xD0\xBB\xD0\xB0\xD1\x82\xD0\xBD\xD1\x8B\xD1\x85 \xD1\x81\xD0\xB5\xD1\x81\xD1\x81\xD0\xB8\xD0\xB9 \xD0\xB7\xD0\xB0 \xD1\x8D\xD1\x82\xD0\xBE\xD1\x82 \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB8\xD0\xBE\xD0\xB4.\n"
                    "      \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBE\xD0\xB1\xD1\x80\xD0\xB5\xD1\x82\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 https://cr1m.net/buy.\n"));
    } else if (srvTrial.blockedByRevokedLicense) {
        ConPrint(TR("\n  [!] TEST DRIVE UNAVAILABLE ON REVOKED LICENSE HARDWARE\n",
                    "\n  [!] \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92 \xD0\x9D\xD0\x95\xD0\x94\xD0\x9E\xD0\xA1\xD0\xA2\xD0\xA3\xD0\x9F\xD0\x95\xD0\x9D \xD0\x9D\xD0\x90 \xD0\xAD\xD0\xA2\xD0\x9E\xD0\x9C \xD0\x9F\xD0\x9A\n"));
        ConPrint(TR("      Paste a valid replacement license key below or contact support@cr1m.net.\n",
                    "      \xD0\x92\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xB4\xD0\xB5\xD0\xB9\xD1\x81\xD1\x82\xD0\xB2\xD1\x83\xD1\x8E\xD1\x89\xD0\xB8\xD0\xB9 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBD\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x88\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 support@cr1m.net.\n"));
    } else if (trialOffline && !locallyExhausted) {
        if (srvTrial.httpCode == 429) {
            ConPrint(TR("\n  [!] TOO MANY TRIAL REQUESTS FROM THIS NETWORK: PLEASE WAIT 1 MINUTE\n",
                        "\n  [!] \xD0\xA1\xD0\x9B\xD0\x98\xD0\xA8\xD0\x9A\xD0\x9E\xD0\x9C \xD0\x9C\xD0\x9D\xD0\x9E\xD0\x93\xD0\x9E \xD0\x97\xD0\x90\xD0\x9F\xD0\xA0\xD0\x9E\xD0\xA1\xD0\x9E\xD0\x92 \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92\xD0\x90: \xD0\x9F\xD0\x9E\xD0\x94\xD0\x9E\xD0\x96\xD0\x94\xD0\x98\xD0\xA2\xD0\x95 1 \xD0\x9C\xD0\x98\xD0\x9D\xD0\xA3\xD0\xA2\xD0\xA3\n"));
            ConPrint(TR("      Wait a moment and retry, or paste your license key below.\n",
                        "      \xD0\x9F\xD0\xBE\xD0\xB4\xD0\xBE\xD0\xB6\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82\xD1\x83 \xD0\xB8 \xD0\xBF\xD0\xBE\xD0\xB2\xD1\x82\xD0\xBE\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5.\n"));
        } else if (srvTrial.httpCode >= 500) {
            ConPrint(TR("\n  [!] TRIAL SERVER TEMPORARILY UNAVAILABLE: PLEASE TRY AGAIN IN A MOMENT\n",
                        "\n  [!] \xD0\xA1\xD0\x95\xD0\xA0\xD0\x92\xD0\x95\xD0\xA0 \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92\xD0\x90 \xD0\x92\xD0\xA0\xD0\x95\xD0\x9C\xD0\x95\xD0\x9D\xD0\x9D\xD0\x9E \xD0\x9D\xD0\x95\xD0\x94\xD0\x9E\xD0\xA1\xD0\xA2\xD0\xA3\xD0\x9F\xD0\x95\xD0\x9D: \xD0\x9F\xD0\x9E\xD0\x92\xD0\xA2\xD0\x9E\xD0\xA0\xD0\x98\xD0\xA2\xD0\x95 \xD0\x9F\xD0\x9E\xD0\x97\xD0\x96\xD0\x95\n"));
            ConPrint(TR("      Please retry in a few seconds, or paste your license key below.\n",
                        "      \xD0\x9F\xD0\xBE\xD0\xBF\xD1\x80\xD0\xBE\xD0\xB1\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 \xD1\x87\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7 \xD0\xBD\xD0\xB5\xD1\x81\xD0\xBA\xD0\xBE\xD0\xBB\xD1\x8C\xD0\xBA\xD0\xBE \xD1\x81\xD0\xB5\xD0\xBA\xD1\x83\xD0\xBD\xD0\xB4 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5.\n"));
        } else {
            ConPrint(TR("\n  [!] INTERNET CONNECTION REQUIRED TO START FREE TEST DRIVE\n",
                        "\n  [!] \xD0\x94\xD0\x9B\xD0\xAF \xD0\x97\xD0\x90\xD0\x9F\xD0\xA3\xD0\xA1\xD0\x9A\xD0\x90 \xD0\x91\xD0\x95\xD0\xA1\xD0\x9F\xD0\x9B\xD0\x90\xD0\xA2\xD0\x9D\xD0\x9E\xD0\x93\xD0\x9E \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92\xD0\x90 \xD0\x9D\xD0\xA3\xD0\x96\xD0\x95\xD0\x9D \xD0\x98\xD0\x9D\xD0\xA2\xD0\x95\xD0\xA0\xD0\x9D\xD0\x95\xD0\xA2\n"));
            ConPrint(TR("      Connect to the internet (cr1m.net) to verify your 15 minute trial, or paste your license key below.\n",
                        "      \xD0\x9F\xD0\xBE\xD0\xB4\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB8\xD1\x82\xD0\xB5\xD1\x81\xD1\x8C \xD0\xBA \xD0\xB8\xD0\xBD\xD1\x82\xD0\xB5\xD1\x80\xD0\xBD\xD0\xB5\xD1\x82\xD1\x83 (cr1m.net) \xD0\xB4\xD0\xBB\xD1\x8F \xD1\x82\xD0\xB5\xD1\x81\xD1\x82 \xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5.\n"));
        }
    } else if (spoofBlocked && !locallyExhausted) {
        ConPrint(TR("\n  [!] TEST DRIVE BLOCKED (HWID SPOOFER OR FIRMWARE SMBIOS READ FAILURE): LICENSE ACTIVATION REQUIRED\n",
                    "\n  [!] \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92 \xD0\x97\xD0\x90\xD0\x91\xD0\x9B\xD0\x9E\xD0\x9A\xD0\x98\xD0\xA0\xD0\x9E\xD0\x92\xD0\x90\xD0\x9D (\xD0\xA1\xD0\x9F\xD0\xA3\xD0\xA4\xD0\x95\xD0\xA0 \xD0\x98\xD0\x9B\xD0\x98 \xD0\x9E\xD0\xA8\xD0\x98\xD0\x91\xD0\x9A\xD0\x90 SMBIOS): \xD0\xA2\xD0\xA0\xD0\x95\xD0\x91\xD0\xA3\xD0\x95\xD0\xA2\xD0\xA1\xD0\xAF \xD0\x9B\xD0\x98\xD0\xA6\xD0\x95\xD0\x9D\xD0\x97\xD0\x98\xD0\xAF\n"));
    } else if (trialJustEnded) {
        HWND hCon = GetConsoleWindow();
        if (hCon) { ShowWindow(hCon, SW_RESTORE); SetForegroundWindow(hCon); }
        SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
        ConPrint(TR("\n  [!] 15 MINUTE FREE TEST DRIVE ENDED: ALL MOD EFFECTS STOPPED\n",
                    "\n  [!] 15 \xD0\x9C\xD0\x98\xD0\x9D\xD0\xA3\xD0\xA2\xD0\x9D\xD0\xAB\xD0\x99 \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92 \xD0\x97\xD0\x90\xD0\x92\xD0\x95\xD0\xA0\xD0\xA8\xD0\x81\xD0\x9D: \xD0\x92\xD0\xA1\xD0\x95 \xD0\xAD\xD0\xA4\xD0\xA4\xD0\x95\xD0\x9A\xD0\xA2\xD0\xAB \xD0\x9E\xD0\xA2\xD0\x9A\xD0\x9B\xD0\xAE\xD0\xA7\xD0\x95\xD0\x9D\xD0\xAB\n"));
        SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        ConPrint(TR("  Your game stays running safely at stock 60 FPS so you can finish your match.\n"
                    "  Restart Blitz anytime (press R below) for stock settings, or activate a license to unlock right now.\n",
                    "  \xD0\x98\xD0\xB3\xD1\x80\xD0\xB0 \xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD1\x91\xD1\x82\xD1\x81\xD1\x8F \xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x89\xD0\xB5\xD0\xBD\xD0\xBD\xD0\xBE\xD0\xB9 \xD0\xBD\xD0\xB0 60 FPS, \xD1\x87\xD1\x82\xD0\xBE\xD0\xB1\xD1\x8B \xD0\xB2\xD1\x8B \xD0\xBC\xD0\xBE\xD0\xB3\xD0\xBB\xD0\xB8 \xD0\xB4\xD0\xBE\xD0\xB8\xD0\xB3\xD1\x80\xD0\xB0\xD1\x82\xD1\x8C \xD0\xB1\xD0\xBE\xD0\xB9.\n"
                    "  \xD0\x9D\xD0\xB0\xD0\xB6\xD0\xBC\xD0\xB8\xD1\x82\xD0\xB5 R \xD0\xBD\xD0\xB8\xD0\xB6\xD0\xB5 \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD0\xBA\xD0\xB0 \xD0\xB2 \xD0\xBE\xD0\xB1\xD1\x8B\xD1\x87\xD0\xBD\xD1\x8B\xD0\xB9 \xD1\x80\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBC \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8.\n"));
    } else {
        ConPrint(TR("\n  [!] 15 MINUTE FREE TEST DRIVE EXPIRED: LICENSE ACTIVATION REQUIRED\n",
                    "\n  [!] 15 \xD0\x9C\xD0\x98\xD0\x9D\xD0\xA3\xD0\xA2\xD0\x9D\xD0\xAB\xD0\x99 \xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2 \xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92 \xD0\x97\xD0\x90\xD0\x92\xD0\x95\xD0\xA0\xD0\xA8\xD0\x81\xD0\x9D: \xD0\xA2\xD0\xA0\xD0\x95\xD0\x91\xD0\xA3\xD0\x95\xD0\xA2\xD0\xA1\xD0\xAF \xD0\x90\xD0\x9A\xD0\xA2\xD0\x98\xD0\x92\xD0\x90\xD0\xA6\xD0\x98\xD0\xAF \xD0\x9B\xD0\x98\xD0\xA6\xD0\x95\xD0\x9D\xD0\x97\xD0\x98\xD0\x98\n"));
    }
    SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
    ConPrint(TR("  Get your license key at: https://cr1m.net/buy\n"
                "  Note: This same CR1M Pro.exe unlocks full lifetime mode once activated (no separate download).\n",
                "  \xD0\x9F\xD0\xBE\xD0\xBB\xD1\x83\xD1\x87\xD0\xB8\xD1\x82\xD1\x8C \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBC\xD0\xBE\xD0\xB6\xD0\xBD\xD0\xBE \xD0\xBD\xD0\xB0: https://cr1m.net/buy\n"
                "  \xD0\x9F\xD1\x80\xD0\xB8\xD0\xBC\xD0\xB5\xD1\x87\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5: \xD1\x8D\xD1\x82\xD0\xBE\xD1\x82 \xD0\xB6\xD0\xB5 CR1M Pro.exe \xD1\x80\xD0\xB0\xD0\xB7\xD0\xB1\xD0\xBB\xD0\xBE\xD0\xBA\xD0\xB8\xD1\x80\xD1\x83\xD0\xB5\xD1\x82 \xD0\xBF\xD0\xBE\xD0\xBB\xD0\xBD\xD1\x83\xD1\x8E \xD0\xB2\xD0\xB5\xD1\x80\xD1\x81\xD0\xB8\xD1\x8E (\xD0\xBE\xD1\x82\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB9 \xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB \xD0\xBD\xD0\xB5 \xD0\xBD\xD1\x83\xD0\xB6\xD0\xB5\xD0\xBD).\n"));

    if (nonInteractive) return std::nullopt;

    auto findRunningBlitz = [&](std::string& outStore, DWORD& outPid, ClientInventory& outInv) -> bool {
        outInv = DiscoverClients();
        if (trialStoreHint == "MSSTORE" && outInv.pidMs) { outStore = "MSSTORE"; outPid = outInv.pidMs; return true; }
        if (trialStoreHint == "STEAM" && outInv.pidSteam) { outStore = "STEAM"; outPid = outInv.pidSteam; return true; }
        if (trialStoreHint == "WGC" && outInv.pidWgc) { outStore = "WGC"; outPid = outInv.pidWgc; return true; }
        if (outInv.pidMs) { outStore = "MSSTORE"; outPid = outInv.pidMs; return true; }
        if (outInv.pidSteam) { outStore = "STEAM"; outPid = outInv.pidSteam; return true; }
        if (outInv.pidWgc) { outStore = "WGC"; outPid = outInv.pidWgc; return true; }
        outStore.clear();
        outPid = 0;
        return false;
    };

    for (;;) {
        std::string runStore;
        DWORD runPid = 0;
        ClientInventory runInv{};
        bool blitzRunning = findRunningBlitz(runStore, runPid, runInv);
        if (requiredOtaAvailable) {
            ConPrint(TR("\n  Press U + ENTER to update automatically now, paste your CR1M-XXXX-XXXX-XXXX key, or EXIT: ",
                        "\n  \xD0\x9D\xD0\xB0\xD0\xB6\xD0\xBC\xD0\xB8\xD1\x82\xD0\xB5 U + ENTER \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBE\xD0\xB1\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F, \xD0\xB2\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 CR1M-XXXX-XXXX-XXXX \xD0\xB8\xD0\xBB\xD0\xB8 EXIT: "));
        } else if (blitzRunning) {
            ConPrint(TR("\n  Paste your CR1M-XXXX-XXXX-XXXX License Key, type R to restart Blitz cleanly, or EXIT: ",
                        "\n  \xD0\x92\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 CR1M-XXXX-XXXX-XXXX, \xD0\xB2\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 R (\xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD1\x82\xD0\xB8\xD1\x82\xD1\x8C Blitz) \xD0\xB8\xD0\xBB\xD0\xB8 EXIT: "));
        } else {
            ConPrint(TR("\n  Paste your CR1M-XXXX-XXXX-XXXX License Key (or type EXIT): ",
                        "\n  \xD0\x92\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 CR1M-XXXX-XXXX-XXXX (\xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xB2\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 EXIT): "));
        }
        std::string inKey;
        if (!std::getline(std::cin, inKey)) return std::nullopt;
        std::string trimmed = Trim(inKey);
        if (trimmed.empty()) continue;

        std::string up = ToUpperAscii(trimmed);
        if (up == "EXIT" || trimmed == "\xD0\x92\xD0\xAB\xD0\xA5\xD0\x9E\xD0\x94" ||
            trimmed == "\xD0\xB2\xD1\x8B\xD1\x85\xD0\xBE\xD0\xB4") {
            return std::nullopt;
        }
        if (requiredOtaAvailable && (up == "U" || trimmed == "\xD0\x93" || trimmed == "\xD0\xB3")) {
            if (singleInstMutex && *singleInstMutex) {
                CloseHandle(*singleInstMutex);
                *singleInstMutex = NULL;
            }
            if (PerformVerifiedOtaUpdate(requiredOtaRel)) {
                outAuth.otaLaunched = true;
                return std::nullopt;
            }
            requiredOtaAvailable = false;
            continue;
        }
        if (up == "R" || trimmed == "\xD0\x9A" || trimmed == "\xD0\xBA") {
            if (!findRunningBlitz(runStore, runPid, runInv)) {
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                ConPrint(TR("  [i] World of Tanks Blitz is not currently running.\n",
                            "  [i] World of Tanks Blitz \xD1\x81\xD0\xB5\xD0\xB9\xD1\x87\xD0\xB0\xD1\x81 \xD0\xBD\xD0\xB5 \xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x89\xD0\xB5\xD0\xBD.\n"));
                SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
                continue;
            }
            std::wstring fallbackExe;
            HANDLE hQuery = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, runPid);
            if (hQuery) {
                wchar_t exeBuf[MAX_PATH * 2]{};
                DWORD exeLen = static_cast<DWORD>(sizeof(exeBuf) / sizeof(exeBuf[0]));
                if (QueryFullProcessImageNameW(hQuery, 0, exeBuf, &exeLen) && exeLen > 0) {
                    fallbackExe.assign(exeBuf, exeLen);
                }
                CloseHandle(hQuery);
            }
            ConPrint(TR("  [*] Restarting ", "  [*] \xD0\x9F\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD0\xBA ") + runStore +
                     TR(" Blitz cleanly in stock mode...\n",
                        " Blitz \xD0\xB2 \xD0\xBE\xD0\xB1\xD1\x8B\xD1\x87\xD0\xBD\xD0\xBE\xD0\xBC \xD1\x80\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBC\xD0\xB5...\n"));
            HANDLE dummyH = NULL;
            if (TerminateAndRelaunchClient(runStore, runPid, dummyH, runInv, false, nullptr, fallbackExe)) {
                SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                ConPrint(TR("  [OK] World of Tanks Blitz restarted cleanly in stock vanilla mode.\n",
                            "  [OK] World of Tanks Blitz \xD1\x87\xD0\xB8\xD1\x81\xD1\x82\xD0\xBE \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x89\xD0\xB5\xD0\xBD \xD0\xB2 \xD0\xBE\xD0\xB1\xD1\x8B\xD1\x87\xD0\xBD\xD0\xBE\xD0\xBC \xD1\x80\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBC\xD0\xB5.\n"));
            } else {
                SetColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
                ConPrint(TR("  [!] Could not auto-relaunch Blitz — please start it manually.\n",
                            "  [!] \xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD1\x82\xD0\xB8\xD1\x82\xD1\x8C Blitz \xD0\xB0\xD0\xB2\xD1\x82\xD0\xBE\xD0\xBC\xD0\xB0\xD1\x82\xD0\xB8\xD1\x87\xD0\xB5\xD1\x81\xD0\xBA\xD0\xB8 \xE2\x80\x94 \xD0\xB7\xD0\xB0\xD0\xBF\xD1\x83\xD1\x81\xD1\x82\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xB2\xD1\x80\xD1\x83\xD1\x87\xD0\xBD\xD1\x83\xD1\x8E.\n"));
            }
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            continue;
        }

        std::string normKey = NormalizeLicenseKeyPaste(trimmed);
        if (!IsValidLicenseKeyFormat(normKey)) {
            PrintActivationError(ActivateStatus::InvalidFormat);
            continue;
        }
        if (!ConfirmSpooferBeforeBind(hb, nonInteractive)) continue;

        ConPrint(TR("  [*] Activating license key online...\n",
                    "  [*] \xD0\x90\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB0\xD1\x86\xD0\xB8\xD1\x8F \xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB0 \xD0\xBB\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD0\xB8 \xD0\xBE\xD0\xBD\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD...\n"));
        std::optional<AuthProof> proof;
        ActivateStatus st = ActivateLicenseKeyOnline(hb, normKey, licDir, licPath, activeKey, proof);
        if (st == ActivateStatus::Ok && proof) {
            SetColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            ConPrint(TR("  [OK] License activated & bound to this PC! Future launches work offline.\n\n",
                        "  [OK] \xD0\x9B\xD0\xB8\xD1\x86\xD0\xB5\xD0\xBD\xD0\xB7\xD0\xB8\xD1\x8F \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD1\x8F\xD0\xB7\xD0\xB0\xD0\xBD\xD0\xB0 \xD0\xBA \xD1\x8D\xD1\x82\xD0\xBE\xD0\xBC\xD1\x83 \xD0\x9F\xD0\x9A! \xD0\x94\xD0\xB0\xD0\xBB\xD1\x8C\xD1\x88\xD0\xB5 \xD1\x80\xD0\xB0\xD0\xB1\xD0\xBE\xD1\x82\xD0\xB0\xD0\xB5\xD1\x82 \xD0\xBE\xD1\x84\xD0\xBB\xD0\xB0\xD0\xB9\xD0\xBD.\n\n"));
            SetColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
            outAuth.licensed = true;
            outAuth.licenseKey = activeKey;
            return proof;
        }
        PrintActivationError(st);
    }
}

} // namespace cr1m
