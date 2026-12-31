// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/build_config.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cr1m {

// Hardware free local installation identity (DPAPI protected ECDSA P-256 keypair).
// Never reads motherboard, CPU, disk, or GPU serials.
struct InstallIdentity {
    std::string installId;              // 64 lower hex chars = SHA256("CR1M_INSTALL_V1|" + dpopPubHex)
    std::string dpopPubHex;             // 130 lower hex chars = "04" || X(32B) || Y(32B)
    std::vector<uint8_t> dpopPrivBlob;  // CNG BCRYPT_ECCPRIVATE_BLOB (8B header + 96B key material)
    bool ephemeral = false;             // True if DPAPI/storage unavailable; still works in memory

    InstallIdentity() = default;
    ~InstallIdentity() noexcept { clear(); }
    InstallIdentity(const InstallIdentity&) = default;
    InstallIdentity(InstallIdentity&& other) noexcept;
    InstallIdentity& operator=(const InstallIdentity& other);
    InstallIdentity& operator=(InstallIdentity&& other) noexcept;

    void clear() noexcept;
    [[nodiscard]] bool isValid() const noexcept;
};

bool GenerateRandomHex(size_t byteCount, std::string& outLowerHex);
std::string FormatUtcIso8601Now();

bool GenerateFreshInstallIdentity(InstallIdentity& outId);
bool DeriveInstallIdentityFromPrivBlob(const std::vector<uint8_t>& privBlob, InstallIdentity& outId);

bool DpapiProtectInstallBlob(const std::vector<uint8_t>& plain, std::vector<uint8_t>& outCipher);
bool DpapiUnprotectInstallBlob(const std::vector<uint8_t>& cipher, std::vector<uint8_t>& outPlain);

bool LoadOrCreateInstallIdentity(InstallIdentity& outId, const std::string& customDirOverride = "");

std::string BuildDpopCanonicalMessage(const std::string& path,
                                      const std::string& licenseKey,
                                      const std::string& installId,
                                      const std::string& sessionId,
                                      const std::string& nonce,
                                      const std::string& clientTsUtc);

bool SignDpopRequest(const InstallIdentity& id,
                     const std::string& path,
                     const std::string& licenseKey,
                     const std::string& sessionId,
                     const std::string& nonce,
                     const std::string& clientTsUtc,
                     std::string& outSigHex);

bool VerifyDpopSignatureWithPubHex(const std::string& dpopPubHex,
                                   const std::string& canonicalMessage,
                                   const std::string& sigHex);

} // namespace cr1m
