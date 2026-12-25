// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/build_config.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace cr1m {

void WipeStr(std::string& s);
void WipeWStr(std::wstring& s);

std::string  StripWhitespace(const std::string& s);
std::string  Trim(const std::string& s);
std::string  ToUpperAscii(std::string s);
std::string  WideToUtf8(const std::wstring& w);
std::wstring Utf8ToWide(const std::string& s);
std::string  JsonEscape(const std::string& s);
std::string  GetEnvVarUtf8(const std::string& name);

void CreateDirW(const std::wstring& dir);
bool ReadFileUtf8W(const std::wstring& path, std::string& out);
bool WriteFileUtf8W(const std::wstring& path, const std::string& data);
bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out, bool& exists);
bool SaveLicenseKeyAtomic(const std::string& licDir, const std::string& licPath, const std::string& content);

std::string CleanKeyPaste(const std::string& raw);
std::string GetAppDataBaseDir();
std::string GetLocalAppDataBaseDir();
std::string GetProgramDataBaseDir();
bool        ReadRegCr1mStringW(const std::wstring& valName, std::string& outVal);
bool        WriteRegCr1mStringW(const std::wstring& valName, const std::string& val);
void        DeleteRegCr1mValueW(const std::wstring& valName);
bool        IsPathInTempDirW(const std::wstring& path);
bool        IsRunningFromTempZipW();

void PurgeLegacyDebugLogs();
void SetColor(WORD attr);
void AcquireHighResTimerPeriod();
void ReleaseHighResTimerPeriod();
bool RelaunchSelfWithArgs(const std::wstring& args, bool withConsole);
bool RelaunchSelfForTrialEnded(const std::string& cliLang = "",
                               const std::string& trialStore = "",
                               bool preserveCli = false);

std::string BytesToLowerHex(const BYTE* b, size_t n);
std::string BytesToUpperHex(const BYTE* b, size_t n);
bool        HexDecode(const std::string& hex, std::vector<BYTE>& out);
bool        CtEqualStr(const std::string& a, const std::string& b);

bool        IsValidLicenseKeyChar(char c);
bool        IsValidLicenseKeyFormat(const std::string& key);
std::string NormalizeLicenseKeyPaste(const std::string& raw);
std::string MaskLicenseKeyForDisplay(const std::string& key);

bool JsonFindValueStart(const std::string& json, const std::string& key, size_t& outPos);
bool JsonExtractStringField(const std::string& json, const std::string& key, std::string& outVal);
bool JsonExtractBoolField(const std::string& json, const std::string& key, bool& outVal);
bool JsonExtractUint64Field(const std::string& json, const std::string& key, uint64_t& outVal);

} // namespace cr1m
