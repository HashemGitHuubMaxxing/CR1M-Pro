// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/install_identity.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/util.hpp"
#include <wincrypt.h>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace cr1m {

namespace {

inline constexpr const char* kDpapiEntropy = "CR1M-DPOP-ID-V1";
inline constexpr const char* kIdFilePrefix = "CR1M-ID-V1|";
inline constexpr size_t kEccPrivBlobExpectedSize = sizeof(BCRYPT_ECCKEY_BLOB) + 96u;
inline constexpr size_t kEccPubBlobExpectedSize  = sizeof(BCRYPT_ECCKEY_BLOB) + 64u;

std::mutex gProcessIdentityMu;
InstallIdentity gProcessIdentityCache;

bool EncodeProtectedIdentitySlot(const std::vector<uint8_t>& privBlob, std::string& outText) {
    outText.clear();
    std::vector<uint8_t> cipher;
    if (!DpapiProtectInstallBlob(privBlob, cipher) || cipher.empty()) return false;
    outText = std::string(kIdFilePrefix) + BytesToLowerHex(cipher.data(), cipher.size());
    SecureZeroMemory(cipher.data(), cipher.size());
    return true;
}

bool TryDecodeProtectedIdentitySlot(const std::string& slotText, InstallIdentity& outId) {
    std::string clean = StripWhitespace(slotText);
    const size_t prefixLen = std::strlen(kIdFilePrefix);
    if (clean.size() <= prefixLen + 32 || clean.compare(0, prefixLen, kIdFilePrefix) != 0) {
        return false;
    }
    std::vector<BYTE> cipher;
    if (!HexDecode(clean.substr(prefixLen), cipher) || cipher.empty()) {
        return false;
    }
    std::vector<uint8_t> plain;
    bool ok = DpapiUnprotectInstallBlob(cipher, plain);
    SecureZeroMemory(cipher.data(), cipher.size());
    if (!ok) return false;

    bool derived = DeriveInstallIdentityFromPrivBlob(plain, outId);
    if (!plain.empty()) SecureZeroMemory(plain.data(), plain.size());
    return derived;
}

bool SaveProtectedIdentityAllSlots(const std::string& encodedSlot, const std::string& customDirOverride) {
    if (encodedSlot.empty()) return false;
    if (!customDirOverride.empty()) {
        return SaveLicenseKeyAtomic(customDirOverride, customDirOverride + "\\install.id", encodedSlot);
    }

    bool anyOk = false;
    auto syncFile = [&](const std::string& dir) {
        if (dir.empty()) return;
        std::string path = dir + "\\install.id";
        std::string cur;
        if (ReadFileUtf8W(Utf8ToWide(path), cur) && StripWhitespace(cur) == encodedSlot) {
            anyOk = true;
            return;
        }
        if (SaveLicenseKeyAtomic(dir, path, encodedSlot)) anyOk = true;
    };

    std::string appDir = GetAppDataBaseDir();
    syncFile(appDir);

    std::string localDir = GetLocalAppDataBaseDir();
    if (!localDir.empty() && localDir != appDir) {
        syncFile(localDir);
    }

    std::string curReg;
    if (ReadRegCr1mStringW(L"InstallIdentity", curReg) && StripWhitespace(curReg) == encodedSlot) {
        anyOk = true;
    } else if (WriteRegCr1mStringW(L"InstallIdentity", encodedSlot)) {
        anyOk = true;
    }

    std::string progDir = GetProgramDataBaseDir();
    if (!progDir.empty() && progDir != appDir && progDir != localDir) {
        syncFile(progDir);
    }
    return anyOk;
}

} // namespace

InstallIdentity::InstallIdentity(InstallIdentity&& other) noexcept
    : installId(std::move(other.installId)),
      dpopPubHex(std::move(other.dpopPubHex)),
      dpopPrivBlob(std::move(other.dpopPrivBlob)),
      ephemeral(other.ephemeral) {
    other.ephemeral = false;
}

InstallIdentity& InstallIdentity::operator=(const InstallIdentity& other) {
    if (this != &other) {
        clear();
        installId = other.installId;
        dpopPubHex = other.dpopPubHex;
        dpopPrivBlob = other.dpopPrivBlob;
        ephemeral = other.ephemeral;
    }
    return *this;
}

InstallIdentity& InstallIdentity::operator=(InstallIdentity&& other) noexcept {
    if (this != &other) {
        clear();
        installId = std::move(other.installId);
        dpopPubHex = std::move(other.dpopPubHex);
        dpopPrivBlob = std::move(other.dpopPrivBlob);
        ephemeral = other.ephemeral;
        other.ephemeral = false;
    }
    return *this;
}

void InstallIdentity::clear() noexcept {
    if (!dpopPrivBlob.empty()) {
        SecureZeroMemory(dpopPrivBlob.data(), dpopPrivBlob.size());
        dpopPrivBlob.clear();
    }
    WipeStr(installId);
    WipeStr(dpopPubHex);
    ephemeral = false;
}

bool InstallIdentity::isValid() const noexcept {
    return installId.size() == 64 &&
           dpopPubHex.size() == 130 &&
           dpopPubHex[0] == '0' && dpopPubHex[1] == '4' &&
           dpopPrivBlob.size() == kEccPrivBlobExpectedSize;
}

bool GenerateRandomHex(size_t byteCount, std::string& outLowerHex) {
    outLowerHex.clear();
    if (byteCount == 0 || byteCount > 256) return false;
    std::vector<BYTE> buf(byteCount, 0);
    if (!BCRYPT_SUCCESS(BCryptGenRandom(NULL, buf.data(), static_cast<ULONG>(buf.size()),
                                        BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
        return false;
    }
    outLowerHex = BytesToLowerHex(buf.data(), buf.size());
    SecureZeroMemory(buf.data(), buf.size());
    return outLowerHex.size() == byteCount * 2;
}

std::string FormatUtcIso8601Now() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02uT%02u:%02u:%02uZ",
                  static_cast<unsigned>(st.wYear),
                  static_cast<unsigned>(st.wMonth),
                  static_cast<unsigned>(st.wDay),
                  static_cast<unsigned>(st.wHour),
                  static_cast<unsigned>(st.wMinute),
                  static_cast<unsigned>(st.wSecond));
    return std::string(buf);
}

bool DeriveInstallIdentityFromPrivBlob(const std::vector<uint8_t>& privBlob, InstallIdentity& outId) {
    outId.clear();
    if (privBlob.size() != kEccPrivBlobExpectedSize) return false;

    BCRYPT_ECCKEY_BLOB hdr{};
    std::memcpy(&hdr, privBlob.data(), sizeof(hdr));
    if (hdr.dwMagic != BCRYPT_ECDSA_PRIVATE_P256_MAGIC || hdr.cbKey != 32u) {
        return false;
    }

    uint8_t uncompressedPub[65]{};
    uncompressedPub[0] = 0x04;
    std::memcpy(uncompressedPub + 1, privBlob.data() + sizeof(BCRYPT_ECCKEY_BLOB), 64u);

    std::string pubHex = BytesToLowerHex(uncompressedPub, sizeof(uncompressedPub));
    SecureZeroMemory(uncompressedPub, sizeof(uncompressedPub));
    if (pubHex.size() != 130) return false;

    std::string idInput = "CR1M_INSTALL_V1|" + pubHex;
    BYTE digest[32]{};
    bool hashOk = ComputeSha256Bytes(idInput.data(), idInput.size(), digest);
    WipeStr(idInput);
    if (!hashOk) return false;

    outId.installId = BytesToLowerHex(digest, sizeof(digest));
    SecureZeroMemory(digest, sizeof(digest));
    outId.dpopPubHex = std::move(pubHex);
    outId.dpopPrivBlob = privBlob;
    outId.ephemeral = false;
    return outId.isValid();
}

bool GenerateFreshInstallIdentity(InstallIdentity& outId) {
    outId.clear();
    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0))) {
        return false;
    }
    bool ok = false;
    if (BCRYPT_SUCCESS(BCryptGenerateKeyPair(hAlg, &hKey, 256, 0)) &&
        BCRYPT_SUCCESS(BCryptFinalizeKeyPair(hKey, 0))) {
        ULONG cbBlob = 0;
        if (BCRYPT_SUCCESS(BCryptExportKey(hKey, NULL, BCRYPT_ECCPRIVATE_BLOB, NULL, 0, &cbBlob, 0)) &&
            cbBlob == kEccPrivBlobExpectedSize) {
            std::vector<uint8_t> privBlob(cbBlob, 0);
            ULONG cbWritten = 0;
            if (BCRYPT_SUCCESS(BCryptExportKey(hKey, NULL, BCRYPT_ECCPRIVATE_BLOB,
                                               privBlob.data(), cbBlob, &cbWritten, 0)) &&
                cbWritten == kEccPrivBlobExpectedSize) {
                ok = DeriveInstallIdentityFromPrivBlob(privBlob, outId);
            }
            SecureZeroMemory(privBlob.data(), privBlob.size());
        }
    }
    if (hKey) BCryptDestroyKey(hKey);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

bool DpapiProtectInstallBlob(const std::vector<uint8_t>& plain, std::vector<uint8_t>& outCipher) {
    outCipher.clear();
    if (plain.empty()) return false;

    DATA_BLOB inBlob{};
    inBlob.pbData = const_cast<BYTE*>(plain.data());
    inBlob.cbData = static_cast<DWORD>(plain.size());

    DATA_BLOB entBlob{};
    entBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kDpapiEntropy));
    entBlob.cbData = static_cast<DWORD>(std::strlen(kDpapiEntropy));

    DATA_BLOB outBlob{};
    BOOL ok = CryptProtectData(&inBlob,
                               L"CR1M Pro Install Identity",
                               &entBlob,
                               NULL,
                               NULL,
                               CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN,
                               &outBlob);
    if (!ok || !outBlob.pbData || outBlob.cbData == 0) {
        if (outBlob.pbData) LocalFree(outBlob.pbData);
        return false;
    }

    outCipher.assign(outBlob.pbData, outBlob.pbData + outBlob.cbData);
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return true;
}

bool DpapiUnprotectInstallBlob(const std::vector<uint8_t>& cipher, std::vector<uint8_t>& outPlain) {
    outPlain.clear();
    if (cipher.empty()) return false;

    DATA_BLOB inBlob{};
    inBlob.pbData = const_cast<BYTE*>(cipher.data());
    inBlob.cbData = static_cast<DWORD>(cipher.size());

    DATA_BLOB entBlob{};
    entBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kDpapiEntropy));
    entBlob.cbData = static_cast<DWORD>(std::strlen(kDpapiEntropy));

    DATA_BLOB outBlob{};
    BOOL ok = CryptUnprotectData(&inBlob,
                                 NULL,
                                 &entBlob,
                                 NULL,
                                 NULL,
                                 CRYPTPROTECT_UI_FORBIDDEN,
                                 &outBlob);
    if (!ok || !outBlob.pbData || outBlob.cbData == 0) {
        if (outBlob.pbData) LocalFree(outBlob.pbData);
        return false;
    }

    outPlain.assign(outBlob.pbData, outBlob.pbData + outBlob.cbData);
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return true;
}

bool LoadOrCreateInstallIdentity(InstallIdentity& outId, const std::string& customDirOverride) {
    outId.clear();

    // Process-wide cache for default storage ensures every subsystem in the same process
    // shares the exact same ECDSA P-256 installId (critical when DPAPI falls back to ephemeral RAM).
    if (customDirOverride.empty()) {
        std::lock_guard<std::mutex> lk(gProcessIdentityMu);
        if (gProcessIdentityCache.isValid()) {
            outId = gProcessIdentityCache;
            return true;
        }
    }

    auto cacheIfDefault = [&](const InstallIdentity& id) {
        if (customDirOverride.empty() && id.isValid()) {
            std::lock_guard<std::mutex> lk(gProcessIdentityMu);
            if (!gProcessIdentityCache.isValid()) {
                gProcessIdentityCache = id;
            }
        }
    };

    auto tryFileSlot = [&](const std::string& path, std::string& outRaw) -> bool {
        if (path.empty()) return false;
        std::string txt;
        if (!ReadFileUtf8W(Utf8ToWide(path), txt) || txt.empty()) return false;
        if (TryDecodeProtectedIdentitySlot(txt, outId)) {
            outRaw = StripWhitespace(txt);
            return true;
        }
        return false;
    };

    std::string loadedRaw;
    if (!customDirOverride.empty()) {
        if (tryFileSlot(customDirOverride + "\\install.id", loadedRaw)) {
            return true;
        }
    } else {
        std::string appDir = GetAppDataBaseDir();
        std::string localDir = GetLocalAppDataBaseDir();
        std::string progDir = GetProgramDataBaseDir();

        bool loaded = tryFileSlot(appDir + "\\install.id", loadedRaw);
        if (!loaded && !localDir.empty() && localDir != appDir) {
            loaded = tryFileSlot(localDir + "\\install.id", loadedRaw);
        }
        if (!loaded) {
            std::string regVal;
            if (ReadRegCr1mStringW(L"InstallIdentity", regVal) &&
                TryDecodeProtectedIdentitySlot(regVal, outId)) {
                loadedRaw = StripWhitespace(regVal);
                loaded = true;
            }
        }
        if (!loaded && !progDir.empty() && progDir != appDir && progDir != localDir) {
            loaded = tryFileSlot(progDir + "\\install.id", loadedRaw);
        }
        if (loaded) {
            // Heal any missing redundant slots silently
            SaveProtectedIdentityAllSlots(loadedRaw, "");
            cacheIfDefault(outId);
            return true;
        }
    }

    if (!GenerateFreshInstallIdentity(outId)) {
        return false;
    }

    std::string encoded;
    if (EncodeProtectedIdentitySlot(outId.dpopPrivBlob, encoded)) {
        bool saved = SaveProtectedIdentityAllSlots(encoded, customDirOverride);
        outId.ephemeral = !saved;
    } else {
        // Broken DPAPI service: never lock out a real buyer; keep ephemeral session identity in RAM
        outId.ephemeral = true;
    }
    if (outId.isValid()) {
        cacheIfDefault(outId);
        return true;
    }
    return false;
}

std::string BuildDpopCanonicalMessage(const std::string& path,
                                      const std::string& licenseKey,
                                      const std::string& installId,
                                      const std::string& sessionId,
                                      const std::string& nonce,
                                      const std::string& clientTsUtc) {
    return "CR1M-DPOP-V1|" + path + "|" + licenseKey + "|" + installId + "|" +
           sessionId + "|" + nonce + "|" + clientTsUtc;
}

bool SignDpopRequest(const InstallIdentity& id,
                     const std::string& path,
                     const std::string& licenseKey,
                     const std::string& sessionId,
                     const std::string& nonce,
                     const std::string& clientTsUtc,
                     std::string& outSigHex) {
    outSigHex.clear();
    if (!id.isValid()) return false;

    std::string canonical = BuildDpopCanonicalMessage(path, licenseKey, id.installId, sessionId, nonce, clientTsUtc);
    BYTE digest[32]{};
    bool hashOk = ComputeSha256Bytes(canonical.data(), canonical.size(), digest);
    WipeStr(canonical);
    if (!hashOk) return false;

    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0))) {
        SecureZeroMemory(digest, sizeof(digest));
        return false;
    }

    bool ok = false;
    std::vector<uint8_t> privCopy = id.dpopPrivBlob;
    if (BCRYPT_SUCCESS(BCryptImportKeyPair(hAlg, NULL, BCRYPT_ECCPRIVATE_BLOB, &hKey,
                                           privCopy.data(), static_cast<ULONG>(privCopy.size()), 0))) {
        BYTE sig[64]{};
        ULONG sigLen = 0;
        if (BCRYPT_SUCCESS(BCryptSignHash(hKey, NULL, digest, sizeof(digest),
                                          sig, sizeof(sig), &sigLen, 0)) &&
            sigLen == 64u) {
            outSigHex = BytesToLowerHex(sig, sizeof(sig));
            ok = (outSigHex.size() == 128u);
        }
        SecureZeroMemory(sig, sizeof(sig));
    }

    if (!privCopy.empty()) SecureZeroMemory(privCopy.data(), privCopy.size());
    SecureZeroMemory(digest, sizeof(digest));
    if (hKey) BCryptDestroyKey(hKey);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

bool VerifyDpopSignatureWithPubHex(const std::string& dpopPubHex,
                                   const std::string& canonicalMessage,
                                   const std::string& sigHex) {
    if (dpopPubHex.size() != 130 || sigHex.size() != 128) return false;
    std::vector<BYTE> pubRaw, sigRaw;
    if (!HexDecode(dpopPubHex, pubRaw) || pubRaw.size() != 65 || pubRaw[0] != 0x04) return false;
    if (!HexDecode(sigHex, sigRaw) || sigRaw.size() != 64) return false;

    BYTE digest[32]{};
    if (!ComputeSha256Bytes(canonicalMessage.data(), canonicalMessage.size(), digest)) return false;

    std::vector<uint8_t> pubBlob(kEccPubBlobExpectedSize, 0);
    BCRYPT_ECCKEY_BLOB hdr{};
    hdr.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    hdr.cbKey = 32u;
    std::memcpy(pubBlob.data(), &hdr, sizeof(hdr));
    std::memcpy(pubBlob.data() + sizeof(hdr), pubRaw.data() + 1, 64u);

    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    bool ok = false;
    if (BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0))) {
        if (BCRYPT_SUCCESS(BCryptImportKeyPair(hAlg, NULL, BCRYPT_ECCPUBLIC_BLOB, &hKey,
                                               pubBlob.data(), static_cast<ULONG>(pubBlob.size()), 0))) {
            ok = BCRYPT_SUCCESS(BCryptVerifySignature(hKey, NULL, digest, sizeof(digest),
                                                      sigRaw.data(), static_cast<ULONG>(sigRaw.size()), 0));
            BCryptDestroyKey(hKey);
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
    }
    SecureZeroMemory(digest, sizeof(digest));
    return ok;
}

} // namespace cr1m
