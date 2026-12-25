// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include "cr1m/build_config.hpp"
#include <string>

namespace cr1m {

enum class UiLang {
    EN = 0,
    RU = 1,
    FR = 2,
    TR = 3,
    AR = 4,
    PL = 5
};

UiLang      GetUiLang();
void        SetUiLang(UiLang lang);
bool        IsRu();
const char* UiLangToCode(UiLang lang);
UiLang      UiLangFromCode(const std::string& code, UiLang fallback = UiLang::EN);
bool        IsValidExplicitLangCode(const std::string& code);

inline std::string Tr(const char* en, const char* ru) {
    return IsRu() ? std::string(ru) : std::string(en);
}

#define TR(en, ru) ::cr1m::Tr(en, ru)

void SetHeadlessSilentConsole(bool silent);
void ResetStdoutInteractiveCache();
bool IsInteractiveStdout();
void ConPrint(const std::string& utf8);
void ConClearInteractiveScreen();

struct VpnAdapterSample {
    uint32_t ifType = 0;          // IF_TYPE_* (e.g., 23=PPP, 53=PROP_VIRTUAL, 131=TUNNEL, 6=ETHERNET)
    bool operUp = false;
    bool hasUnicastIp = false;    // Non-loopback, non-link-local unicast IP
    bool hasDefaultRoute = false; // Holds 0.0.0.0/0, split 0.0.0.0/1+128.0.0.0/1, ::/0, or ::/1+8000::/1
    bool hasGateway = false;
    std::string friendlyName;
    std::string description;
};

bool   IsVpnAdapterMatch(const VpnAdapterSample& sample);
bool   DetectActiveVpn();

bool   DetectRussianOsLocale();
UiLang DetectOsLocaleLang();
UiLang MapCountryCodeToLang(const std::string& iso2Country, UiLang osFallback = UiLang::EN);

void ResolveUiLanguageSilent(const std::string& cfgLang,
                             const std::string& cliLang,
                             bool resetLang,
                             const std::string& cachedCountry = "",
                             bool vpnActive = false);
void SaveAndApplyUiLanguage(UiLang lang);
void ResolveUiLanguage(const std::string& cfgLang,
                       const std::string& cliLang,
                       bool resetLang,
                       bool nonInteractive);

} // namespace cr1m
