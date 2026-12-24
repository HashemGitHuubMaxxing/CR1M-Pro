// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/trial.hpp"
#include "cr1m/auth.hpp"
#include "cr1m/util.hpp"
#include <algorithm>
#include <cstdlib>
#include <string>

namespace cr1m {

namespace {

std::string GetLocalTrialStatePath() {
    return GetAppDataBaseDir() + "\\trial.state";
}

std::string ComputeTrialStateTag(const std::string& trialKeyId, uint64_t usedSeconds) {
    std::string mat = "CR1M_TRIAL_STATE_V1|" + trialKeyId + "|" + std::to_string(usedSeconds);
    BYTE hash[32]{};
    bool ok = ComputeSha256Bytes(mat.data(), mat.size(), hash);
    WipeStr(mat);
    if (!ok) return "";
    std::string hex = BytesToLowerHex(hash, 16);
    SecureZeroMemory(hash, sizeof(hash));
    return hex;
}

uint64_t ParseTrialStateRecord(const std::string& trialKeyId, const std::string& raw) {
    std::string clean = Trim(raw);
    if (clean.rfind("v1|", 0) != 0) return 0;
    size_t sep = clean.find('|', 3);
    if (sep == std::string::npos) return 0;
    std::string secStr = clean.substr(3, sep - 3);
    std::string tagStr = clean.substr(sep + 1);
    if (secStr.empty() || secStr.size() > 10 || tagStr.size() != 32) return 0;
    for (char c : secStr) {
        if (c < '0' || c > '9') return 0;
    }
    uint64_t used = std::strtoull(secStr.c_str(), nullptr, 10);
    if (used > TRIAL_BUDGET_SECONDS) used = TRIAL_BUDGET_SECONDS;
    std::string expectedTag = ComputeTrialStateTag(trialKeyId, used);
    if (expectedTag.empty() || !CtEqualStr(tagStr, expectedTag)) return 0;
    return used;
}

std::string BuildLegacyHashArrayJson(const std::vector<std::string>& hashes) {
    std::string out = "[";
    for (size_t i = 0; i < hashes.size(); ++i) {
        if (i) out += ",";
        out += "\"" + JsonEscape(hashes[i]) + "\"";
    }
    out += "]";
    return out;
}

bool ParseServerTrialJson(const std::string& resp, ServerTrialStatus& st) {
    bool apiOk = false;
    uint64_t used = 0, rem = 0, srvUtc = 0;
    bool exp = false;
    bool settled = false;
    bool ipLimited = false;
    bool revokedBlock = false;
    std::string sid;
    if (!JsonExtractBoolField(resp, "ok", apiOk) || !apiOk) return false;
    if (!JsonExtractUint64Field(resp, "usedSeconds", used)) return false;
    JsonExtractUint64Field(resp, "remainingSeconds", rem);
    JsonExtractUint64Field(resp, "serverUtc", srvUtc);
    JsonExtractBoolField(resp, "expired", exp);
    JsonExtractBoolField(resp, "settledUnclean", settled);
    JsonExtractBoolField(resp, "blockedByIpLimit", ipLimited);
    JsonExtractBoolField(resp, "blockedByRevokedLicense", revokedBlock);
    JsonExtractStringField(resp, "sessionId", sid);

    if (used > TRIAL_BUDGET_SECONDS) used = TRIAL_BUDGET_SECONDS;
    uint64_t calcRem = (used >= TRIAL_BUDGET_SECONDS) ? 0ULL : (TRIAL_BUDGET_SECONDS - used);

    st.networkOk = true;
    st.usedSeconds = used;
    st.remainingSeconds = exp ? 0ULL : std::min(calcRem, rem > 0 ? rem : calcRem);
    st.serverUtc = srvUtc;
    st.expired = exp || (st.remainingSeconds == 0);
    st.settledUnclean = settled;
    st.blockedByIpLimit = ipLimited;
    st.blockedByRevokedLicense = revokedBlock;
    st.sessionId = sid;
    return true;
}

ServerTrialStatus QueryServerTrialStartWithMode(const HwidBundle& hb, const char* mode,
                                                PersistentHttpsClient* client = nullptr) {
    ServerTrialStatus st{};
    std::string coreHash;
    if (!ComputeCoreHwidHash(hb, coreHash)) return st;
    std::vector<std::string> legacyHashes;
    ComputeLegacyHwidHashes(hb, legacyHashes);

    std::string reqBody = "{\"hwidHash\":\"" + JsonEscape(coreHash) +
                          "\",\"mode\":\"" + JsonEscape(mode) + "\"";
    if (hb.usedMachineGuidFallback) {
        reqBody += ",\"fallbackHwid\":true";
    }
    if (!legacyHashes.empty()) {
        reqBody += ",\"legacyHwidHash\":\"" + JsonEscape(legacyHashes[0]) + "\"";
        reqBody += ",\"legacyHwidHashes\":" + BuildLegacyHashArrayJson(legacyHashes);
    }
    reqBody += "}";
    WipeStr(coreHash);

    DWORD httpCode = 0;
    std::string resp;
    auto doPost = [&]() -> bool {
        return client
            ? client->postJson(CR1M_API_HOST_W, L"/api/trial/start", reqBody, 4000, 5000, httpCode, resp)
            : HttpsPostJson(CR1M_API_HOST_W, L"/api/trial/start", reqBody, 4000, 5000, httpCode, resp);
    };
    bool got = doPost();
    if (!got || httpCode >= 500) {
        Sleep(250);
        got = doPost();
    }
    WipeStr(reqBody);
    st.httpCode = got ? httpCode : 0;
    if (got && httpCode == 426) {
        st.updateRequired = true;
        return st;
    }
    if (!got || httpCode != 200) return st;
    ParseServerTrialJson(resp, st);
    return st;
}

} // namespace

uint64_t GetUnixUtcSeconds() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER ui{};
    ui.LowPart  = ft.dwLowDateTime;
    ui.HighPart = ft.dwHighDateTime;
    constexpr uint64_t EPOCH_DIFF = 11644473600ULL;
    uint64_t sec = ui.QuadPart / 10000000ULL;
    return (sec > EPOCH_DIFF) ? (sec - EPOCH_DIFF) : 0;
}

uint64_t LoadLocalTrialUsedSeconds(const std::string& trialKeyId) {
    if (trialKeyId.empty()) return 0;
    uint64_t best = 0;
    std::string raw;
    if (ReadFileUtf8W(Utf8ToWide(GetLocalTrialStatePath()), raw)) {
        best = std::max(best, ParseTrialStateRecord(trialKeyId, raw));
    }
    std::string regRaw;
    if (ReadRegCr1mStringW(L"TrialState", regRaw)) {
        best = std::max(best, ParseTrialStateRecord(trialKeyId, regRaw));
    }
    return best;
}

void SaveLocalTrialUsedSeconds(const std::string& trialKeyId, uint64_t usedSeconds) {
    if (trialKeyId.empty()) return;
    if (usedSeconds > TRIAL_BUDGET_SECONDS) usedSeconds = TRIAL_BUDGET_SECONDS;
    uint64_t prev = LoadLocalTrialUsedSeconds(trialKeyId);
    if (prev > usedSeconds) usedSeconds = prev;
    std::string tag = ComputeTrialStateTag(trialKeyId, usedSeconds);
    if (tag.empty()) return;
    std::string dir = GetAppDataBaseDir();
    std::string content = "v1|" + std::to_string(usedSeconds) + "|" + tag;
    SaveLicenseKeyAtomic(dir, GetLocalTrialStatePath(), content + "\n");
    WriteRegCr1mStringW(L"TrialState", content);
}

ServerTrialStatus QueryServerTrialPeek(const HwidBundle& hb) {
    return QueryServerTrialStartWithMode(hb, "peek");
}

ServerTrialStatus BeginServerTrialSession(const HwidBundle& hb, PersistentHttpsClient* client) {
    return QueryServerTrialStartWithMode(hb, "begin", client);
}

ServerTrialStatus QueryServerTrialStart(const HwidBundle& hb) {
    return QueryServerTrialPeek(hb);
}

ServerTrialStatus SyncServerTrialUsageEx(const HwidBundle& hb,
                                         const std::string& sessionId,
                                         uint64_t usedSeconds,
                                         bool endSession,
                                         PersistentHttpsClient* client,
                                         DWORD connectMs,
                                         DWORD rwMs) {
    ServerTrialStatus st{};
    if (usedSeconds > TRIAL_BUDGET_SECONDS) usedSeconds = TRIAL_BUDGET_SECONDS;
    std::string coreHash;
    if (!ComputeCoreHwidHash(hb, coreHash)) return st;
    std::vector<std::string> legacyHashes;
    ComputeLegacyHwidHashes(hb, legacyHashes);

    std::string reqBody = "{\"hwidHash\":\"" + JsonEscape(coreHash) +
                          "\",\"usedSeconds\":" + std::to_string(usedSeconds);
    if (!sessionId.empty()) {
        reqBody += ",\"sessionId\":\"" + JsonEscape(sessionId) + "\"";
    }
    if (endSession) {
        reqBody += ",\"end\":true";
    }
    if (!legacyHashes.empty()) {
        reqBody += ",\"legacyHwidHash\":\"" + JsonEscape(legacyHashes[0]) + "\"";
        reqBody += ",\"legacyHwidHashes\":" + BuildLegacyHashArrayJson(legacyHashes);
    }
    reqBody += "}";
    WipeStr(coreHash);

    DWORD httpCode = 0;
    std::string resp;
    bool got = client
        ? client->postJson(CR1M_API_HOST_W, L"/api/trial/sync", reqBody, connectMs, rwMs, httpCode, resp)
        : HttpsPostJson(CR1M_API_HOST_W, L"/api/trial/sync", reqBody, connectMs, rwMs, httpCode, resp);
    WipeStr(reqBody);
    st.httpCode = got ? httpCode : 0;
    if (!got || httpCode != 200) return st;
    ParseServerTrialJson(resp, st);
    return st;
}

bool SyncServerTrialUsage(const HwidBundle& hb, uint64_t usedSeconds,
                          DWORD connectMs, DWORD rwMs) {
    ServerTrialStatus st = SyncServerTrialUsageEx(hb, "", usedSeconds, false, nullptr, connectMs, rwMs);
    return st.networkOk;
}

std::optional<AuthProof> ActivateTrialTokenFromPub() {
    uint64_t pubHash = detail::ComputeFnv1a64(std::span<const uint8_t>(detail::kRsaPubBlob));
    if (pubHash != (detail::kExpPubX ^ detail::kPubMask)) {
        return std::nullopt;
    }
    return AuthProof(pubHash ^ detail::kTrialSalt, true, 12ULL);
}

} // namespace cr1m
