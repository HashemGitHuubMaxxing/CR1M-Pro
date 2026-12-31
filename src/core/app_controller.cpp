// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#include "cr1m/app_controller.hpp"
#include "cr1m/patcher.hpp"
#include "cr1m/util.hpp"
#include "cr1m/win_runtime.hpp"

#include <objbase.h>
#include <algorithm>
#include <cstring>
#include <sstream>

namespace cr1m {

namespace {

const char* AppPhaseName(AppPhase p) {
    switch (p) {
        case AppPhase::Initializing:      return "Initializing";
        case AppPhase::Ready:             return "Ready";
        case AppPhase::Launching:         return "Launching";
        case AppPhase::Patching:          return "Patching";
        case AppPhase::Active:            return "Active";
        case AppPhase::AttentionRequired: return "AttentionRequired";
        case AppPhase::Updating:          return "Updating";
    }
    return "Ready";
}

const char* AuthStateName(AuthProbeState s) {
    switch (s) {
        case AuthProbeState::Licensed:            return "Licensed";
        case AuthProbeState::PaidCooldown:        return "PaidCooldown";
        case AuthProbeState::PaidTransfersLocked: return "PaidTransfersLocked";
        case AuthProbeState::PaidOffline:         return "PaidOffline";
        case AuthProbeState::TrialAvailable:      return "TrialAvailable";
        case AuthProbeState::TrialExpired:        return "TrialExpired";
        case AuthProbeState::TrialOffline:        return "TrialOffline";
        case AuthProbeState::TrialRateLimited:    return "TrialRateLimited";
        case AuthProbeState::TrialServerError:    return "TrialServerError";
        case AuthProbeState::TrialIpLimit:        return "TrialIpLimit";
        case AuthProbeState::TrialRevokedHw:      return "TrialRevokedHw";
        case AuthProbeState::TrialSpoofBlocked:   return "TrialSpoofBlocked";
        case AuthProbeState::UpdateRequired:      return "UpdateRequired";
        case AuthProbeState::LicenseRevoked:      return "LicenseRevoked";
    }
    return "TrialOffline";
}

const char* BannerKindName(BannerKind b) {
    switch (b) {
        case BannerKind::None:              return "None";
        case BannerKind::Info:              return "Info";
        case BannerKind::Warning:           return "Warning";
        case BannerKind::Error:             return "Error";
        case BannerKind::TempZipTip:        return "TempZipTip";
        case BannerKind::SpooferConfirm:    return "SpooferConfirm";
        case BannerKind::RelaunchTip:       return "RelaunchTip";
        case BannerKind::VrrFixPrompt:      return "VrrFixPrompt";
        case BannerKind::OtaConfirm:        return "OtaConfirm";
        case BannerKind::ClassicCmdConfirm: return "ClassicCmdConfirm";
        case BannerKind::LicenseKeyInfo:    return "LicenseKeyInfo";
    }
    return "None";
}

std::string StorePrettyName(const std::string& store) {
    if (store == "MSSTORE") return "MS Store";
    if (store == "STEAM")   return "Steam";
    if (store == "WGC")     return "WGC";
    return store;
}

const char* Pick6(UiLang lang,
                  const char* en,
                  const char* ru,
                  const char* fr,
                  const char* tr,
                  const char* ar,
                  const char* pl) {
    switch (lang) {
        case UiLang::RU: return ru;
        case UiLang::FR: return fr;
        case UiLang::TR: return tr;
        case UiLang::AR: return ar;
        case UiLang::PL: return pl;
        default:         return en;
    }
}

std::string ActivateErrorMessage(ActivateStatus st, UiLang lang, uint64_t retryAfterSec = 0) {
    switch (st) {
        case ActivateStatus::InvalidFormat:
            return Pick6(lang,
                "Invalid format (expected CR1M-XXXX-XXXX-XXXX)",
                "Неверный формат (ожидается CR1M-XXXX-XXXX-XXXX)",
                "Format invalide (attendu CR1M-XXXX-XXXX-XXXX)",
                "Geçersiz format (beklenen CR1M-XXXX-XXXX-XXXX)",
                "صيغة غير صالحة (المطلوب CR1M-XXXX-XXXX-XXXX)",
                "Nieprawidłowy format (oczekiwano CR1M-XXXX-XXXX-XXXX)");
        case ActivateStatus::NotFound:
            return Pick6(lang,
                "License key not found. Check for typos.",
                "Ключ не найден. Проверьте опечатки.",
                "Clé introuvable. Vérifiez la saisie.",
                "Lisans anahtarı bulunamadı. Yazımı kontrol edin.",
                "لم يتم العثور على المفتاح. تحقق من الكتابة.",
                "Nie znaleziono klucza. Sprawdź pisownię.");
        case ActivateStatus::SwitchCooldown: {
            std::string waitStr;
            if (retryAfterSec > 0) {
                uint64_t hrs = retryAfterSec / 3600ULL;
                uint64_t mins = (retryAfterSec % 3600ULL + 59ULL) / 60ULL;
                if (mins == 60ULL) { ++hrs; mins = 0; }
                waitStr = (hrs > 0)
                    ? (std::to_string(hrs) + "h " + std::to_string(mins) + "m")
                    : (std::to_string(mins > 0 ? mins : 1ULL) + "m");
            } else {
                waitStr = "24h";
            }
            std::string en = "Key moved recently. Wait " + waitStr + " to switch PC (support@cr1m.net).";
            std::string ru = "Ключ недавно перенесён. Пауза " + waitStr + " (support@cr1m.net).";
            std::string fr = "Clé déplacée récemment. Patientez " + waitStr + " (support@cr1m.net).";
            std::string tr = "Anahtar yakın zamanda taşındı. " + waitStr + " bekleyin (support@cr1m.net).";
            std::string ar = "تم نقل المفتاح مؤخراً. انتظر " + waitStr + " (support@cr1m.net).";
            std::string pl = "Klucz niedawno przeniesiony. Odczekaj " + waitStr + " (support@cr1m.net).";
            return Pick6(lang, en.c_str(), ru.c_str(), fr.c_str(), tr.c_str(), ar.c_str(), pl.c_str());
        }
        case ActivateStatus::TransfersLocked:
            return Pick6(lang,
                "PC transfers locked for leak protection. Email support@cr1m.net.",
                "Перенос на новый ПК временно закрыт (защита от утечки). Пишите: support@cr1m.net.",
                "Transferts verrouillés (protection anti-fuite). Écrivez à support@cr1m.net.",
                "Sızıntı koruması nedeniyle PC aktarımı kilitli. Yazın: support@cr1m.net.",
                "تم قفل نقل الأجهزة للحماية من التسريب. راسل support@cr1m.net.",
                "Przenoszenie na nowe PC zablokowane (ochrona). Napisz: support@cr1m.net.");
        case ActivateStatus::HwidMismatch:
            return Pick6(lang,
                "Key currently active on another PC (support@cr1m.net).",
                "Ключ сейчас активен на другом ПК (support@cr1m.net).",
                "Clé actuellement active sur un autre PC (support@cr1m.net).",
                "Anahtar başka bir bilgisayarda aktif (support@cr1m.net).",
                "المفتاح نشط حالياً على جهاز آخر (support@cr1m.net).",
                "Klucz jest aktywny na innym PC (support@cr1m.net).");
        case ActivateStatus::Revoked:
            return Pick6(lang,
                "License key has been revoked (support@cr1m.net).",
                "Ключ отозван (support@cr1m.net).",
                "Clé révoquée (support@cr1m.net).",
                "Lisans anahtarı iptal edildi (support@cr1m.net).",
                "تم إلغاء مفتاح الترخيص (support@cr1m.net).",
                "Klucz licencyjny został unieważniony (support@cr1m.net).");
        case ActivateStatus::RateLimited:
            return Pick6(lang,
                "Too many attempts. Wait 1 minute and retry.",
                "Слишком много попыток. Подождите 1 мин.",
                "Trop de tentatives. Patientez 1 minute.",
                "Çok fazla deneme. 1 dakika bekleyin.",
                "محاولات كثيرة جداً. انتظر دقيقة وحاول مجدداً.",
                "Zbyt wiele prób. Odczekaj 1 minutę.");
        case ActivateStatus::NetworkError:
            return Pick6(lang,
                "Could not reach cr1m.net. Check internet connection.",
                "Нет связи с cr1m.net. Проверьте интернет.",
                "Impossible de joindre cr1m.net. Vérifiez votre connexion.",
                "cr1m.net adresine ulaşılamadı. İnterneti kontrol edin.",
                "تعذر الاتصال بـ cr1m.net. تحقق من الإنترنت.",
                "Nie można połączyć z cr1m.net. Sprawdź internet.");
        case ActivateStatus::BadSignature:
            return Pick6(lang,
                "Signature check failed. Use official build from cr1m.net.",
                "Ошибка подписи лицензии. Скачайте сборку с cr1m.net.",
                "Échec de signature. Utilisez la version officielle cr1m.net.",
                "İmza doğrulaması başarısız. Resmi cr1m.net sürümünü kullanın.",
                "فشل التحقق من التوقيع. استخدم النسخة الرسمية من cr1m.net.",
                "Błąd podpisu. Użyj oficjalnej wersji z cr1m.net.");
        default:
            return Pick6(lang,
                "Activation server temporarily unavailable.",
                "Сервер временно недоступен.",
                "Serveur d'activation temporairement indisponible.",
                "Aktivasyon sunucusu geçici olarak kullanılamıyor.",
                "خادم التفعيل غير متاح مؤقتاً.",
                "Serwer aktywacji jest chwilowo niedostępny.");
    }
}

bool IsStoreInstalled(const std::string& store, const ClientInventory& inv) {
    if (store == "MSSTORE") return inv.hasMs;
    if (store == "STEAM")   return !inv.steamExe.empty() || inv.pidSteam != 0;
    if (store == "WGC")     return !inv.wgcExe.empty() || inv.pidWgc != 0;
    return false;
}

} // namespace

ClientResolveResult ResolvePreferredClientChoice(const std::string& savedPref,
                                                 const ClientInventory& inv) {
    ClientResolveResult r{};
    if (savedPref == "MSSTORE" || savedPref == "STEAM" || savedPref == "WGC") {
        if (IsStoreInstalled(savedPref, inv)) {
            r.targetStore = savedPref;
            return r;
        }
        r.missingSavedPreferred = true;
        r.needsUserChoice = true;
        return r;
    }

    int count = inv.availableCount();
    if (count == 0) {
        r.needsUserChoice = true;
        return r;
    }
    if (count == 1) {
        if (inv.hasMs) r.targetStore = "MSSTORE";
        else if (!inv.steamExe.empty() || inv.pidSteam) r.targetStore = "STEAM";
        else r.targetStore = "WGC";
        return r;
    }

    int runningCount = (inv.pidMs ? 1 : 0) + (inv.pidSteam ? 1 : 0) + (inv.pidWgc ? 1 : 0);
    if (runningCount == 1) {
        if (inv.pidMs) r.targetStore = "MSSTORE";
        else if (inv.pidSteam) r.targetStore = "STEAM";
        else r.targetStore = "WGC";
        return r;
    }
    r.needsUserChoice = true;
    return r;
}

std::string SerializeSnapshotJson(const UiSnapshot& s) {
    std::ostringstream o;
    o << "{"
      << "\"phase\":\"" << AppPhaseName(s.phase) << "\","
      << "\"authState\":\"" << AuthStateName(s.authState) << "\","
      << "\"lang\":\"" << UiLangToCode(s.lang) << "\","
      << "\"channelLabel\":\"" << JsonEscape(s.channelLabel) << "\","
      << "\"isReleaseChannel\":" << (s.isReleaseChannel ? "true" : "false") << ","
      << "\"modVersion\":\"" << JsonEscape(s.modVersion) << "\","
      << "\"preferredClient\":\"" << JsonEscape(s.preferredClient) << "\","
      << "\"activeClient\":\"" << JsonEscape(s.activeClient) << "\","
      << "\"activePid\":" << s.activePid << ","
      << "\"monitorHz\":" << s.monitorHz << ","
      << "\"targetFps\":" << s.targetFps << ","
      << "\"trialRemainingSec\":" << s.trialRemainingSec << ","
      << "\"cooldownRetryAfterSec\":" << s.cooldownRetryAfterSec << ","
      << "\"maskedKey\":\"" << JsonEscape(s.maskedKey) << "\","
      << "\"gpuLabel\":\"" << JsonEscape(s.gpuLabel) << "\","
      << "\"pipelineLabel\":\"" << JsonEscape(s.pipelineLabel) << "\","
      << "\"vrrSupported\":" << (s.vrrSupported ? "true" : "false") << ","
      << "\"vrrNeedsFix\":" << (s.vrrNeedsFix ? "true" : "false") << ","
      << "\"vrrManualAppHint\":" << (s.vrrManualAppHint ? "true" : "false") << ","
      << "\"winVrrEnabled\":" << (s.winVrrEnabled ? "true" : "false") << ","
      << "\"vrrDriverOff\":" << (s.vrrDriverOff ? "true" : "false") << ","
      << "\"gpuPanelVendor\":\"" << JsonEscape(s.gpuPanelVendor) << "\","
      << "\"showPipelineToggle\":" << (s.showPipelineToggle ? "true" : "false") << ","
      << "\"needsCleanRelaunch\":" << (s.needsCleanRelaunch ? "true" : "false") << ","
      << "\"otaReady\":" << (s.otaReady ? "true" : "false") << ","
      << "\"otaVersion\":\"" << JsonEscape(s.otaVersion) << "\","
      << "\"keyActivationBusy\":" << (s.keyActivationBusy ? "true" : "false") << ","
      << "\"keyErrorText\":\"" << JsonEscape(s.keyErrorText) << "\","
      << "\"bannerKind\":\"" << BannerKindName(s.bannerKind) << "\","
      << "\"bannerText\":\"" << JsonEscape(s.bannerText) << "\","
      << "\"pendingSpooferKey\":\"" << JsonEscape(s.pendingSpooferKey) << "\","
      << "\"showWindowSeq\":" << s.showWindowSeq << ","
      << "\"appliedPrefsSeq\":" << s.appliedPrefsSeq << ","
      << "\"blitzRunningVanilla\":" << (s.blitzRunningVanilla ? "true" : "false") << ","
      << "\"clients\":{"
        << "\"hasMs\":" << (s.inv.hasMs ? "true" : "false") << ","
        << "\"hasSteam\":" << ((!s.inv.steamExe.empty() || s.inv.pidSteam) ? "true" : "false") << ","
        << "\"hasWgc\":" << ((!s.inv.wgcExe.empty() || s.inv.pidWgc) ? "true" : "false") << ","
        << "\"pidMs\":" << s.inv.pidMs << ","
        << "\"pidSteam\":" << s.inv.pidSteam << ","
        << "\"pidWgc\":" << s.inv.pidWgc
      << "},"
      << "\"cfg\":{"
        << "\"targetFpsOverride\":" << s.cfg.targetFpsOverride << ","
        << "\"smoothVrrCap\":" << (s.cfg.smoothVrrCap ? "true" : "false") << ","
        << "\"store\":\"" << JsonEscape(s.cfg.store) << "\","
        << "\"autoVrr\":\"" << JsonEscape(s.cfg.autoVrr) << "\","
        << "\"language\":\"" << JsonEscape(s.cfg.language) << "\","
        << "\"displayPipeline\":\"" << JsonEscape(s.cfg.displayPipeline) << "\","
        << "\"pacerMode\":\"" << JsonEscape(s.cfg.pacerMode) << "\","
        << "\"theme\":\"" << JsonEscape(s.cfg.theme) << "\","
        << "\"textSize\":\"" << JsonEscape(s.cfg.textSize) << "\","
        << "\"detectedCountry\":\"" << JsonEscape(s.cfg.detectedCountry) << "\","
        << "\"trayLeftClick\":\"" << JsonEscape(s.cfg.trayLeftClick) << "\","
        << "\"minimizeOnClose\":" << (s.cfg.minimizeOnClose ? "true" : "false") << ","
        << "\"startWithWindows\":" << (s.cfg.startWithWindows ? "true" : "false") << ","
        << "\"classicConsoleMode\":" << (s.cfg.classicConsoleMode ? "true" : "false") << ","
        << "\"windowWidth\":" << s.cfg.windowWidth << ","
        << "\"windowHeight\":" << s.cfg.windowHeight << ","
        << "\"windowMaximized\":" << (s.cfg.windowMaximized ? "true" : "false")
      << "},"
      << "\"latestToast\":{"
        << "\"seq\":" << s.latestToast.seq << ","
        << "\"title\":\"" << JsonEscape(s.latestToast.title) << "\","
        << "\"subtitle\":\"" << JsonEscape(s.latestToast.subtitle) << "\","
        << "\"openWindowOnClick\":" << (s.latestToast.openWindowOnClick ? "true" : "false")
      << "}"
      << "}";
    return o.str();
}

AppController::~AppController() {
    stopAndRevertSync();
}

void AppController::start(HWND notifyHwnd, UINT stateMsg, UINT otaExitMsg, UINT relaunchCmdMsg,
                          const StartupOptions& opts) {
    stopAndRevertSync();
    lifetime_ = std::make_shared<LifetimeGuard>();
    keyThreadRunning_.store(false, std::memory_order_release);
    geoThreadRunning_.store(false, std::memory_order_release);
    initialized_ = false;
    notifyHwnd_ = notifyHwnd;
    stateMsg_ = stateMsg;
    otaExitMsg_ = otaExitMsg;
    relaunchCmdMsg_ = relaunchCmdMsg;
    startupOpts_ = opts;
    stopRequested_.store(false, std::memory_order_release);
    windowVisible_.store(!opts.startMinimized, std::memory_order_release);
    cancelWaitEvent_ = CreateEventW(NULL, TRUE, FALSE, NULL);

    // Seed initial config & language synchronously before first frame paint (0ms latency)
    ModConfig cfg = LoadEffectiveConfig();
    if (!opts.cliStore.empty()) cfg.store = opts.cliStore;
    if (!opts.cliPipeline.empty()) cfg.displayPipeline = opts.cliPipeline;
    if (!opts.cliPacer.empty()) cfg.pacerMode = opts.cliPacer;
    const bool vpnActive = (cfg.language == "AUTO" && opts.cliLang.empty()) ? DetectActiveVpn() : false;
    ResolveUiLanguageSilent(cfg.language, opts.cliLang, opts.resetLang, cfg.detectedCountry, vpnActive);

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_ = UiSnapshot{};
        snap_.phase = AppPhase::Initializing;
        snap_.cfg = cfg;
        snap_.preferredClient = cfg.store;
        snap_.lang = GetUiLang();
        snap_.monitorHz = DetectMaxMonitorHz();
        snap_.targetFps = ComputeSafeTargetFps(cfg, snap_.monitorHz);
    }

    worker_ = std::thread(&AppController::workerMain, this);
    Command initCmd{};
    initCmd.type = CmdType::Init;
    enqueue(std::move(initCmd));
}

void AppController::stopAndRevertSync() {
    {
        std::lock_guard<std::mutex> lk(lifetime_->mu);
        lifetime_->alive = false;
    }
    stopRequested_.store(true, std::memory_order_release);
    if (cancelWaitEvent_) SetEvent(cancelWaitEvent_);
    queueCv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (cancelWaitEvent_) {
        CloseHandle(cancelWaitEvent_);
        cancelWaitEvent_ = NULL;
    }
}

void AppController::emergencyRevertSync() {
    stopRequested_.store(true, std::memory_order_release);
    if (cancelWaitEvent_) SetEvent(cancelWaitEvent_);
    EmergencyRevertActiveTrialOnExit();
}

UiSnapshot AppController::getSnapshot() const {
    std::lock_guard<std::mutex> lk(snapMu_);
    return snap_;
}

std::string AppController::getSnapshotJson() const {
    return SerializeSnapshotJson(getSnapshot());
}

void AppController::setWindowVisible(bool visible) {
    bool prev = windowVisible_.exchange(visible, std::memory_order_acq_rel);
    if (visible && !prev) {
        // Waking from zero-CPU tray sleep: refresh PIDs right away!
        Command c{};
        c.type = CmdType::RefreshPidsOnly;
        enqueue(std::move(c));
    } else if (!visible && prev) {
        queueCv_.notify_one();
    }
}

void AppController::enqueue(Command cmd) {
    {
        std::lock_guard<std::mutex> lk(queueMu_);
        queue_.push_back(std::move(cmd));
    }
    queueCv_.notify_one();
}

void AppController::publishSnapshot(bool triggerShowWindow) {
    if (triggerShowWindow) {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.showWindowSeq = ++showWindowSeq_;
    }
    if (notifyHwnd_ && stateMsg_) {
        PostMessageW(notifyHwnd_, stateMsg_, 0, 0);
    }
}

void AppController::emitToast(const std::string& title, const std::string& subtitle, bool openOnClick) {
    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.latestToast.seq = ++toastSeq_;
        snap_.latestToast.title = title;
        snap_.latestToast.subtitle = subtitle;
        snap_.latestToast.openWindowOnClick = openOnClick;
    }
    publishSnapshot(false);
}

void AppController::startAsyncGeoLookup() {
    if (geoThreadRunning_.exchange(true, std::memory_order_acq_rel)) return;
    auto guard = lifetime_;
    std::thread([this, guard]() {
        DWORD code = 0;
        std::string resp;
        std::string country;
        bool serverVpn = false;
        if (HttpsGetText(CR1M_API_HOST_W, L"/api/geo", 1200, 1500, code, resp) && code == 200) {
            std::string cc;
            if (JsonExtractStringField(resp, "country", cc)) {
                cc = ToUpperAscii(Trim(cc));
                if (cc.size() == 2 && cc[0] >= 'A' && cc[0] <= 'Z' && cc[1] >= 'A' && cc[1] <= 'Z') {
                    country = cc;
                }
            }
            JsonExtractBoolField(resp, "vpn", serverVpn);
        }
        std::lock_guard<std::mutex> lk(guard->mu);
        if (!guard->alive) return;
        geoThreadRunning_.store(false, std::memory_order_release);
        if ((!country.empty() || serverVpn) && !stopRequested_.load(std::memory_order_acquire)) {
            Command c{};
            c.type = CmdType::GeoCountryResolved;
            c.strArg = std::move(country);
            c.boolArg = serverVpn;
            enqueue(std::move(c));
        }
    }).detach();
}

void AppController::requestActivatePreferred(bool fromTrayClick) {
    Command c{};
    c.type = CmdType::ActivatePreferred;
    c.boolArg = fromTrayClick;
    enqueue(std::move(c));
}

void AppController::requestLaunchOrSwitchClient(const std::string& store, bool forceRelaunch) {
    Command c{};
    c.type = CmdType::LaunchClient;
    c.strArg = ToUpperAscii(store);
    c.boolArg = forceRelaunch;
    enqueue(std::move(c));
}

void AppController::requestSetPreferredClient(const std::string& store) {
    Command c{};
    c.type = CmdType::SetPreferred;
    c.strArg = ToUpperAscii(store);
    enqueue(std::move(c));
}

void AppController::requestSubmitLicenseKey(const std::string& rawKey, bool confirmSpoofer) {
    if (keyThreadRunning_.exchange(true)) return;
    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.keyActivationBusy = true;
        snap_.keyErrorText.clear();
        if (snap_.bannerKind == BannerKind::SpooferConfirm) {
            snap_.bannerKind = BannerKind::None;
            snap_.bannerText.clear();
        }
    }
    publishSnapshot(false);

    auto guard = lifetime_;
    std::thread([this, guard, rawKey, confirmSpoofer]() {
        AuthSession tmpAuth{};
        LoadOrCreateInstallIdentity(tmpAuth.identity);
        tmpAuth.installId = tmpAuth.identity.installId;
        std::optional<AuthProof> newProof;
        ActivateStatus err = ActivateStatus::Ok;
        bool savedAny = true;
        UiActivateOutcome outcome = ActivateLicenseKeyFromUi(
            tmpAuth.hb, rawKey, confirmSpoofer, tmpAuth, newProof, err, &savedAny);

        std::lock_guard<std::mutex> lk(guard->mu);
        if (!guard->alive) return;
        Command done{};
        done.type = CmdType::KeyActivationDone;
        done.strArg = NormalizeLicenseKeyPaste(rawKey);
        done.actOutcome = outcome;
        done.actErr = err;
        done.actSavedAny = savedAny;
        done.actSession = std::move(tmpAuth);
        done.actProof = std::move(newProof);
        keyThreadRunning_.store(false);
        enqueue(std::move(done));
    }).detach();
}

void AppController::requestUpdatePrefs(const ModConfig& updated, uint64_t prefsSeq) {
    Command c{};
    c.type = CmdType::ApplyPrefs;
    c.cfgArg = updated;
    c.seqArg = prefsSeq;
    enqueue(std::move(c));
}

void AppController::requestApplyVrrFix() {
    Command c{}; c.type = CmdType::ApplyVrrFix; enqueue(std::move(c));
}

void AppController::requestOpenGpuApp() {
    Command c{}; c.type = CmdType::OpenGpuApp; enqueue(std::move(c));
}

void AppController::requestCheckUpdates() {
    Command c{}; c.type = CmdType::CheckUpdates; enqueue(std::move(c));
}

void AppController::requestInstallOta() {
    Command c{}; c.type = CmdType::InstallOta; enqueue(std::move(c));
}

void AppController::requestRelaunchVanillaStock() {
    Command c{}; c.type = CmdType::RelaunchVanilla; enqueue(std::move(c));
}

void AppController::requestRelaunchClassicCmd() {
    Command c{}; c.type = CmdType::RelaunchClassicCmd; enqueue(std::move(c));
}

void AppController::requestCancelLaunch() {
    if (cancelWaitEvent_) SetEvent(cancelWaitEvent_);
}

void AppController::requestDismissBanner() {
    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.bannerKind = BannerKind::None;
        snap_.bannerText.clear();
        snap_.pendingSpooferKey.clear();
    }
    publishSnapshot(false);
}

void AppController::requestRefreshHardwareAndClients() {
    Command c{}; c.type = CmdType::RefreshAll; enqueue(std::move(c));
}

void AppController::refreshDisplaySummaryLocked(UiSnapshot& s) {
    s.gpuLabel = FormatShortRenderGpuName(vrr_);
    s.vrrSupported = vrr_.primaryVrrHardwareSupported;
    s.vrrNeedsFix = vrr_.needsPrompt;
    s.vrrManualAppHint = vrr_.manualControlPanelNeeded;
    s.winVrrEnabled = vrr_.winVrrRegEnabled;
    s.vrrDriverOff = IsDriverVrrOff(vrr_);
    s.gpuPanelVendor = GetGpuPanelVendorLabel(vrr_);
    s.showPipelineToggle = activePlan_.showInteractivePipelineToggle;
    s.pipelineLabel = (activePlan_.effectivePipeline == PipelineMode::OsFlipUpgrade)
        ? "OS Flip" : "DX11 Flip";
}

void AppController::cleanupActiveSessionOnWorker(bool revertTrial, bool forceExpired) {
    if (trialWatchdog_.isActive()) {
        if (revertTrial) {
            trialWatchdog_.stopAndRevert(false, forceExpired);
        }
    }
    if (paidWatchdog_.isActive()) {
        paidWatchdog_.stopAndRevert(false, true);
        auth_.paidSessionId.clear();
        auth_.paidNextNonce.clear();
    } else if (!auth_.paidSessionId.empty() && !auth_.paidNextNonce.empty() && auth_.identity.isValid()) {
        EndOnlineSession(auth_.identity, auth_.licenseKey,
                         auth_.paidSessionId, auth_.paidNextNonce,
                         &GetWatchdogHttpClient(), 800, 1000);
        auth_.paidSessionId.clear();
        auth_.paidNextNonce.clear();
    }
    DisarmTrialCloseRevert();
    if (sess_.hProc) {
        CloseHandle(sess_.hProc);
        sess_.hProc = NULL;
    }
    sess_ = ModSessionState{};
    activeStore_.clear();
    liveExePath_.clear();
    txtBuf_.clear();
    rdata_ = RdataSlice{};
    // Critical: release per-thread sleep block & high-res timer ON THIS WORKER THREAD when Blitz exits!
    SetThreadExecutionState(ES_CONTINUOUS);
    ReleaseHighResTimerPeriod();
}

void AppController::handleInit() {
    PurgeLegacyDebugLogs();
    CleanupPreviousOtaBackup();
    InitWatchdogCtrlLock();

    if (!startupOpts_.noOta && !startupOpts_.trialJustEnded) {
        StartAsyncOtaUpdateCheck();
    }

    ModConfig curCfg = getSnapshot().cfg;
    if (curCfg.language == "AUTO" && startupOpts_.cliLang.empty()) {
        if (DetectActiveVpn()) {
            SetUiLang(UiLang::EN);
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.lang = UiLang::EN;
        } else {
            startAsyncGeoLookup();
        }
    }

    vrr_ = AuditVrrHardware(curCfg);
    activePlan_ = vrr_.preflightPlan;
    int monHz = DetectMaxMonitorHz();
    int tgtFps = ComputeSafeTargetFps(curCfg, monHz);
    ClientInventory inv = DiscoverClients();
    lastInstallScanMs_ = GetTickCount64();
    lastPidPollMs_ = lastInstallScanMs_;

    AuthProbeResult pr = ProbeAuthAndTrialStatus(auth_, proof_);

    bool otaReady = false;
    std::string otaVer;
    if (pr.hasRequiredOta) {
        otaManifest_ = pr.requiredOta;
        hasOtaManifest_ = true;
        otaReady = true;
        otaVer = otaManifest_.version;
    } else if (!startupOpts_.noOta) {
        // Non-blocking (0ms) consume so startup is instant; background poll picks it up if still in flight
        SignedReleaseManifest m{};
        if (TryConsumeVerifiedOtaUpdate(m, 0u)) {
            otaManifest_ = m;
            hasOtaManifest_ = true;
            otaReady = true;
            otaVer = m.version;
        }
    }

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        UiLang lang = snap_.lang;
        snap_.authState = pr.state;
        snap_.inv = inv;
        snap_.monitorHz = monHz;
        snap_.targetFps = tgtFps;
        snap_.trialRemainingSec = pr.trialRemainingSec;
        snap_.cooldownRetryAfterSec = pr.cooldownRetryAfterSec;
        snap_.maskedKey = (auth_.licensed || auth_.hasSavedPaidKey) ? MaskLicenseKeyForDisplay(auth_.licenseKey) : "";
        snap_.otaReady = otaReady;
        snap_.otaVersion = otaVer;
        snap_.blitzRunningVanilla = (inv.pidMs || inv.pidSteam || inv.pidWgc);
        refreshDisplaySummaryLocked(snap_);

        if (pr.state == AuthProbeState::Licensed || pr.state == AuthProbeState::TrialAvailable) {
            snap_.phase = AppPhase::Ready;
        } else {
            snap_.phase = AppPhase::AttentionRequired;
        }

        if (pr.pendingPortableSpooferKey && !pr.portableRawKey.empty()) {
            snap_.bannerKind = BannerKind::SpooferConfirm;
            snap_.pendingSpooferKey = pr.portableRawKey;
            snap_.bannerText = Pick6(lang,
                "HWID spoofer detected. Bind license key anyway?",
                "Обнаружен HWID спуфер. Привязать ключ всё равно?",
                "Spoofer HWID détecté. Lier la clé quand même ?",
                "HWID spoofer algılandı. Anahtar yine de bağlansın mı?",
                "تم رصد مغير HWID. ربط المفتاح على أي حال؟",
                "Wykryto spoofer HWID. Przypisać klucz mimo to?");
        } else if (pr.storageSaveBlockedWarning) {
            snap_.bannerKind = BannerKind::Warning;
            snap_.bannerText = Pick6(lang,
                "Windows security blocked saving license.key.",
                "Defender заблокировал сохранение license.key.",
                "Sécurité Windows a bloqué l'enregistrement de license.key.",
                "Windows güvenliği license.key kaydını engelledi.",
                "منع أمان Windows حفظ ملف الترخيص license.key.",
                "Zabezpieczenia Windows zablokowały zapis license.key.");
        } else if (IsRunningFromTempZipW()) {
            snap_.bannerKind = BannerKind::TempZipTip;
            snap_.bannerText = Pick6(lang,
                "Extract CR1M Pro.zip to a normal folder so settings persist.",
                "Распакуйте CR1M Pro.zip в обычную папку для сохранения настроек.",
                "Extrayez CR1M Pro.zip dans un dossier normal.",
                "Ayarların kaydedilmesi için CR1M Pro.zip dosyasını çıkarın.",
                "فك ضغط CR1M Pro.zip في مجلد عادي لحفظ الإعدادات.",
                "Wypakuj CR1M Pro.zip do zwykłego folderu.");
        }
    }

    initialized_ = true;
    publishSnapshot(false);

    if (startupOpts_.quickLaunch || queuedEarlyTrayLaunch_) {
        bool fromTray = queuedEarlyFromTray_ || startupOpts_.quickLaunch;
        queuedEarlyTrayLaunch_ = false;
        queuedEarlyFromTray_ = false;
        handleActivatePreferred(fromTray);
    }
}

void AppController::handleActivatePreferred(bool fromTrayClick) {
    if (!initialized_) {
        queuedEarlyTrayLaunch_ = true;
        queuedEarlyFromTray_ = fromTrayClick;
        return;
    }

    UiSnapshot s = getSnapshot();
    UiLang lang = s.lang;
    if (s.phase == AppPhase::Active && !activeStore_.empty()) {
        if (fromTrayClick) {
            emitToast(
                Pick6(lang,
                      "CR1M Pro \xC2\xB7 Game optimized",
                      "CR1M Pro \xC2\xB7 Игра оптимизирована",
                      "CR1M Pro \xC2\xB7 Jeu optimisé",
                      "CR1M Pro \xC2\xB7 Oyun optimize edildi",
                      "CR1M Pro \xC2\xB7 تم تحسين اللعبة",
                      "CR1M Pro \xC2\xB7 Gra zoptymalizowana"),
                StorePrettyName(activeStore_) + " \xC2\xB7 " + std::to_string(s.targetFps) + " FPS",
                true);
        }
        return;
    }

    if (!proof_ || !proof_->isValid()) {
        publishSnapshot(true);
        return;
    }

    ClientInventory inv = DiscoverClients();
    lastInstallScanMs_ = GetTickCount64();
    ClientResolveResult r = ResolvePreferredClientChoice(s.cfg.store, inv);
    if (r.needsUserChoice || r.targetStore.empty()) {
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.inv = inv;
            if (r.missingSavedPreferred) {
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(lang,
                    "Saved preferred client not found. Pick an installed edition.",
                    "Сохранённый клиент не найден. Выберите доступный.",
                    "Client préféré introuvable. Choisissez une édition installée.",
                    "Kayıtlı tercih edilen istemci bulunamadı. Yüklü bir sürüm seçin.",
                    "لم يتم العثور على العميل المفضل. اختر إصداراً مثبتاً.",
                    "Nie znaleziono wybranego klienta. Wybierz zainstalowaną wersję.");
            } else if (inv.availableCount() == 0) {
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(lang,
                    "No World of Tanks Blitz edition found on this PC.",
                    "World of Tanks Blitz не найден на этом ПК.",
                    "Aucune édition de World of Tanks Blitz trouvée sur ce PC.",
                    "Bu bilgisayarda World of Tanks Blitz bulunamadı.",
                    "لم يتم العثور على World of Tanks Blitz على هذا الجهاز.",
                    "Nie znaleziono World of Tanks Blitz na tym komputerze.");
            }
        }
        publishSnapshot(true);
        return;
    }

    handleLaunchOrSwitch(r.targetStore, false);
}

void AppController::handleLaunchOrSwitch(const std::string& store, bool forceRelaunch) {
    if (store != "MSSTORE" && store != "STEAM" && store != "WGC") return;
    if (!proof_ || !proof_->isValid()) {
        publishSnapshot(true);
        return;
    }

    UiSnapshot curSnap = getSnapshot();
    ModConfig cfg = curSnap.cfg;
    UiLang lang = curSnap.lang;

    DWORD oldPid = 0;
    std::wstring oldExePath = liveExePath_;
    if (sess_.hProc) {
        if (forceRelaunch && activeStore_ == store) {
            oldPid = sess_.pid;
        }
        cleanupActiveSessionOnWorker(auth_.trialActive, false);
    }

    struct PendingPaidSessionGuard {
        AuthSession* auth = nullptr;
        bool armed = false;
        ~PendingPaidSessionGuard() {
            if (armed && auth && !auth->paidSessionId.empty() && !auth->paidNextNonce.empty()) {
                EndOnlineSession(auth->identity, auth->licenseKey,
                                 auth->paidSessionId, auth->paidNextNonce,
                                 &GetWatchdogHttpClient(), 800, 1000);
                auth->paidSessionId.clear();
                auth->paidNextNonce.clear();
            }
        }
    } pendingPaidGuard{ &auth_, false };

    // Fail-fast online seat session acquisition for paid licenses BEFORE launching Blitz!
    if (auth_.licensed) {
        if (!auth_.identity.isValid()) {
            LoadOrCreateInstallIdentity(auth_.identity);
            auth_.installId = auth_.identity.installId;
        }
        OnlineLeaseResponse startLease{};
        std::optional<AuthProof> startProof;
        ActivateStatus startSt = StartOnlineSession(
            auth_.identity, auth_.licenseKey, startLease, startProof, &GetWatchdogHttpClient());
        if (startSt != ActivateStatus::Ok || !startProof) {
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.activeClient.clear();
                snap_.cooldownRetryAfterSec = startLease.retryAfterSec;
                if (startSt == ActivateStatus::Revoked && startLease.signatureVerified) {
                    DeleteLicenseReceiptAllSlots();
                    if (proof_) proof_->revoke();
                    proof_.reset();
                    auth_.licensed = false;
                    auth_.hasSavedPaidKey = false;
                    snap_.authState = AuthProbeState::LicenseRevoked;
                    snap_.phase = AppPhase::AttentionRequired;
                    snap_.maskedKey.clear();
                } else if (startSt == ActivateStatus::SwitchCooldown) {
                    snap_.authState = AuthProbeState::PaidCooldown;
                    snap_.phase = AppPhase::AttentionRequired;
                } else if (startSt == ActivateStatus::TransfersLocked) {
                    snap_.authState = AuthProbeState::PaidTransfersLocked;
                    snap_.phase = AppPhase::AttentionRequired;
                } else {
                    snap_.authState = AuthProbeState::PaidOffline;
                    snap_.phase = AppPhase::AttentionRequired;
                }
                snap_.bannerKind = BannerKind::Error;
                snap_.bannerText = ActivateErrorMessage(startSt, lang, startLease.retryAfterSec);
            }
            publishSnapshot(true);
            return;
        }
        proof_ = std::move(startProof);
        auth_.paidSessionId = startLease.sessionId;
        auth_.paidNextNonce = startLease.nextNonce;
        auth_.paidSeatEpoch = startLease.seatEpoch;
        auth_.paidLeaseTtlSec = startLease.ttlSec;
        auth_.paidHeartbeatSec = startLease.heartbeatSec;
        auth_.cooldownRetryAfterSec = 0;
        pendingPaidGuard.armed = true;
    }

    if (cancelWaitEvent_) ResetEvent(cancelWaitEvent_);

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.phase = AppPhase::Launching;
        if (auth_.licensed) {
            snap_.authState = AuthProbeState::Licensed;
            snap_.cooldownRetryAfterSec = 0;
        }
        snap_.activeClient = store;
        snap_.needsCleanRelaunch = false;
        snap_.keyErrorText.clear();
        if (snap_.bannerKind == BannerKind::RelaunchTip || snap_.bannerKind == BannerKind::Error) {
            snap_.bannerKind = BannerKind::None;
            snap_.bannerText.clear();
        }
    }
    publishSnapshot(false);

    ApplyLaunchTimeVrrPolicies(vrr_, cfg);

    auto makePolicyInput = [&](SwapTokenState exeSwapBefore, bool osFlipConfirmed,
                               bool isAttached, UmdVendor liveUmd, bool liveWin10Patched) -> PipelinePolicyInput {
        PipelinePolicyInput pin{};
        pin.osMajor = vrr_.osMajor;
        pin.osBuild = vrr_.osBuild;
        pin.renderVendorId = vrr_.renderVendorId;
        pin.primaryVendorId = vrr_.primaryAdapterVendorId;
        pin.hasNvidiaGpu = vrr_.hasNvidiaGpu;
        pin.hasAmdGpu = vrr_.hasAmdGpu;
        pin.hasAmdDgpu = vrr_.hasAmdDgpu;
        pin.isHybridIgpuDisplay = vrr_.isHybridIgpuDisplay;
        pin.cfgPipeline = cfg.displayPipeline;
        pin.sessionPipelineOverride = sessionPipelineOverride_;
        pin.globalSwapBefore = vrr_.globalSwapBefore;
        pin.exeSwapBefore = exeSwapBefore;
        pin.osFlipConfirmedActive = osFlipConfirmed;
        pin.isAttached = isAttached;
        pin.liveUmd = liveUmd;
        pin.liveWin10AlreadyPatched = liveWin10Patched;
        return pin;
    };

    DisplayPipelinePlan prePlan = ResolveDisplayPipelinePolicy(
        makePolicyInput(SwapTokenState::Missing, true, false, UmdVendor::Unknown, false));
    ClientInventory inv = DiscoverClients();
    lastInstallScanMs_ = GetTickCount64();

    DWORD pid = 0;
    DWORD ignorePid = 0;
    bool isAttachedRun = false;
    bool exeSwapCaptured = false;
    SwapTokenState exeSwapBefore = SwapTokenState::Missing;

    if (forceRelaunch) {
        if (oldPid == 0) oldPid = FindWotbPid(store);
        ignorePid = oldPid;
        HANDLE dummy = NULL;
        if (!TerminateAndRelaunchClient(store, oldPid, dummy, inv,
                                        prePlan.allowSwapEffectUpgradeWrite, nullptr, oldExePath)) {
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.phase = AppPhase::Ready;
                snap_.activeClient.clear();
                snap_.bannerKind = BannerKind::Error;
                snap_.bannerText = std::string(Pick6(lang,
                    "Could not relaunch ",
                    "Не удалось перезапустить ",
                    "Impossible de relancer ",
                    "Yeniden başlatılamadı: ",
                    "تعذر إعادة تشغيل ",
                    "Nie udało się ponownie uruchomić ")) + StorePrettyName(store);
            }
            publishSnapshot(true);
            return;
        }
        exeSwapBefore = prePlan.allowSwapEffectUpgradeWrite ? SwapTokenState::Enabled : SwapTokenState::Missing;
        exeSwapCaptured = true;
    } else {
        pid = FindWotbPid(store);
        if (pid != 0) {
            isAttachedRun = true;
        } else {
            if (!LaunchSpecificStore(store, inv, prePlan.allowSwapEffectUpgradeWrite)) {
                {
                    std::lock_guard<std::mutex> lk(snapMu_);
                    snap_.phase = AppPhase::Ready;
                    snap_.activeClient.clear();
                    snap_.bannerKind = BannerKind::Error;
                    snap_.bannerText = std::string(Pick6(lang,
                        "Could not launch ",
                        "Не удалось запустить ",
                        "Impossible de lancer ",
                        "Başlatılamadı: ",
                        "تعذر تشغيل ",
                        "Nie udało się uruchomić ")) + StorePrettyName(store);
                }
                publishSnapshot(true);
                return;
            }
            exeSwapBefore = prePlan.allowSwapEffectUpgradeWrite ? SwapTokenState::Enabled : SwapTokenState::Missing;
            exeSwapCaptured = true;
        }
    }

    int monitorHz = (pid != 0) ? DetectProcessMonitorHz(pid, DetectMaxMonitorHz()) : DetectMaxMonitorHz();
    int targetFps = ComputeSafeTargetFps(cfg, monitorHz);
    emitToast(
        std::string(Pick6(lang,
            "Launching ",
            "Запуск ",
            "Lancement de ",
            "Başlatılıyor: ",
            "جاري تشغيل ",
            "Uruchamianie ")) + StorePrettyName(store),
        std::to_string(targetFps) + " FPS \xC2\xB7 " +
            (prePlan.effectivePipeline == PipelineMode::OsFlipUpgrade ? "OS Flip" : "DX11 Flip"));

    // Abortable wait for wotblitz.exe initialization (up to 60s, wakes <1ms on Cancel/Quit)
    HANDLE hProc = NULL;
    uintptr_t baseAddr = 0;
    bool is64 = true;
    uint32_t textRva = 0, textSz = 0, rdataRva = 0, rdataSz = 0, impRva = 0, impSz = 0;
    DWORD lastOpenErr = 0;
    int accessDeniedStreak = 0;
    bool cancelled = false;

    for (int i = 0; i < 600; ++i) {
        if (stopRequested_.load(std::memory_order_acquire) ||
            (cancelWaitEvent_ && WaitForSingleObject(cancelWaitEvent_, 0) == WAIT_OBJECT_0)) {
            cancelled = true;
            break;
        }
        bool foundReady = false;
        bool aborted = false;

        if (pid == 0) pid = FindWotbPid(store, ignorePid);
        if (pid != 0) {
            baseAddr = GetWotbModuleBase(pid);
            if (baseAddr != 0) {
                hProc = OpenProcess(
                    PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                    PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_DUP_HANDLE |
                    PROCESS_SUSPEND_RESUME | SYNCHRONIZE,
                    FALSE, pid);
                if (!hProc) {
                    hProc = OpenProcess(
                        PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                        PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_DUP_HANDLE |
                        SYNCHRONIZE,
                        FALSE, pid);
                }
                if (!hProc) {
                    lastOpenErr = GetLastError();
                    if (lastOpenErr == ERROR_ACCESS_DENIED && ++accessDeniedStreak >= 5) aborted = true;
                } else {
                    accessDeniedStreak = 0;
                    PROCESS_MEMORY_COUNTERS pmc{};
                    if (GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc)) && pmc.WorkingSetSize > 50 * 1024 * 1024) {
                        IMAGE_DOS_HEADER dos{};
                        if (ReadMem(hProc, baseAddr, &dos, sizeof(dos)) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                            IMAGE_FILE_HEADER fh{};
                            uint32_t sig = 0;
                            ReadMem(hProc, baseAddr + static_cast<uintptr_t>(dos.e_lfanew), &sig, 4);
                            ReadMem(hProc, baseAddr + static_cast<uintptr_t>(dos.e_lfanew) + 4, &fh, sizeof(fh));
                            if (sig == IMAGE_NT_SIGNATURE && (fh.Machine == 0x8664 || fh.Machine == 0x014C)) {
                                is64 = (fh.Machine == 0x8664);
                                uint32_t optOff = static_cast<uint32_t>(dos.e_lfanew) + 4u + static_cast<uint32_t>(sizeof(IMAGE_FILE_HEADER));
                                uint32_t secOff = optOff + fh.SizeOfOptionalHeader;
                                if (is64) {
                                    IMAGE_OPTIONAL_HEADER64 opt64{};
                                    ReadMem(hProc, baseAddr + optOff, &opt64, sizeof(opt64));
                                    impRva = opt64.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                    impSz  = opt64.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
                                } else {
                                    IMAGE_OPTIONAL_HEADER32 opt32{};
                                    ReadMem(hProc, baseAddr + optOff, &opt32, sizeof(opt32));
                                    impRva = opt32.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                    impSz  = opt32.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
                                }
                                IMAGE_SECTION_HEADER chosenSec{};
                                bool foundText = false;
                                WORD maxSecs = std::min<WORD>(fh.NumberOfSections, 16);
                                for (WORD s = 0; s < maxSecs; ++s) {
                                    IMAGE_SECTION_HEADER sec{};
                                    if (!ReadMem(hProc, baseAddr + secOff + s * sizeof(IMAGE_SECTION_HEADER), &sec, sizeof(sec))) break;
                                    if (s == 0 && !foundText) chosenSec = sec;
                                    if (std::strncmp(reinterpret_cast<const char*>(sec.Name), ".text", 5) == 0) {
                                        chosenSec = sec; foundText = true;
                                    } else if (std::strncmp(reinterpret_cast<const char*>(sec.Name), ".rdata", 6) == 0) {
                                        rdataRva = sec.VirtualAddress;
                                        rdataSz  = is64 ? sec.Misc.VirtualSize : sec.SizeOfRawData;
                                    }
                                }
                                textRva = chosenSec.VirtualAddress;
                                textSz  = is64 ? chosenSec.Misc.VirtualSize : chosenSec.SizeOfRawData;
                                if (textRva && textSz > 1024 * 1024) foundReady = true;
                            }
                        }
                    }
                    if (!foundReady) { CloseHandle(hProc); hProc = NULL; }
                }
            }
        }
        if (foundReady || aborted) break;
        if (cancelWaitEvent_) {
            if (WaitForSingleObject(cancelWaitEvent_, 100) == WAIT_OBJECT_0) {
                cancelled = true;
                break;
            }
        } else {
            Sleep(100);
        }
    }

    if (cancelled || !hProc) {
        if (hProc) CloseHandle(hProc);
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.phase = AppPhase::Ready;
            snap_.activeClient.clear();
            if (!cancelled) {
                snap_.bannerKind = BannerKind::Error;
                if (accessDeniedStreak >= 5 && lastOpenErr == ERROR_ACCESS_DENIED) {
                    snap_.bannerText = Pick6(lang,
                        "Access denied (Error 5). Run CR1M Pro as administrator.",
                        "Отказано в доступе (Error 5). Запустите от имени администратора.",
                        "Accès refusé (Erreur 5). Lancez en tant qu'administrateur.",
                        "Erişim reddedildi (Hata 5). Yönetici olarak çalıştırın.",
                        "تم رفض الوصول (خطأ 5). شغّل البرنامج كمسؤول.",
                        "Odmowa dostępu (Błąd 5). Uruchom jako administrator.");
                } else {
                    snap_.bannerText = Pick6(lang,
                        "Timed out waiting for wotblitz.exe to initialize.",
                        "Истекло время ожидания wotblitz.exe.",
                        "Délai dépassé en attendant wotblitz.exe.",
                        "wotblitz.exe başlatma zaman aşımına uğradı.",
                        "انتهت مهلة انتظار تشغيل wotblitz.exe.",
                        "Przekroczono czas oczekiwania na wotblitz.exe.");
                }
            }
        }
        publishSnapshot(!cancelled);
        return;
    }

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.phase = AppPhase::Patching;
    }
    publishSnapshot(false);

    sess_ = ModSessionState{};
    sess_.hProc = hProc;
    sess_.pid = pid;
    sess_.baseAddr = baseAddr;
    sess_.is64 = is64;
    sess_.forceSpinPacer = (cfg.pacerMode == "SPIN");
    sess_.isTrialSession = auth_.trialActive;
    textRva_ = textRva;

    UmdVendor liveUmd = DetectProcessLoadedUmdVendor(pid);
    liveExePath_.clear();
    {
        wchar_t curExePath[MAX_PATH * 2]{};
        DWORD curExeLen = static_cast<DWORD>(sizeof(curExePath) / sizeof(curExePath[0]));
        if (QueryFullProcessImageNameW(hProc, 0, curExePath, &curExeLen) && curExeLen > 0) {
            liveExePath_ = curExePath;
        }
    }

    auto readGameSections = [&]() -> bool {
        txtBuf_.assign(textSz, 0);
        SIZE_T br = 0;
        if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(baseAddr + textRva), txtBuf_.data(), textSz, &br) ||
            br < textSz / 2) {
            return false;
        }
        rdata_ = RdataSlice{};
        if (rdataRva && rdataSz > 0 && rdataSz <= 32u * 1024u * 1024u) {
            rdata_.rva = rdataRva;
            rdata_.bytes.assign(rdataSz, 0);
            SIZE_T rbr = 0;
            if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(baseAddr + rdataRva), rdata_.bytes.data(), rdataSz, &rbr) ||
                rbr < rdataSz / 2) {
                rdata_ = RdataSlice{};
            }
        }
        iat_ = ResolveKernel32Iat(hProc, baseAddr, is64, impRva, impSz);
        return true;
    };

    if (!readGameSections()) {
        cleanupActiveSessionOnWorker(false, false);
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.phase = AppPhase::Ready;
            snap_.activeClient.clear();
            snap_.bannerKind = BannerKind::Error;
            snap_.bannerText = "Could not read wotblitz.exe code section.";
        }
        publishSnapshot(true);
        return;
    }

    if (auth_.trialActive) {
        SwapTokenState curExeSwapReadOnly = !liveExePath_.empty()
            ? InspectSwapEffectToken(ReadExeGpuPreferences(liveExePath_)) : SwapTokenState::Missing;
        if (!exeSwapCaptured) { exeSwapBefore = curExeSwapReadOnly; exeSwapCaptured = true; }
        bool preOsFlipConfirmed = false;
        if (prePlan.allowSwapEffectUpgradeWrite) {
            preOsFlipConfirmed = IsOsFlipEffectivelyEnabled(curExeSwapReadOnly, InspectSwapEffectToken(ReadWinVrrReg()));
        }
        activePlan_ = ResolveDisplayPipelinePolicy(
            makePolicyInput(exeSwapBefore, preOsFlipConfirmed, isAttachedRun, liveUmd, false));
        sess_.skipWin10Patch = activePlan_.skipWin10Patch;

        PatchReport preflightRep{};
        bool preflightOk = is64
            ? PreflightCheckCoreSignaturesX64(hProc, baseAddr, txtBuf_, textRva, iat_,
                                              sess_.skipWin10Patch, preflightRep, *proof_, &LoadOrFetchSignedSigManifest)
            : PreflightCheckCoreSignaturesX86(hProc, baseAddr, txtBuf_, textRva, iat_,
                                              sess_.skipWin10Patch, preflightRep, *proof_, &LoadOrFetchSignedSigManifest);
        if (!preflightOk) {
            cleanupActiveSessionOnWorker(false, false);
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.phase = AppPhase::Ready;
                snap_.activeClient.clear();
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(lang,
                    "Game updated; Test Drive paused safely (0 minutes used).",
                    "Игра обновилась; тест на паузе (0 мин потрачено).",
                    "Jeu mis à jour ; essai en pause (0 min utilisée).",
                    "Oyun güncellendi; deneme duraklatıldı (0 dk harcandı).",
                    "تم تحديث اللعبة؛ أُوقفت التجربة بأمان (0 دقيقة مستخدمة).",
                    "Gra zaktualizowana; próba wstrzymana (0 min zużyto).");
            }
            publishSnapshot(true);
            return;
        }

        ServerTrialStatus beginSt = BeginServerTrialSession(auth_.hb, &GetWatchdogHttpClient());
        if (!beginSt.networkOk || beginSt.expired || beginSt.updateRequired || beginSt.sessionId.empty()) {
            cleanupActiveSessionOnWorker(false, false);
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.activeClient.clear();
                if (beginSt.updateRequired) {
                    snap_.authState = AuthProbeState::UpdateRequired;
                    snap_.phase = AppPhase::AttentionRequired;
                } else if (beginSt.blockedByIpLimit) {
                    snap_.authState = AuthProbeState::TrialIpLimit;
                    snap_.phase = AppPhase::AttentionRequired;
                } else if (beginSt.blockedByRevokedLicense) {
                    snap_.authState = AuthProbeState::TrialRevokedHw;
                    snap_.phase = AppPhase::AttentionRequired;
                } else if (!beginSt.networkOk) {
                    snap_.authState = AuthProbeState::TrialOffline;
                    snap_.phase = AppPhase::AttentionRequired;
                } else {
                    SaveLocalTrialUsedSeconds(auth_.trialKeyId, TRIAL_BUDGET_SECONDS);
                    snap_.authState = AuthProbeState::TrialExpired;
                    snap_.trialRemainingSec = 0;
                    snap_.phase = AppPhase::AttentionRequired;
                }
            }
            publishSnapshot(true);
            return;
        }
        auth_.trialUsedSec = std::max(auth_.trialUsedSec, beginSt.usedSeconds);
        if (auth_.trialUsedSec >= TRIAL_BUDGET_SECONDS) {
            SyncServerTrialUsageEx(auth_.hb, beginSt.sessionId, TRIAL_BUDGET_SECONDS, true, &GetWatchdogHttpClient(), 1000, 1200);
            SaveLocalTrialUsedSeconds(auth_.trialKeyId, TRIAL_BUDGET_SECONDS);
            cleanupActiveSessionOnWorker(false, false);
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.authState = AuthProbeState::TrialExpired;
                snap_.trialRemainingSec = 0;
                snap_.phase = AppPhase::AttentionRequired;
                snap_.activeClient.clear();
            }
            publishSnapshot(true);
            return;
        }
        auth_.trialRemainingSec = TRIAL_BUDGET_SECONDS - auth_.trialUsedSec;
        auth_.trialSessionId = beginSt.sessionId;
        SaveLocalTrialUsedSeconds(auth_.trialKeyId, auth_.trialUsedSec);
        ArmTrialCloseRevert(&sess_, &auth_, &(*proof_));
    }

    AcquireHighResTimerPeriod();
    SwapTokenState liveExeSwapBefore = SwapTokenState::Missing;
    bool regOk = false;
    ApplySystemPerformanceOptimizations(hProc, pid, &sess_, prePlan.allowSwapEffectUpgradeWrite,
                                        &liveExeSwapBefore, &regOk);
    if (!exeSwapCaptured) { exeSwapBefore = liveExeSwapBefore; exeSwapCaptured = true; }

    bool osFlipConfirmed = false;
    if (prePlan.allowSwapEffectUpgradeWrite) {
        SwapTokenState curExeSwap = !liveExePath_.empty()
            ? InspectSwapEffectToken(ReadExeGpuPreferences(liveExePath_)) : SwapTokenState::Missing;
        osFlipConfirmed = IsOsFlipEffectivelyEnabled(curExeSwap, InspectSwapEffectToken(ReadWinVrrReg()));
    }
    activePlan_ = ResolveDisplayPipelinePolicy(
        makePolicyInput(exeSwapBefore, osFlipConfirmed, isAttachedRun, liveUmd, false));
    sess_.skipWin10Patch = activePlan_.skipWin10Patch;

    // Refresh exact monitor Hz once Blitz window/process is live so multi-monitor setups match Blitz's actual screen
    monitorHz = DetectProcessMonitorHz(pid, monitorHz);
    targetFps = ComputeSafeTargetFps(cfg, monitorHz);

    PatchReport report{};
    const RdataSlice* rdataPtr = rdata_.bytes.empty() ? nullptr : &rdata_;
    bool allOk = is64
        ? ApplyPatchesX64(hProc, baseAddr, txtBuf_, textRva, iat_, static_cast<uint32_t>(targetFps),
                          report, *proof_, &sess_, rdataPtr, &LoadOrFetchSignedSigManifest)
        : ApplyPatchesX86(hProc, baseAddr, txtBuf_, textRva, iat_, static_cast<uint32_t>(targetFps),
                          report, *proof_, &sess_, rdataPtr, &LoadOrFetchSignedSigManifest);
    if (report.appliedTargetFps >= static_cast<uint32_t>(kMinTargetFps)) {
        targetFps = static_cast<int>(report.appliedTargetFps);
    }

    activePlan_ = ResolveDisplayPipelinePolicy(
        makePolicyInput(exeSwapBefore, osFlipConfirmed, isAttachedRun, liveUmd, sess_.legacyWin10Patched));

    if (auth_.trialActive && (!report.fpsCoreOk || !report.pacerOk)) {
        DisarmTrialCloseRevert();
        RevertModEffects(sess_);
        if (!auth_.trialSessionId.empty()) {
            SyncServerTrialUsageEx(auth_.hb, auth_.trialSessionId, auth_.trialUsedSec, true,
                                   &GetWatchdogHttpClient(), 1000, 1200);
            auth_.trialSessionId.clear();
        }
        cleanupActiveSessionOnWorker(false, false);
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.phase = AppPhase::Ready;
            snap_.activeClient.clear();
            snap_.bannerKind = BannerKind::Warning;
            snap_.bannerText = Pick6(lang,
                "Temporary hooks reverted safely (0 minutes used).",
                "Патчи отменены безопасно (0 мин потрачено).",
                "Modifications annulées en toute sécurité (0 min).",
                "Geçici yamalar güvenle geri alındı (0 dk).",
                "تم التراجع عن التعديلات بأمان (0 دقيقة مستخدمة).",
                "Tymczasowe poprawki cofnięto bezpiecznie (0 min).");
        }
        publishSnapshot(true);
        return;
    }

    activeStore_ = store;
    if (auth_.trialActive) {
        trialWatchdog_.start(&auth_, &sess_, &(*proof_), static_cast<uint32_t>(targetFps));
    } else if (auth_.licensed) {
        pendingPaidGuard.armed = false;
        paidWatchdog_.start(&auth_, &sess_, &(*proof_), static_cast<uint32_t>(targetFps));
    }

    bool steamVanillaAttach = (store == "STEAM" && isAttachedRun && sess_.win10WasUnpatched && !activePlan_.needsCleanRelaunch);
    bool suggestRelaunch = (activePlan_.needsCleanRelaunch || steamVanillaAttach) && !auth_.trialActive;

    // Lightweight single-pass PID refresh instead of slow Uninstall registry scan!
    DWORD pMs = 0, pSt = 0, pWg = 0;
    ScanRunningWotbPids(pMs, pSt, pWg);
    uint64_t nowMs = GetTickCount64();
    lastProcCheckMs_ = nowMs;
    lastPrioGuardMs_ = nowMs;
    lastDisplayPollMs_ = nowMs;

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.phase = AppPhase::Active;
        snap_.activeClient = store;
        snap_.activePid = pid;
        snap_.monitorHz = monitorHz;
        snap_.targetFps = targetFps;
        snap_.inv.pidMs = pMs;
        snap_.inv.pidSteam = pSt;
        snap_.inv.pidWgc = pWg;
        if (pMs) snap_.inv.hasMs = true;
        snap_.needsCleanRelaunch = suggestRelaunch;
        refreshDisplaySummaryLocked(snap_);
        if (!allOk || report.failCount > 0) {
            snap_.bannerKind = BannerKind::Warning;
            snap_.bannerText = Pick6(lang,
                "Partial optimization on this Blitz build. Check updates.",
                "Часть модулей пропущена для этой версии Blitz.",
                "Optimisation partielle sur cette version de Blitz.",
                "Bu Blitz sürümünde kısmi optimizasyon uygulandı.",
                "تحسين جزئي لهذا الإصدار من Blitz. تحقق من التحديثات.",
                "Częściowa optymalizacja dla tej wersji Blitz.");
        } else if (suggestRelaunch) {
            snap_.bannerKind = BannerKind::RelaunchTip;
            snap_.bannerText = activePlan_.gpuMismatchNeedsRelaunch
                ? Pick6(lang,
                    "Blitz started on iGPU. Relaunch cleanly for discrete GPU.",
                    "Blitz запущен на iGPU. Перезапустите для dGPU.",
                    "Blitz lancé sur iGPU. Relancez pour le GPU dédié.",
                    "Blitz iGPU üzerinde başladı. Harici GPU için yeniden başlatın.",
                    "بدأت اللعبة على كرت مدمج. أعد التشغيل للكرت المنفصل.",
                    "Blitz uruchomiony na iGPU. Uruchom ponownie na dedykowanym GPU.")
                : Pick6(lang,
                    "Clean relaunch recommended to activate native DX11 Flip.",
                    "Рекомендуется перезапуск для активации DX11 Flip.",
                    "Relance recommandée pour activer DX11 Flip.",
                    "DX11 Flip için temiz yeniden başlatma önerilir.",
                    "يُنصح بإعادة التشغيل لتفعيل DX11 Flip.",
                    "Zalecane ponowne uruchomienie dla DX11 Flip.");
        }
    }
    emitToast(
        Pick6(lang,
              "CR1M Pro \xC2\xB7 Game optimized",
              "CR1M Pro \xC2\xB7 Игра оптимизирована",
              "CR1M Pro \xC2\xB7 Jeu optimisé",
              "CR1M Pro \xC2\xB7 Oyun optimize edildi",
              "CR1M Pro \xC2\xB7 تم تحسين اللعبة",
              "CR1M Pro \xC2\xB7 Gra zoptymalizowana"),
        StorePrettyName(store) + " \xC2\xB7 " + std::to_string(targetFps) + " FPS",
        false);
}

void AppController::applyLiveTargetFpsUpdateOnWorker(int newMonitorHz, int newTargetFps, bool forceSpinPacer) {
    if (!sess_.hProc || !proof_ || !proof_->isValid() || txtBuf_.empty() ||
        WaitForSingleObject(sess_.hProc, 0) != WAIT_TIMEOUT) {
        return;
    }
    sess_.forceSpinPacer = forceSpinPacer;
    PatchReport rep{};
    const RdataSlice* rdataPtr = rdata_.bytes.empty() ? nullptr : &rdata_;
    if (sess_.is64) {
        ApplyPatchesX64(sess_.hProc, sess_.baseAddr, txtBuf_, textRva_, iat_,
                        static_cast<uint32_t>(newTargetFps), rep, *proof_, &sess_, rdataPtr, &LoadOrFetchSignedSigManifest);
    } else {
        ApplyPatchesX86(sess_.hProc, sess_.baseAddr, txtBuf_, textRva_, iat_,
                        static_cast<uint32_t>(newTargetFps), rep, *proof_, &sess_, rdataPtr, &LoadOrFetchSignedSigManifest);
    }
    int effectiveFps = (rep.appliedTargetFps >= static_cast<uint32_t>(kMinTargetFps))
        ? static_cast<int>(rep.appliedTargetFps) : newTargetFps;
    if (trialWatchdog_.isActive()) trialWatchdog_.setTargetFps(static_cast<uint32_t>(effectiveFps));
    if (paidWatchdog_.isActive()) paidWatchdog_.setTargetFps(static_cast<uint32_t>(effectiveFps));
    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.monitorHz = newMonitorHz;
        snap_.targetFps = effectiveFps;
    }
}

void AppController::handleApplyPrefs(const ModConfig& updated, uint64_t prefsSeq) {
    UiSnapshot prev = getSnapshot();
    ModConfig next = updated;
    if (next.detectedCountry.empty()) next.detectedCountry = prev.cfg.detectedCountry;

    if (next.startWithWindows != prev.cfg.startWithWindows) {
        if (!SetWindowsStartupEnabled(next.startWithWindows)) {
            bool inTemp = IsPathInTempDirW(GetCurrentExePathConfigW());
            next.startWithWindows = IsWindowsStartupEnabled();
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.bannerKind = BannerKind::Warning;
            snap_.bannerText = inTemp
                ? Pick6(snap_.lang,
                    "Extract CR1M Pro out of Temp folder before enabling startup.",
                    "Распакуйте из Temp перед включением автозапуска.",
                    "Extrayez CR1M Pro du dossier Temp avant d'activer le démarrage.",
                    "Başlangıcı açmadan önce CR1M Pro'yu Temp klasöründen çıkarın.",
                    "انقل CR1M Pro خارج مجلد Temp قبل تفعيل التشغيل التلقائي.",
                    "Wypakuj CR1M Pro z folderu Temp przed włączeniem autostartu.")
                : Pick6(snap_.lang,
                    "Could not update Windows Startup shortcut (check permissions).",
                    "Не удалось обновить ярлык автозапуска Windows.",
                    "Impossible de modifier le raccourci de démarrage Windows.",
                    "Windows Başlangıç kısayolu güncellenemedi (izinleri kontrol edin).",
                    "تعذر تحديث اختصار بدء تشغيل Windows (تحقق من الأذونات).",
                    "Nie można zaktualizować skrótu autostartu Windows.");
        }
    }

    if (IsValidExplicitLangCode(next.language)) {
        SaveAndApplyUiLanguage(UiLangFromCode(next.language));
    } else {
        next.language = "AUTO";
        bool vpnActive = DetectActiveVpn();
        ResolveUiLanguageSilent("AUTO", "", false, next.detectedCountry, vpnActive);
        if (!vpnActive && next.language != prev.cfg.language) {
            startAsyncGeoLookup();
        }
    }

    SaveUserPrefs(next);

    bool fpsOrPacerChanged = (next.targetFpsOverride != prev.cfg.targetFpsOverride) ||
                             (next.smoothVrrCap != prev.cfg.smoothVrrCap) ||
                             (next.pacerMode != prev.cfg.pacerMode);
    bool pipelineChanged = (next.displayPipeline != prev.cfg.displayPipeline);
    bool vrrChanged = (next.autoVrr != prev.cfg.autoVrr);
    bool classicTurnedOn = (!prev.cfg.classicConsoleMode && next.classicConsoleMode);

    bool liveGameRunning = (sess_.hProc && WaitForSingleObject(sess_.hProc, 0) == WAIT_TIMEOUT);
    int monitorHz = liveGameRunning
        ? DetectProcessMonitorHz(sess_.pid, prev.monitorHz)
        : DetectMaxMonitorHz();
    int newTargetFps = ComputeSafeTargetFps(next, monitorHz);

    if ((fpsOrPacerChanged || newTargetFps != prev.targetFps) && liveGameRunning) {
        applyLiveTargetFpsUpdateOnWorker(monitorHz, newTargetFps, next.pacerMode == "SPIN");
        newTargetFps = getSnapshot().targetFps;
    }

    // Fast policy recompute without slow ADLX/NVAPI/EDID re-probe!
    if (pipelineChanged) {
        sessionPipelineOverride_.clear();
        PipelinePolicyInput pin{};
        pin.osMajor = vrr_.osMajor;
        pin.osBuild = vrr_.osBuild;
        pin.renderVendorId = vrr_.renderVendorId;
        pin.primaryVendorId = vrr_.primaryAdapterVendorId;
        pin.hasNvidiaGpu = vrr_.hasNvidiaGpu;
        pin.hasAmdGpu = vrr_.hasAmdGpu;
        pin.hasAmdDgpu = vrr_.hasAmdDgpu;
        pin.isHybridIgpuDisplay = vrr_.isHybridIgpuDisplay;
        pin.cfgPipeline = next.displayPipeline;
        pin.globalSwapBefore = vrr_.globalSwapBefore;
        pin.exeSwapBefore = SwapTokenState::Missing;
        pin.osFlipConfirmedActive = true;
        vrr_.preflightPlan = ResolveDisplayPipelinePolicy(pin);
        vrr_.useOsFlipUpgrade = (vrr_.preflightPlan.effectivePipeline == PipelineMode::OsFlipUpgrade);
        activePlan_ = vrr_.preflightPlan;
    }

    // Apply VRR immediately when user explicitly switches VRR to ON ("YES")!
    bool vrrAppliedNow = false;
    if (vrrChanged && next.autoVrr == "YES") {
        vrrAppliedNow = ApplyRecommendedVrrFixes(vrr_, true);
    }

    UiLang lang = GetUiLang();
    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.cfg = next;
        snap_.preferredClient = next.store;
        snap_.lang = lang;
        snap_.monitorHz = monitorHz;
        snap_.targetFps = newTargetFps;
        if (prefsSeq > snap_.appliedPrefsSeq) {
            snap_.appliedPrefsSeq = prefsSeq;
        }
        refreshDisplaySummaryLocked(snap_);
        if (classicTurnedOn) {
            snap_.bannerKind = BannerKind::ClassicCmdConfirm;
            snap_.bannerText = Pick6(lang,
                "Classic CMD terminal mode saved.",
                "Режим консоли CMD сохранён.",
                "Mode terminal CMD classique enregistré.",
                "Klasik CMD konsol modu kaydedildi.",
                "تم حفظ وضع موجه الأوامر الكلاسيكي.",
                "Zapisano klasyczny tryb konsoli CMD.");
        } else if (pipelineChanged && sess_.hProc && WaitForSingleObject(sess_.hProc, 0) == WAIT_TIMEOUT) {
            snap_.needsCleanRelaunch = true;
            snap_.bannerKind = BannerKind::RelaunchTip;
            snap_.bannerText = Pick6(lang,
                "Relaunch Blitz cleanly to apply the new DX11 pipeline.",
                "Перезапустите Blitz для применения DX11.",
                "Relancez Blitz pour appliquer le pipeline DX11.",
                "Yeni DX11 hattı için Blitz'i yeniden başlatın.",
                "أعد تشغيل Blitz لتطبيق مسار DX11 الجديد.",
                "Uruchom ponownie Blitz, aby zastosować DX11.");
        } else if (vrrChanged) {
            if (next.autoVrr == "NO" || next.autoVrr == "YES") {
                if (snap_.bannerKind == BannerKind::VrrFixPrompt) {
                    snap_.bannerKind = BannerKind::None;
                    snap_.bannerText.clear();
                }
            } else if (next.autoVrr == "ASK" && vrr_.needsPrompt && snap_.bannerKind == BannerKind::None) {
                snap_.bannerKind = BannerKind::VrrFixPrompt;
                snap_.bannerText = Pick6(lang,
                    "Display supports VRR. Enable VRR / FreeSync?",
                    "Экран поддерживает VRR. Включить VRR / FreeSync?",
                    "Écran compatible VRR. Activer VRR / FreeSync ?",
                    "Ekran VRR destekliyor. VRR / FreeSync açılsın mı?",
                    "الشاشة تدعم VRR. هل تريد تفعيل VRR / FreeSync؟",
                    "Ekran obsługuje VRR. Włączyć VRR / FreeSync?");
            }
        }
    }
    if (vrrChanged && next.autoVrr == "YES") {
        emitToast(
            Pick6(lang,
                  "CR1M Pro \xC2\xB7 VRR On",
                  "CR1M Pro \xC2\xB7 VRR Вкл",
                  "CR1M Pro \xC2\xB7 VRR Activé",
                  "CR1M Pro \xC2\xB7 VRR Açık",
                  "CR1M Pro \xC2\xB7 تم تفعيل VRR",
                  "CR1M Pro \xC2\xB7 VRR Włączony"),
            vrrAppliedNow
                ? Pick6(lang,
                        "Windows VRR & display sync enabled",
                        "Настройки VRR / FreeSync применены",
                        "VRR Windows et synchronisation activés",
                        "Windows VRR ve ekran senkronizasyonu etkin",
                        "تم تفعيل VRR ومزامنة الشاشة",
                        "Włączono Windows VRR i synchronizację")
                : Pick6(lang,
                        "VRR active (will enforce on game launch)",
                        "VRR активен (применяется при запуске)",
                        "VRR actif (appliqué au lancement)",
                        "VRR etkin (oyun başlatılırken uygulanır)",
                        "VRR مفعل (سيُطبق عند تشغيل اللعبة)",
                        "VRR aktywny (stosowany przy uruchomieniu)"));
    } else {
        publishSnapshot(false);
    }
}

void AppController::handleKeyActivationDone(Command& cmd) {
    UiLang lang = getSnapshot().lang;
    if (cmd.actOutcome == UiActivateOutcome::NeedsSpooferConfirm) {
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.keyActivationBusy = false;
            snap_.bannerKind = BannerKind::SpooferConfirm;
            snap_.pendingSpooferKey = cmd.strArg;
            snap_.bannerText = Pick6(lang,
                "HWID spoofer detected. Bind license key anyway?",
                "Обнаружен HWID спуфер. Привязать ключ всё равно?",
                "Spoofer HWID détecté. Lier la clé quand même ?",
                "HWID spoofer algılandı. Anahtar yine de bağlansın mı?",
                "تم رصد مغير HWID. ربط المفتاح على أي حال؟",
                "Wykryto spoofer HWID. Przypisać klucz mimo to?");
        }
        publishSnapshot(false);
        return;
    }

    if (cmd.actOutcome == UiActivateOutcome::Ok && cmd.actProof) {
        bool upgradedLive = false;
        if (trialWatchdog_.isActive()) {
            // Open real paid online session before handing off live from TrialWatchdog -> PaidLeaseWatchdog
            OnlineLeaseResponse liveLease{};
            std::optional<AuthProof> liveProof;
            ActivateStatus liveSt = StartOnlineSession(
                cmd.actSession.identity, cmd.actSession.licenseKey, liveLease, liveProof, &GetWatchdogHttpClient());
            if (liveSt == ActivateStatus::Ok && liveProof) {
                auth_.identity = cmd.actSession.identity;
                auth_.installId = cmd.actSession.installId;
                upgradedLive = trialWatchdog_.upgradeLiveAfterActivation(
                    cmd.actSession.licenseKey, std::move(*liveProof), &liveLease);
                if (upgradedLive) {
                    UiSnapshot cur = getSnapshot();
                    paidWatchdog_.start(&auth_, &sess_, &(*proof_), static_cast<uint32_t>(cur.targetFps));
                }
            } else {
                {
                    std::lock_guard<std::mutex> lk(snapMu_);
                    snap_.keyActivationBusy = false;
                    if (liveSt == ActivateStatus::SwitchCooldown && liveLease.retryAfterSec > 0) {
                        snap_.cooldownRetryAfterSec = liveLease.retryAfterSec;
                    }
                    snap_.keyErrorText = ActivateErrorMessage(liveSt, lang, liveLease.retryAfterSec);
                }
                publishSnapshot(false);
                return;
            }
        } else {
            proof_ = std::move(cmd.actProof);
            auth_.identity = cmd.actSession.identity;
            auth_.installId = cmd.actSession.installId;
            auth_.licensed = true;
            auth_.hasSavedPaidKey = true;
            auth_.trialActive = false;
            auth_.licenseKey = cmd.actSession.licenseKey;
            auth_.paidSeatEpoch = cmd.actSession.paidSeatEpoch;
            auth_.paidLeaseTtlSec = cmd.actSession.paidLeaseTtlSec;
            auth_.paidHeartbeatSec = cmd.actSession.paidHeartbeatSec;
            auth_.cooldownRetryAfterSec = 0;
        }

        if (!upgradedLive && sess_.hProc && WaitForSingleObject(sess_.hProc, 0) == WAIT_TIMEOUT &&
            proof_ && proof_->isValid() && !txtBuf_.empty()) {
            OnlineLeaseResponse liveLease{};
            std::optional<AuthProof> liveProof;
            if (StartOnlineSession(auth_.identity, auth_.licenseKey, liveLease, liveProof, &GetWatchdogHttpClient()) == ActivateStatus::Ok && liveProof) {
                proof_ = std::move(liveProof);
                auth_.paidSessionId = liveLease.sessionId;
                auth_.paidNextNonce = liveLease.nextNonce;
                auth_.paidSeatEpoch = liveLease.seatEpoch;
                auth_.paidLeaseTtlSec = liveLease.ttlSec;
                auth_.paidHeartbeatSec = liveLease.heartbeatSec;
                UiSnapshot cur = getSnapshot();
                AcquireHighResTimerPeriod();
                ApplySystemPerformanceOptimizations(sess_.hProc, sess_.pid, &sess_, activePlan_.allowSwapEffectUpgradeWrite);
                PatchReport rep{};
                const RdataSlice* rdataPtr = rdata_.bytes.empty() ? nullptr : &rdata_;
                if (sess_.is64) {
                    ApplyPatchesX64(sess_.hProc, sess_.baseAddr, txtBuf_, textRva_, iat_,
                                    static_cast<uint32_t>(cur.targetFps), rep, *proof_, &sess_, rdataPtr, &LoadOrFetchSignedSigManifest);
                } else {
                    ApplyPatchesX86(sess_.hProc, sess_.baseAddr, txtBuf_, textRva_, iat_,
                                    static_cast<uint32_t>(cur.targetFps), rep, *proof_, &sess_, rdataPtr, &LoadOrFetchSignedSigManifest);
                }
                paidWatchdog_.start(&auth_, &sess_, &(*proof_), static_cast<uint32_t>(cur.targetFps));
                upgradedLive = true;
            }
        }

        if (!upgradedLive && sess_.hProc) {
            // Prior session was paused/reverted and live re-apply did not start; release stale handle cleanly
            cleanupActiveSessionOnWorker(false, false);
        }

        {
            std::lock_guard<std::mutex> lk(snapMu_);
            snap_.keyActivationBusy = false;
            snap_.keyErrorText.clear();
            snap_.authState = AuthProbeState::Licensed;
            snap_.cooldownRetryAfterSec = 0;
            snap_.maskedKey = MaskLicenseKeyForDisplay(auth_.licenseKey);
            snap_.pendingSpooferKey.clear();
            snap_.phase = upgradedLive ? AppPhase::Active : AppPhase::Ready;
            if (!cmd.actSavedAny) {
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(lang,
                    "Key active, but Windows Defender blocked local key save.",
                    "Ключ активен, но Defender заблокировал сохранение.",
                    "Clé active, mais Windows Defender a bloqué la sauvegarde.",
                    "Anahtar etkin ancak Windows Defender kaydı engelledi.",
                    "المفتاح مفعل لكن أمان Windows منع الحفظ المحلي.",
                    "Klucz aktywny, lecz Defender zablokował zapis.");
            } else {
                snap_.bannerKind = BannerKind::None;
                snap_.bannerText.clear();
            }
        }
        emitToast(
            Pick6(lang,
                  "CR1M Pro \xC2\xB7 Pro Unlocked",
                  "CR1M Pro \xC2\xB7 Pro активирован",
                  "CR1M Pro \xC2\xB7 Pro débloqué",
                  "CR1M Pro \xC2\xB7 Pro Etkinleştirildi",
                  "CR1M Pro \xC2\xB7 تم تفعيل Pro",
                  "CR1M Pro \xC2\xB7 Odblokowano Pro"),
            upgradedLive
                ? Pick6(lang, "Upgraded live cleanly", "Активировано без перезапуска", "Activé à chaud", "Kesintisiz yükseltildi", "تم الترقية فوراً", "Aktywowano na żywo")
                : Pick6(lang, "Active on this PC (hardware free)", "Активировано на этом ПК", "Actif sur ce PC", "Bu PC'de etkinleştirildi", "نشط على هذا الجهاز", "Aktywne na tym PC"));
        return;
    }

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.keyActivationBusy = false;
        if (cmd.actErr == ActivateStatus::SwitchCooldown && cmd.actSession.cooldownRetryAfterSec > 0) {
            snap_.cooldownRetryAfterSec = cmd.actSession.cooldownRetryAfterSec;
        }
        snap_.keyErrorText = ActivateErrorMessage(cmd.actErr, lang, cmd.actSession.cooldownRetryAfterSec);
    }
    publishSnapshot(false);
}

void AppController::handleInstallOta() {
    if (!hasOtaManifest_) return;
    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.phase = AppPhase::Updating;
        snap_.bannerKind = BannerKind::None;
        snap_.bannerText.clear();
    }
    publishSnapshot(false);

    if (trialWatchdog_.isActive() || paidWatchdog_.isActive() || sess_.hProc) {
        cleanupActiveSessionOnWorker(true, false);
    }

    if (notifyHwnd_ && otaExitMsg_) {
        DWORD_PTR res = 0;
        SendMessageTimeoutW(notifyHwnd_, otaExitMsg_, 1, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 2000, &res);
    }

    if (PerformVerifiedOtaUpdate(otaManifest_, false)) {
        if (notifyHwnd_ && otaExitMsg_) {
            PostMessageW(notifyHwnd_, otaExitMsg_, 2, 0);
        }
        return;
    }

    {
        std::lock_guard<std::mutex> lk(snapMu_);
        snap_.phase = (sess_.hProc && WaitForSingleObject(sess_.hProc, 0) == WAIT_TIMEOUT)
            ? AppPhase::Active : AppPhase::Ready;
        snap_.bannerKind = BannerKind::Error;
        snap_.bannerText = Pick6(snap_.lang,
            "Update failed. Download latest release at cr1m.net/buy",
            "Ошибка обновления. Скачайте на cr1m.net/buy",
            "Échec de mise à jour. Téléchargez sur cr1m.net/buy",
            "Güncelleme başarısız. cr1m.net/buy adresinden indirin",
            "فشل التحديث. حمّل أحدث إصدار من cr1m.net/buy",
            "Błąd aktualizacji. Pobierz z cr1m.net/buy");
    }
    publishSnapshot(true);
}

void AppController::handleRelaunchVanilla() {
    ClientInventory inv = DiscoverClients();
    std::string runStore;
    DWORD runPid = 0;
    if (inv.pidMs) { runStore = "MSSTORE"; runPid = inv.pidMs; }
    else if (inv.pidSteam) { runStore = "STEAM"; runPid = inv.pidSteam; }
    else if (inv.pidWgc) { runStore = "WGC"; runPid = inv.pidWgc; }
    if (runPid == 0) return;

    std::wstring fb;
    HANDLE hq = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, runPid);
    if (hq) {
        wchar_t buf[MAX_PATH * 2]{};
        DWORD len = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));
        if (QueryFullProcessImageNameW(hq, 0, buf, &len) && len > 0) fb.assign(buf, len);
        CloseHandle(hq);
    }
    HANDLE dummy = NULL;
    bool ok = TerminateAndRelaunchClient(runStore, runPid, dummy, inv, false, nullptr, fb);
    if (ok) {
        emitToast("CR1M Pro", StorePrettyName(runStore) + " restarted");
    }
}

void AppController::pollLiveSessionOnWorker() {
    uint64_t now = GetTickCount64();

    // 1. Live Trial Watchdog (250ms cadence) + 1s CM70 QPC lease renewal
    if (trialWatchdog_.isActive() && (now - lastTrialTickMs_) >= 250ULL) {
        lastTrialTickMs_ = now;
        TrialTickResult tr = trialWatchdog_.tick();
        if (tr.gameExited) {
            cleanupActiveSessionOnWorker(true, false);
            DWORD pMs = 0, pSt = 0, pWg = 0;
            ScanRunningWotbPids(pMs, pSt, pWg);
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.phase = AppPhase::Ready;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.trialRemainingSec = auth_.trialRemainingSec;
                snap_.inv.pidMs = pMs;
                snap_.inv.pidSteam = pSt;
                snap_.inv.pidWgc = pWg;
                snap_.blitzRunningVanilla = (pMs || pSt || pWg);
            }
            publishSnapshot(false);
        } else if (tr.expired) {
            cleanupActiveSessionOnWorker(true, true);
            DWORD pMs = 0, pSt = 0, pWg = 0;
            ScanRunningWotbPids(pMs, pSt, pWg);
            UiLang lang = UiLang::EN;
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                lang = snap_.lang;
                snap_.authState = AuthProbeState::TrialExpired;
                snap_.phase = AppPhase::AttentionRequired;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.trialRemainingSec = 0;
                snap_.inv.pidMs = pMs;
                snap_.inv.pidSteam = pSt;
                snap_.inv.pidWgc = pWg;
                snap_.blitzRunningVanilla = (pMs || pSt || pWg);
            }
            emitToast(
                Pick6(lang, "CR1M Pro \xC2\xB7 Test Drive Ended", "CR1M Pro \xC2\xB7 Тест завершён", "CR1M Pro \xC2\xB7 Essai terminé", "CR1M Pro \xC2\xB7 Deneme bitti", "CR1M Pro \xC2\xB7 انتهت التجربة", "CR1M Pro \xC2\xB7 Próba zakończona"),
                Pick6(lang, "Paste your key to unlock Pro", "Вставьте ключ для Pro", "Collez votre clé pour Pro", "Pro için anahtarınızı yapıştırın", "الصق مفتاحك لتفعيل Pro", "Wklej klucz, aby odblokować Pro"),
                true);
            publishSnapshot(true);
        } else if (tr.offlinePaused) {
            trialWatchdog_.stopAndRevert(false, false);
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.phase = AppPhase::Ready;
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(snap_.lang,
                    "Lost cr1m.net connection for 3 min; trial paused.",
                    "Связь с cr1m.net потеряна (3 мин); тест на паузе.",
                    "Connexion cr1m.net perdue (3 min) ; essai en pause.",
                    "cr1m.net bağlantısı 3 dk kesildi; deneme duraklatıldı.",
                    "انقطع الاتصال بـ cr1m.net لـ 3 دقائق؛ أُوقفت التجربة.",
                    "Utracono połączenie z cr1m.net (3 min); próba wstrzymana.");
            }
            publishSnapshot(true);
        } else {
            bool changed = false;
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                if (snap_.trialRemainingSec != tr.remainingSec) {
                    snap_.trialRemainingSec = tr.remainingSec;
                    changed = true;
                }
            }
            if (changed) publishSnapshot(false);
        }
    }

    // 2. Active Licensed Session Guard + Paid Online Lease Watchdog (1 Hz process & lease tick, 0.2 Hz prio guard)
    if (sess_.hProc && !trialWatchdog_.isActive() && (now - lastProcCheckMs_) >= 1000ULL) {
        lastProcCheckMs_ = now;
        PaidLeaseTickResult pr{};
        if (paidWatchdog_.isActive()) {
            pr = paidWatchdog_.tick();
        } else if (WaitForSingleObject(sess_.hProc, 0) != WAIT_TIMEOUT) {
            pr.gameExited = true;
        }

        if (pr.gameExited) {
            cleanupActiveSessionOnWorker(false, false);
            DWORD pMs = 0, pSt = 0, pWg = 0;
            ScanRunningWotbPids(pMs, pSt, pWg);
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                snap_.phase = (snap_.authState == AuthProbeState::Licensed ||
                               snap_.authState == AuthProbeState::TrialAvailable)
                    ? AppPhase::Ready : AppPhase::AttentionRequired;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.needsCleanRelaunch = false;
                snap_.inv.pidMs = pMs;
                snap_.inv.pidSteam = pSt;
                snap_.inv.pidWgc = pWg;
                snap_.blitzRunningVanilla = (pMs || pSt || pWg);
            }
            publishSnapshot(false);
        } else if (pr.superseded) {
            paidWatchdog_.stopAndRevert(false, false);
            if (proof_) proof_->revoke();
            proof_.reset();
            cleanupActiveSessionOnWorker(false, false);
            UiLang lang = UiLang::EN;
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                lang = snap_.lang;
                snap_.authState = AuthProbeState::PaidCooldown;
                snap_.cooldownRetryAfterSec = (pr.retryAfterSec > 0) ? pr.retryAfterSec : 86400ULL;
                snap_.phase = AppPhase::AttentionRequired;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(lang,
                    "License moved to another PC. Blitz reverted safely to 60 FPS.",
                    "Лицензия перенесена на другой ПК. Blitz возвращён на 60 FPS.",
                    "Licence déplacée sur un autre PC. Blitz remis à 60 FPS.",
                    "Lisans başka bir PC'ye taşındı. Blitz güvenle 60 FPS'ye döndü.",
                    "تم نقل الترخيص إلى جهاز آخر. عادت Blitz بأمان إلى 60 FPS.",
                    "Licencja przeniesiona na inny PC. Blitz wrócił do 60 FPS.");
            }
            emitToast(
                Pick6(lang, "CR1M Pro \xC2\xB7 Seat Moved", "CR1M Pro \xC2\xB7 Ключ перенесён", "CR1M Pro \xC2\xB7 Licence déplacée", "CR1M Pro \xC2\xB7 Lisans Taşındı", "CR1M Pro \xC2\xB7 تم نقل المقعد", "CR1M Pro \xC2\xB7 Licencja przeniesiona"),
                Pick6(lang, "Active on another Windows PC", "Активно на другом ПК Windows", "Actif sur un autre PC Windows", "Başka bir Windows PC'de aktif", "نشط على جهاز Windows آخر", "Aktywne na innym komputerze"),
                true);
            publishSnapshot(true);
        } else if (pr.transfersLocked) {
            paidWatchdog_.stopAndRevert(false, false);
            if (proof_) proof_->revoke();
            proof_.reset();
            cleanupActiveSessionOnWorker(false, false);
            UiLang lang = UiLang::EN;
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                lang = snap_.lang;
                snap_.authState = AuthProbeState::PaidTransfersLocked;
                snap_.phase = AppPhase::AttentionRequired;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = ActivateErrorMessage(ActivateStatus::TransfersLocked, lang);
            }
            publishSnapshot(true);
        } else if (pr.revoked) {
            paidWatchdog_.stopAndRevert(false, false);
            DeleteLicenseReceiptAllSlots();
            if (proof_) proof_->revoke();
            proof_.reset();
            auth_.licensed = false;
            auth_.hasSavedPaidKey = false;
            cleanupActiveSessionOnWorker(false, false);
            UiLang lang = UiLang::EN;
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                lang = snap_.lang;
                snap_.authState = AuthProbeState::LicenseRevoked;
                snap_.phase = AppPhase::AttentionRequired;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.maskedKey.clear();
                snap_.bannerKind = BannerKind::Error;
                snap_.bannerText = ActivateErrorMessage(ActivateStatus::Revoked, lang);
            }
            publishSnapshot(true);
        } else if (pr.offlineExpired) {
            paidWatchdog_.stopAndRevert(false, false);
            if (proof_) proof_->revoke();
            proof_.reset();
            cleanupActiveSessionOnWorker(false, false);
            UiLang lang = UiLang::EN;
            {
                std::lock_guard<std::mutex> lk(snapMu_);
                lang = snap_.lang;
                snap_.authState = AuthProbeState::PaidOffline;
                snap_.phase = AppPhase::AttentionRequired;
                snap_.activeClient.clear();
                snap_.activePid = 0;
                snap_.bannerKind = BannerKind::Warning;
                snap_.bannerText = Pick6(lang,
                    "Lost cr1m.net connection; paused safely at 60 FPS. Reconnect & Retry.",
                    "Связь с cr1m.net потеряна; пауза на 60 FPS. Нажмите Повторить.",
                    "Connexion cr1m.net perdue ; pause à 60 FPS. Reconnectez et réessayez.",
                    "cr1m.net bağlantısı kesildi; 60 FPS'de duraklatıldı. Yeniden deneyin.",
                    "انقطع الاتصال بـ cr1m.net؛ توقف بأمان على 60 FPS. أعد الاتصال.",
                    "Utracono połączenie z cr1m.net; pauza 60 FPS. Spróbuj ponownie.");
            }
            publishSnapshot(true);
        } else if ((now - lastPrioGuardMs_) >= 5000ULL) {
            lastPrioGuardMs_ = now;
            if (GetPriorityClass(sess_.hProc) != HIGH_PRIORITY_CLASS) {
                SetPriorityClass(sess_.hProc, HIGH_PRIORITY_CLASS);
            }
        }
    }

    // 2b. Display-Adaptive Monitor Hz Guard (5s cadence while Blitz is live):
    // Detects moving Blitz between monitors or laptop AC/battery refresh rate changes and adapts live!
    if (sess_.hProc && (now - lastDisplayPollMs_) >= 5000ULL &&
        WaitForSingleObject(sess_.hProc, 0) == WAIT_TIMEOUT) {
        lastDisplayPollMs_ = now;
        UiSnapshot cur = getSnapshot();
        int liveHz = DetectProcessMonitorHz(sess_.pid, cur.monitorHz);
        int desiredFps = ComputeSafeTargetFps(cur.cfg, liveHz);
        if (liveHz != cur.monitorHz) {
            applyLiveTargetFpsUpdateOnWorker(liveHz, desiredFps, cur.cfg.pacerMode == "SPIN");
            publishSnapshot(false);
        }
    }

    // 3. Lightweight Background PID + OTA Check:
    // ONLY runs when window IS visible and NO game session is active (0.00% CPU when hidden in tray or gaming!).
    if (initialized_ && !sess_.hProc && windowVisible_.load(std::memory_order_acquire) &&
        (now - lastPidPollMs_) >= 5000ULL) {
        lastPidPollMs_ = now;
        DWORD pMs = 0, pSt = 0, pWg = 0;
        ScanRunningWotbPids(pMs, pSt, pWg);

        bool otaChanged = false;
        if (!hasOtaManifest_ && !startupOpts_.noOta) {
            SignedReleaseManifest m{};
            if (TryConsumeVerifiedOtaUpdate(m, 0u)) {
                otaManifest_ = m;
                hasOtaManifest_ = true;
                otaChanged = true;
            }
        }
        bool invChanged = false;
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            if (snap_.inv.pidMs != pMs ||
                snap_.inv.pidSteam != pSt ||
                snap_.inv.pidWgc != pWg) {
                snap_.inv.pidMs = pMs;
                snap_.inv.pidSteam = pSt;
                snap_.inv.pidWgc = pWg;
                if (pMs) snap_.inv.hasMs = true;
                snap_.blitzRunningVanilla = (pMs || pSt || pWg);
                invChanged = true;
            }
            if (otaChanged) {
                snap_.otaReady = true;
                snap_.otaVersion = otaManifest_.version;
            }
        }
        if (invChanged || otaChanged) publishSnapshot(false);
    }
}

void AppController::workerMain() {
    HRESULT hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool comOk = SUCCEEDED(hrCom);

    while (!stopRequested_.load(std::memory_order_acquire)) {
        Command cmd{};
        bool hasCmd = false;
        {
            std::unique_lock<std::mutex> lk(queueMu_);
            bool isHiddenIdle = initialized_ && !windowVisible_.load(std::memory_order_acquire) &&
                                !sess_.hProc && !trialWatchdog_.isActive();
            if (isHiddenIdle) {
                // TRUE 0.00% CPU IDLE IN TRAY: Zero periodic wakeups until user clicks tray/window or exits!
                queueCv_.wait(lk, [&]() {
                    return stopRequested_.load(std::memory_order_acquire) ||
                           !queue_.empty() ||
                           windowVisible_.load(std::memory_order_acquire);
                });
            } else {
                auto waitDur = trialWatchdog_.isActive()
                    ? std::chrono::milliseconds(250)
                    : (sess_.hProc ? std::chrono::milliseconds(1000) : std::chrono::milliseconds(5000));
                queueCv_.wait_for(lk, waitDur, [&]() {
                    return stopRequested_.load(std::memory_order_acquire) || !queue_.empty();
                });
            }
            if (stopRequested_.load(std::memory_order_acquire)) break;
            if (!queue_.empty()) {
                cmd = std::move(queue_.front());
                queue_.pop_front();
                hasCmd = true;
            }
        }

        if (hasCmd) {
            switch (cmd.type) {
                case CmdType::Init:
                    handleInit();
                    break;
                case CmdType::ActivatePreferred:
                    handleActivatePreferred(cmd.boolArg);
                    break;
                case CmdType::LaunchClient:
                    handleLaunchOrSwitch(cmd.strArg, cmd.boolArg);
                    break;
                case CmdType::SetPreferred: {
                    ModConfig next = getSnapshot().cfg;
                    if (cmd.strArg == "MSSTORE" || cmd.strArg == "STEAM" || cmd.strArg == "WGC" || cmd.strArg == "AUTO") {
                        next.store = (next.store == cmd.strArg) ? "AUTO" : cmd.strArg;
                        SaveUserPrefs(next);
                        {
                            std::lock_guard<std::mutex> lk(snapMu_);
                            snap_.cfg = next;
                            snap_.preferredClient = next.store;
                        }
                        publishSnapshot(false);
                    }
                    break;
                }
                case CmdType::ApplyPrefs:
                    handleApplyPrefs(cmd.cfgArg, cmd.seqArg);
                    break;
                case CmdType::ApplyVrrFix: {
                    ApplyRecommendedVrrFixes(vrr_, true);
                    UiLang lang = UiLang::EN;
                    {
                        std::lock_guard<std::mutex> lk(snapMu_);
                        lang = snap_.lang;
                        refreshDisplaySummaryLocked(snap_);
                        if (snap_.bannerKind == BannerKind::VrrFixPrompt) {
                            snap_.bannerKind = BannerKind::None;
                            snap_.bannerText.clear();
                        }
                    }
                    emitToast(
                        Pick6(lang, "CR1M Pro \xC2\xB7 VRR Enabled", "CR1M Pro \xC2\xB7 VRR включён", "CR1M Pro \xC2\xB7 VRR activé", "CR1M Pro \xC2\xB7 VRR Etkin", "CR1M Pro \xC2\xB7 تم تفعيل VRR", "CR1M Pro \xC2\xB7 VRR włączony"),
                        vrr_.manualControlPanelNeeded
                            ? Pick6(lang, "Windows VRR enabled; verify GPU panel", "Windows VRR включён; проверьте панель GPU", "VRR Windows activé ; vérifiez le panneau GPU", "Windows VRR açık; GPU panelini doğrulayın", "تم تفعيل Windows VRR؛ تحقق من لوحة GPU", "Windows VRR włączony; sprawdź panel GPU")
                            : Pick6(lang, "Windows VRR & display sync enabled", "Windows VRR и синхронизация включены", "VRR Windows et synchronisation activés", "Windows VRR ve ekran senkronizasyonu etkin", "تم تفعيل Windows VRR ومزامنة الشاشة", "Włączono Windows VRR i synchronizację"));
                    break;
                }
                case CmdType::OpenGpuApp:
                    OpenGpuAppForVrr(vrr_);
                    break;
                case CmdType::CheckUpdates: {
                    ResetAsyncOtaUpdateCheck();
                    StartAsyncOtaUpdateCheck();
                    UiLang lang = getSnapshot().lang;
                    SignedReleaseManifest m{};
                    if (TryConsumeVerifiedOtaUpdate(m, 3000u)) {
                        otaManifest_ = m;
                        hasOtaManifest_ = true;
                        {
                            std::lock_guard<std::mutex> lk(snapMu_);
                            snap_.otaReady = true;
                            snap_.otaVersion = m.version;
                        }
                        emitToast(
                            Pick6(lang, "CR1M Pro \xC2\xB7 Update Ready", "CR1M Pro \xC2\xB7 Доступно обновление", "CR1M Pro \xC2\xB7 Mise à jour prête", "CR1M Pro \xC2\xB7 Güncelleme Hazır", "CR1M Pro \xC2\xB7 يتوفر تحديث", "CR1M Pro \xC2\xB7 Dostępna aktualizacja"),
                            "v" + m.version + " (RSA 2048)",
                            true);
                    } else {
                        emitToast(
                            Pick6(lang, "CR1M Pro \xC2\xB7 Up to Date", "CR1M Pro \xC2\xB7 Актуальная версия", "CR1M Pro \xC2\xB7 À jour", "CR1M Pro \xC2\xB7 Güncel", "CR1M Pro \xC2\xB7 محدث لآخر إصدار", "CR1M Pro \xC2\xB7 Aktualna wersja"),
                            "v" + std::string(kModVersion));
                    }
                    break;
                }
                case CmdType::InstallOta:
                    handleInstallOta();
                    break;
                case CmdType::RelaunchVanilla:
                    handleRelaunchVanilla();
                    break;
                case CmdType::RelaunchClassicCmd: {
                    ModConfig next = getSnapshot().cfg;
                    next.classicConsoleMode = true;
                    SaveUserPrefs(next);
                    if (trialWatchdog_.isActive() || paidWatchdog_.isActive() || sess_.hProc) {
                        cleanupActiveSessionOnWorker(true, false);
                    }
                    if (notifyHwnd_ && relaunchCmdMsg_) {
                        PostMessageW(notifyHwnd_, relaunchCmdMsg_, 0, 0);
                    }
                    break;
                }
                case CmdType::RefreshAll: {
                    UiSnapshot curSnap = getSnapshot();
                    ModConfig cfg = curSnap.cfg;
                    vrr_ = AuditVrrHardware(cfg);
                    activePlan_ = vrr_.preflightPlan;
                    bool liveGame = (sess_.hProc && WaitForSingleObject(sess_.hProc, 0) == WAIT_TIMEOUT);
                    int monHz = liveGame
                        ? DetectProcessMonitorHz(sess_.pid, DetectMaxMonitorHz())
                        : DetectMaxMonitorHz();
                    int tgtFps = ComputeSafeTargetFps(cfg, monHz);
                    if (liveGame && (monHz != curSnap.monitorHz || tgtFps != curSnap.targetFps)) {
                        applyLiveTargetFpsUpdateOnWorker(monHz, tgtFps, cfg.pacerMode == "SPIN");
                        tgtFps = getSnapshot().targetFps;
                    }
                    ClientInventory inv = DiscoverClients();
                    lastInstallScanMs_ = GetTickCount64();
                    lastPidPollMs_ = lastInstallScanMs_;
                    lastDisplayPollMs_ = lastInstallScanMs_;

                    // Also re-probe online seat/trial status if currently blocked or retrying
                    bool shouldReprobe = !sess_.hProc && (
                        !proof_ || !proof_->isValid() ||
                        curSnap.authState == AuthProbeState::PaidCooldown ||
                        curSnap.authState == AuthProbeState::PaidTransfersLocked ||
                        curSnap.authState == AuthProbeState::PaidOffline ||
                        curSnap.authState == AuthProbeState::TrialOffline ||
                        curSnap.authState == AuthProbeState::TrialRateLimited ||
                        curSnap.authState == AuthProbeState::TrialServerError);
                    AuthProbeResult pr{};
                    if (shouldReprobe) {
                        pr = ProbeAuthAndTrialStatus(auth_, proof_);
                    }

                    {
                        std::lock_guard<std::mutex> lk(snapMu_);
                        snap_.inv = inv;
                        snap_.monitorHz = monHz;
                        snap_.targetFps = tgtFps;
                        snap_.blitzRunningVanilla = (inv.pidMs || inv.pidSteam || inv.pidWgc);
                        if (shouldReprobe) {
                            snap_.authState = pr.state;
                            snap_.trialRemainingSec = pr.trialRemainingSec;
                            snap_.cooldownRetryAfterSec = pr.cooldownRetryAfterSec;
                            snap_.maskedKey = (auth_.licensed || auth_.hasSavedPaidKey)
                                ? MaskLicenseKeyForDisplay(auth_.licenseKey) : "";
                            if (pr.state == AuthProbeState::Licensed || pr.state == AuthProbeState::TrialAvailable) {
                                snap_.phase = AppPhase::Ready;
                                if (snap_.bannerKind == BannerKind::Error || snap_.bannerKind == BannerKind::Warning) {
                                    snap_.bannerKind = BannerKind::None;
                                    snap_.bannerText.clear();
                                }
                            } else {
                                snap_.phase = AppPhase::AttentionRequired;
                            }
                        }
                        refreshDisplaySummaryLocked(snap_);
                    }
                    publishSnapshot(false);
                    break;
                }
                case CmdType::RefreshPidsOnly: {
                    RefreshWinVrrRegStatus(vrr_);
                    uint64_t nowMs = GetTickCount64();
                    if ((nowMs - lastInstallScanMs_) >= 30000ULL && !sess_.hProc) {
                        ClientInventory inv = DiscoverClients();
                        lastInstallScanMs_ = nowMs;
                        lastPidPollMs_ = nowMs;
                        int monHz = DetectMaxMonitorHz();
                        ModConfig cfg = getSnapshot().cfg;
                        int tgtFps = ComputeSafeTargetFps(cfg, monHz);
                        bool changed = false;
                        {
                            std::lock_guard<std::mutex> lk(snapMu_);
                            if (snap_.inv.hasMs != inv.hasMs || snap_.inv.steamExe != inv.steamExe ||
                                snap_.inv.wgcExe != inv.wgcExe || snap_.inv.pidMs != inv.pidMs ||
                                snap_.inv.pidSteam != inv.pidSteam || snap_.inv.pidWgc != inv.pidWgc ||
                                snap_.monitorHz != monHz || snap_.targetFps != tgtFps ||
                                snap_.winVrrEnabled != vrr_.winVrrRegEnabled) {
                                snap_.inv = inv;
                                snap_.monitorHz = monHz;
                                snap_.targetFps = tgtFps;
                                snap_.blitzRunningVanilla = (inv.pidMs || inv.pidSteam || inv.pidWgc);
                                refreshDisplaySummaryLocked(snap_);
                                changed = true;
                            }
                        }
                        if (changed) publishSnapshot(false);
                    } else if (!sess_.hProc) {
                        lastPidPollMs_ = nowMs;
                        DWORD pMs = 0, pSt = 0, pWg = 0;
                        ScanRunningWotbPids(pMs, pSt, pWg);
                        bool changed = false;
                        {
                            std::lock_guard<std::mutex> lk(snapMu_);
                            if (snap_.inv.pidMs != pMs || snap_.inv.pidSteam != pSt || snap_.inv.pidWgc != pWg ||
                                snap_.winVrrEnabled != vrr_.winVrrRegEnabled) {
                                snap_.inv.pidMs = pMs;
                                snap_.inv.pidSteam = pSt;
                                snap_.inv.pidWgc = pWg;
                                if (pMs) snap_.inv.hasMs = true;
                                snap_.blitzRunningVanilla = (pMs || pSt || pWg);
                                refreshDisplaySummaryLocked(snap_);
                                changed = true;
                            }
                        }
                        if (changed) publishSnapshot(false);
                    }
                    break;
                }
                case CmdType::GeoCountryResolved: {
                    ModConfig next = getSnapshot().cfg;
                    // Only apply IP country language if user is still on AUTO (never override manual choice!)
                    if (next.language == "AUTO" && startupOpts_.cliLang.empty()) {
                        bool vpnActive = cmd.boolArg || DetectActiveVpn();
                        if (vpnActive) {
                            if (GetUiLang() != UiLang::EN) {
                                SetUiLang(UiLang::EN);
                                {
                                    std::lock_guard<std::mutex> lk(snapMu_);
                                    snap_.lang = UiLang::EN;
                                }
                                publishSnapshot(false);
                            }
                        } else if (!cmd.strArg.empty()) {
                            UiLang resolved = MapCountryCodeToLang(cmd.strArg, DetectOsLocaleLang());
                            bool countryChanged = (next.detectedCountry != cmd.strArg);
                            bool langChanged = (GetUiLang() != resolved);
                            if (countryChanged || langChanged) {
                                next.detectedCountry = cmd.strArg;
                                SetUiLang(resolved);
                                SaveUserPrefs(next);
                                {
                                    std::lock_guard<std::mutex> lk(snapMu_);
                                    snap_.cfg = next;
                                    snap_.lang = resolved;
                                }
                                publishSnapshot(false);
                            }
                        }
                    }
                    break;
                }
                case CmdType::KeyActivationDone:
                    handleKeyActivationDone(cmd);
                    break;
            }
        }

        pollLiveSessionOnWorker();
    }

    cleanupActiveSessionOnWorker(auth_.trialActive, false);
    if (proof_) proof_->revoke();
    if (comOk) CoUninitialize();
}

} // namespace cr1m
