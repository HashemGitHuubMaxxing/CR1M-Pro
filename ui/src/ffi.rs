use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ClientInventorySnap {
    pub has_ms: bool,
    pub has_steam: bool,
    pub has_wgc: bool,
    pub pid_ms: u32,
    pub pid_steam: u32,
    pub pid_wgc: u32,
}

impl ClientInventorySnap {
    pub fn is_installed(&self, store: &str) -> bool {
        match store {
            "MSSTORE" => self.has_ms,
            "STEAM" => self.has_steam,
            "WGC" => self.has_wgc,
            _ => false,
        }
    }

    pub fn pid_for(&self, store: &str) -> u32 {
        match store {
            "MSSTORE" => self.pid_ms,
            "STEAM" => self.pid_steam,
            "WGC" => self.pid_wgc,
            _ => 0,
        }
    }

    pub fn installed_count(&self) -> usize {
        (self.has_ms as usize) + (self.has_steam as usize) + (self.has_wgc as usize)
    }

    pub fn single_installed_store(&self) -> Option<&'static str> {
        if self.installed_count() != 1 {
            return None;
        }
        if self.has_ms {
            Some("MSSTORE")
        } else if self.has_steam {
            Some("STEAM")
        } else if self.has_wgc {
            Some("WGC")
        } else {
            None
        }
    }
}

fn default_text_size() -> String {
    "NORMAL".to_string()
}

fn default_smooth_vrr_cap() -> bool {
    true
}

fn default_gpu_panel_vendor() -> String {
    "WINDOWS".to_string()
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ModConfigSnap {
    pub target_fps_override: i32,
    #[serde(default = "default_smooth_vrr_cap")]
    pub smooth_vrr_cap: bool,
    pub store: String,
    pub auto_vrr: String,
    pub language: String,
    pub display_pipeline: String,
    pub pacer_mode: String,
    pub theme: String,
    #[serde(default = "default_text_size")]
    pub text_size: String,
    #[serde(default)]
    pub detected_country: String,
    pub tray_left_click: String,
    pub minimize_on_close: bool,
    pub start_with_windows: bool,
    pub classic_console_mode: bool,
    #[serde(default)]
    pub window_width: i32,
    #[serde(default)]
    pub window_height: i32,
    #[serde(default)]
    pub window_maximized: bool,
}

impl Default for ModConfigSnap {
    fn default() -> Self {
        Self {
            target_fps_override: 0,
            smooth_vrr_cap: true,
            store: "AUTO".to_string(),
            auto_vrr: "ASK".to_string(),
            language: "AUTO".to_string(),
            display_pipeline: "AUTO".to_string(),
            pacer_mode: "AUTO".to_string(),
            theme: "AUTO".to_string(),
            text_size: "NORMAL".to_string(),
            detected_country: String::new(),
            tray_left_click: "LAUNCH".to_string(),
            minimize_on_close: true,
            start_with_windows: false,
            classic_console_mode: false,
            window_width: 0,
            window_height: 0,
            window_maximized: false,
        }
    }
}

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ToastSnap {
    pub seq: u64,
    pub title: String,
    pub subtitle: String,
    pub open_window_on_click: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct UiSnapshot {
    pub phase: String,
    pub auth_state: String,
    pub lang: String,
    pub channel_label: String,
    pub is_release_channel: bool,
    pub mod_version: String,
    pub preferred_client: String,
    pub active_client: String,
    pub active_pid: u32,
    pub monitor_hz: i32,
    pub target_fps: i32,
    pub trial_remaining_sec: u64,
    #[serde(default)]
    pub cooldown_retry_after_sec: u64,
    pub masked_key: String,
    pub gpu_label: String,
    pub pipeline_label: String,
    pub vrr_supported: bool,
    pub vrr_needs_fix: bool,
    pub vrr_manual_app_hint: bool,
    #[serde(default)]
    pub win_vrr_enabled: bool,
    #[serde(default)]
    pub vrr_driver_off: bool,
    #[serde(default = "default_gpu_panel_vendor")]
    pub gpu_panel_vendor: String,
    pub show_pipeline_toggle: bool,
    pub needs_clean_relaunch: bool,
    pub ota_ready: bool,
    pub ota_version: String,
    pub key_activation_busy: bool,
    pub key_error_text: String,
    pub banner_kind: String,
    pub banner_text: String,
    pub pending_spoofer_key: String,
    pub show_window_seq: u64,
    #[serde(default)]
    pub applied_prefs_seq: u64,
    pub blitz_running_vanilla: bool,
    pub clients: ClientInventorySnap,
    pub cfg: ModConfigSnap,
    pub latest_toast: ToastSnap,
}

impl Default for UiSnapshot {
    fn default() -> Self {
        Self {
            phase: "Initializing".to_string(),
            auth_state: "TrialOffline".to_string(),
            lang: "EN".to_string(),
            channel_label: "RELEASE".to_string(),
            is_release_channel: true,
            mod_version: "2.8.1".to_string(),
            preferred_client: "AUTO".to_string(),
            active_client: String::new(),
            active_pid: 0,
            monitor_hz: 60,
            target_fps: 60,
            trial_remaining_sec: 0,
            cooldown_retry_after_sec: 0,
            masked_key: String::new(),
            gpu_label: String::new(),
            pipeline_label: "DX11 Flip".to_string(),
            vrr_supported: false,
            vrr_needs_fix: false,
            vrr_manual_app_hint: false,
            win_vrr_enabled: false,
            vrr_driver_off: false,
            gpu_panel_vendor: "WINDOWS".to_string(),
            show_pipeline_toggle: false,
            needs_clean_relaunch: false,
            ota_ready: false,
            ota_version: String::new(),
            key_activation_busy: false,
            key_error_text: String::new(),
            banner_kind: "None".to_string(),
            banner_text: String::new(),
            pending_spoofer_key: String::new(),
            show_window_seq: 0,
            applied_prefs_seq: 0,
            blitz_running_vanilla: false,
            clients: ClientInventorySnap::default(),
            cfg: ModConfigSnap::default(),
            latest_toast: ToastSnap::default(),
        }
    }
}

impl UiSnapshot {
    pub fn from_json(json: &str) -> Result<Self, serde_json::Error> {
        serde_json::from_str(json)
    }

    pub fn is_licensed(&self) -> bool {
        self.auth_state == "Licensed"
    }

    pub fn is_trial_available(&self) -> bool {
        self.auth_state == "TrialAvailable"
    }

    pub fn is_paid_blocked(&self) -> bool {
        matches!(
            self.auth_state.as_str(),
            "PaidCooldown" | "PaidTransfersLocked" | "PaidOffline"
        )
    }

    pub fn short_version_label(&self) -> String {
        let mut parts = self.mod_version.trim().split('.');
        let short = match (parts.next(), parts.next(), parts.next()) {
            (Some(maj), Some(min), Some(pat))
                if !maj.is_empty() && !min.is_empty() && !pat.is_empty() && pat != "0" =>
            {
                format!("v{maj}.{min}.{pat}")
            }
            (Some(maj), Some(min), _) if !maj.is_empty() && !min.is_empty() => {
                format!("v{maj}.{min}")
            }
            _ => "v2.8.1".to_string(),
        };
        if self.is_release_channel {
            short
        } else {
            let tag = match self.channel_label.as_str() {
                "Beta" => "Beta".to_string(),
                "Internal" => "Int".to_string(),
                other => other.chars().take(4).collect::<String>(),
            };
            format!("{short} {tag}")
        }
    }

    pub fn is_active(&self) -> bool {
        self.phase == "Active"
    }

    pub fn is_busy_launching(&self) -> bool {
        self.phase == "Launching" || self.phase == "Patching"
    }

    pub fn should_show_key_strip(&self) -> bool {
        !self.is_licensed() && self.phase != "Initializing"
    }

    pub fn vrr_needs_enable(&self) -> bool {
        !self.win_vrr_enabled || self.vrr_driver_off
    }

    pub fn effective_preferred_store(&self) -> Option<&str> {
        let s = self.preferred_client.as_str();
        if matches!(s, "MSSTORE" | "STEAM" | "WGC") && self.clients.is_installed(s) {
            Some(s)
        } else {
            self.clients.single_installed_store()
        }
    }
}

pub fn compute_vrr_smooth_ceiling(monitor_hz: i32) -> i32 {
    if monitor_hz >= 240 {
        return 225;
    }
    if monitor_hz >= 170 {
        let drop = ((monitor_hz * monitor_hz + 4095) / 4096).max(3);
        return (monitor_hz - drop).clamp(154, 225);
    }
    if monitor_hz >= 160 {
        return 154;
    }
    if monitor_hz >= 140 {
        return 136;
    }
    if monitor_hz >= 120 {
        return 114;
    }
    if monitor_hz >= 100 {
        return monitor_hz - 5;
    }
    if monitor_hz >= 70 {
        return monitor_hz - 3;
    }
    120
}

pub fn compute_safe_target_fps(cfg: &ModConfigSnap, monitor_hz: i32) -> i32 {
    // Smooth VRR cap is permanently enforced (max 225 FPS) for tear free, zero slow-motion pacing.
    if cfg.target_fps_override >= 30 {
        let req = cfg.target_fps_override.min(225);
        if monitor_hz >= 70 {
            return req.min(compute_vrr_smooth_ceiling(monitor_hz));
        }
        return req;
    }
    compute_vrr_smooth_ceiling(monitor_hz)
}

#[derive(Debug, Clone, Default, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct StartupOptionsJson {
    pub no_ota: bool,
    pub reset_lang: bool,
    pub start_minimized: bool,
    pub quick_launch: bool,
    pub trial_just_ended: bool,
    pub trial_store_hint: String,
    pub cli_store: String,
    pub cli_lang: String,
    pub cli_pipeline: String,
    pub cli_pacer: String,
}

#[cfg(feature = "engine-ffi")]
mod native {
    use super::*;
    use std::ffi::{CStr, CString, c_char, c_int, c_void};

    #[repr(C)]
    pub struct Cr1mEngine {
        _private: [u8; 0],
    }

    unsafe extern "C" {
        pub fn cr1m_should_launch_classic_console() -> c_int;
        pub fn cr1m_run_legacy_cli(argc: c_int, argv: *mut *mut c_char) -> c_int;
        pub fn cr1m_relaunch_self_with_args(utf8_args: *const c_char, with_console: c_int);
        pub fn cr1m_mod_version() -> *const c_char;

        pub fn cr1m_engine_create(
            notify_hwnd: *mut c_void,
            state_msg: u32,
            ota_exit_msg: u32,
            relaunch_cmd_msg: u32,
            startup_json_utf8: *const c_char,
        ) -> *mut Cr1mEngine;
        pub fn cr1m_engine_destroy(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_emergency_revert(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_get_snapshot_json(eng: *mut Cr1mEngine) -> *mut c_char;
        pub fn cr1m_free_string(ptr: *mut c_char);

        pub fn cr1m_engine_set_window_visible(eng: *mut Cr1mEngine, visible: c_int);
        pub fn cr1m_engine_activate_preferred(eng: *mut Cr1mEngine, from_tray_click: c_int);
        pub fn cr1m_engine_launch_client(
            eng: *mut Cr1mEngine,
            store_utf8: *const c_char,
            force_relaunch: c_int,
        );
        pub fn cr1m_engine_set_preferred_client(eng: *mut Cr1mEngine, store_utf8: *const c_char);
        pub fn cr1m_engine_submit_license_key(
            eng: *mut Cr1mEngine,
            raw_key_utf8: *const c_char,
            confirm_spoofer: c_int,
        );
        pub fn cr1m_engine_update_prefs_json(eng: *mut Cr1mEngine, prefs_json_utf8: *const c_char);
        pub fn cr1m_engine_apply_vrr_fix(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_open_gpu_app(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_check_updates(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_install_ota(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_relaunch_vanilla(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_relaunch_classic_cmd(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_cancel_launch(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_dismiss_banner(eng: *mut Cr1mEngine);
        pub fn cr1m_engine_refresh(eng: *mut Cr1mEngine);
    }

    pub fn should_launch_classic_console() -> bool {
        unsafe { cr1m_should_launch_classic_console() != 0 }
    }

    pub fn mod_version() -> String {
        unsafe {
            let p = cr1m_mod_version();
            if p.is_null() {
                "2.8.1".to_string()
            } else {
                CStr::from_ptr(p).to_string_lossy().into_owned()
            }
        }
    }

    pub fn relaunch_self_with_args(args: &str, with_console: bool) {
        if let Ok(c) = CString::new(args) {
            unsafe {
                cr1m_relaunch_self_with_args(c.as_ptr(), i32::from(with_console));
            }
        }
    }

    pub fn run_legacy_cli(args: &[String]) -> i32 {
        let cstrings: Vec<CString> = args
            .iter()
            .map(|s| CString::new(s.as_str()).unwrap_or_else(|_| CString::new("").unwrap()))
            .collect();
        let mut ptrs: Vec<*mut c_char> = cstrings
            .iter()
            .map(|cs| cs.as_ptr() as *mut c_char)
            .collect();
        unsafe { cr1m_run_legacy_cli(ptrs.len() as c_int, ptrs.as_mut_ptr()) }
    }

    pub struct EngineClient {
        raw: *mut Cr1mEngine,
    }

    impl EngineClient {
        pub fn create(
            notify_hwnd: *mut c_void,
            state_msg: u32,
            ota_exit_msg: u32,
            relaunch_cmd_msg: u32,
            opts: &StartupOptionsJson,
        ) -> Option<Self> {
            let json = serde_json::to_string(opts).unwrap_or_else(|_| "{}".to_string());
            let cjson = CString::new(json).ok()?;
            let raw = unsafe {
                cr1m_engine_create(
                    notify_hwnd,
                    state_msg,
                    ota_exit_msg,
                    relaunch_cmd_msg,
                    cjson.as_ptr(),
                )
            };
            if raw.is_null() {
                None
            } else {
                Some(Self { raw })
            }
        }

        pub fn snapshot(&self) -> UiSnapshot {
            let ptr = unsafe { cr1m_engine_get_snapshot_json(self.raw) };
            if ptr.is_null() {
                return UiSnapshot::default();
            }
            let text = unsafe { CStr::from_ptr(ptr).to_string_lossy().into_owned() };
            unsafe { cr1m_free_string(ptr) };
            UiSnapshot::from_json(&text).unwrap_or_default()
        }

        pub fn set_window_visible(&self, visible: bool) {
            unsafe { cr1m_engine_set_window_visible(self.raw, i32::from(visible)) };
        }

        pub fn emergency_revert(&self) {
            unsafe { cr1m_engine_emergency_revert(self.raw) };
        }

        pub fn activate_preferred(&self, from_tray: bool) {
            unsafe { cr1m_engine_activate_preferred(self.raw, i32::from(from_tray)) };
        }

        pub fn launch_client(&self, store: &str, force_relaunch: bool) {
            if let Ok(c) = CString::new(store) {
                unsafe { cr1m_engine_launch_client(self.raw, c.as_ptr(), i32::from(force_relaunch)) };
            }
        }

        pub fn set_preferred_client(&self, store: &str) {
            if let Ok(c) = CString::new(store) {
                unsafe { cr1m_engine_set_preferred_client(self.raw, c.as_ptr()) };
            }
        }

        pub fn submit_license_key(&self, raw_key: &str, confirm_spoofer: bool) {
            if let Ok(c) = CString::new(raw_key) {
                unsafe {
                    cr1m_engine_submit_license_key(self.raw, c.as_ptr(), i32::from(confirm_spoofer))
                };
            }
        }

        pub fn update_prefs(&self, cfg: &ModConfigSnap) {
            self.update_prefs_with_seq(cfg, 0);
        }

        pub fn update_prefs_with_seq(&self, cfg: &ModConfigSnap, prefs_seq: u64) {
            #[derive(Serialize)]
            #[serde(rename_all = "camelCase")]
            struct PrefsPayload<'a> {
                #[serde(flatten)]
                cfg: &'a ModConfigSnap,
                prefs_seq: u64,
            }
            let payload = PrefsPayload { cfg, prefs_seq };
            if let Ok(json) = serde_json::to_string(&payload) {
                if let Ok(c) = CString::new(json) {
                    unsafe { cr1m_engine_update_prefs_json(self.raw, c.as_ptr()) };
                }
            }
        }

        pub fn apply_vrr_fix(&self) {
            unsafe { cr1m_engine_apply_vrr_fix(self.raw) };
        }

        pub fn open_gpu_app(&self) {
            unsafe { cr1m_engine_open_gpu_app(self.raw) };
        }

        pub fn check_updates(&self) {
            unsafe { cr1m_engine_check_updates(self.raw) };
        }

        pub fn install_ota(&self) {
            unsafe { cr1m_engine_install_ota(self.raw) };
        }

        pub fn relaunch_vanilla(&self) {
            unsafe { cr1m_engine_relaunch_vanilla(self.raw) };
        }

        pub fn relaunch_classic_cmd(&self) {
            unsafe { cr1m_engine_relaunch_classic_cmd(self.raw) };
        }

        pub fn cancel_launch(&self) {
            unsafe { cr1m_engine_cancel_launch(self.raw) };
        }

        pub fn dismiss_banner(&self) {
            unsafe { cr1m_engine_dismiss_banner(self.raw) };
        }

        pub fn refresh(&self) {
            unsafe { cr1m_engine_refresh(self.raw) };
        }
    }

    impl Drop for EngineClient {
        fn drop(&mut self) {
            if !self.raw.is_null() {
                unsafe { cr1m_engine_destroy(self.raw) };
                self.raw = std::ptr::null_mut();
            }
        }
    }
}

#[cfg(feature = "engine-ffi")]
pub use native::*;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_cpp_snapshot_json_contract() {
        let sample = r#"{
            "phase":"Active",
            "authState":"Licensed",
            "lang":"FR",
            "channelLabel":"RELEASE",
            "isReleaseChannel":true,
            "modVersion":"2.8.1",
            "preferredClient":"MSSTORE",
            "activeClient":"MSSTORE",
            "activePid":4242,
            "monitorHz":144,
            "targetFps":144,
            "trialRemainingSec":0,
            "cooldownRetryAfterSec":81900,
            "maskedKey":"CR1M-****-****-9F2A",
            "gpuLabel":"RTX 4070",
            "pipelineLabel":"DX11 Flip",
            "vrrSupported":true,
            "vrrNeedsFix":false,
            "vrrManualAppHint":false,
            "showPipelineToggle":true,
            "needsCleanRelaunch":false,
            "otaReady":false,
            "otaVersion":"",
            "keyActivationBusy":false,
            "keyErrorText":"",
            "bannerKind":"None",
            "bannerText":"",
            "pendingSpooferKey":"",
            "showWindowSeq":1,
            "blitzRunningVanilla":false,
            "clients":{"hasMs":true,"hasSteam":true,"hasWgc":false,"pidMs":4242,"pidSteam":0,"pidWgc":0},
            "cfg":{
                "targetFpsOverride":0,
                "smoothVrrCap":true,
                "store":"MSSTORE",
                "autoVrr":"YES",
                "language":"AUTO",
                "displayPipeline":"FLIP",
                "pacerMode":"AUTO",
                "theme":"AUTO",
                "textSize":"LARGE",
                "detectedCountry":"FR",
                "trayLeftClick":"LAUNCH",
                "minimizeOnClose":true,
                "startWithWindows":false,
                "classicConsoleMode":false,
                "windowWidth":760,
                "windowHeight":640,
                "windowMaximized":true
            },
            "latestToast":{"seq":2,"title":"CR1M Pro","subtitle":"144 FPS","openWindowOnClick":false}
        }"#;
        let mut snap = UiSnapshot::from_json(sample).expect("snapshot JSON must deserialize cleanly");
        assert!(snap.is_licensed());
        assert!(snap.is_active());
        assert!(!snap.is_paid_blocked());
        assert_eq!(snap.short_version_label(), "v2.8.1");
        snap.is_release_channel = false;
        snap.channel_label = "Beta".to_string();
        assert_eq!(snap.short_version_label(), "v2.8.1 Beta");
        snap.mod_version = "2.8.0".to_string();
        assert_eq!(snap.short_version_label(), "v2.8 Beta");
        snap.mod_version = "2.8.1".to_string();
        snap.is_release_channel = true;
        snap.channel_label = "Release".to_string();
        assert_eq!(snap.cooldown_retry_after_sec, 81900);
        assert_eq!(snap.cfg.window_width, 760);
        assert_eq!(snap.cfg.window_height, 640);
        assert!(snap.cfg.window_maximized);
        assert_eq!(snap.lang, "FR");
        assert_eq!(snap.cfg.text_size, "LARGE");
        assert_eq!(snap.cfg.detected_country, "FR");
        assert!(snap.cfg.smooth_vrr_cap);
        assert_eq!(snap.cfg.display_pipeline, "FLIP");

        for st in ["PaidCooldown", "PaidTransfersLocked", "PaidOffline"] {
            snap.auth_state = st.to_string();
            assert!(snap.is_paid_blocked());
            assert!(snap.should_show_key_strip());
        }
    }
}
