use cr1m_ui::d2d::{D2DFactories, UiBitmaps, to_wide_null};
use cr1m_ui::ffi::{ClientInventorySnap, ModConfigSnap, UiSnapshot};
use cr1m_ui::layout::{TextSize, main_window_size, toast_size};
use cr1m_ui::legal_docs::PolicyTab;
use cr1m_ui::main_window::{AppView, MainRenderState, PopoverView, render_main_window};
use cr1m_ui::strings::UiLang;
use cr1m_ui::theme::ThemePalette;
use cr1m_ui::toast::render_toast;
use cr1m_ui::tray_menu::{build_tray_menu_rows, compute_tray_menu_rects, render_tray_menu};
use std::path::PathBuf;
use windows::Win32::Graphics::Imaging::{
    GUID_ContainerFormatPng, GUID_WICPixelFormat32bppPBGRA, IWICBitmap,
    WICBitmapEncoderNoCache,
};
use windows::Win32::System::Com::{
    COINIT_APARTMENTTHREADED, COINIT_DISABLE_OLE1DDE, CoInitializeEx, CoUninitialize,
};
use windows::core::PCWSTR;

const GENERIC_WRITE_ACCESS: u32 = 0x4000_0000;

const LOGO_DARK: &[u8] = include_bytes!("../../../resources/logo_wordmark_dark.png");
const LOGO_LIGHT: &[u8] = include_bytes!("../../../resources/logo_wordmark_light.png");
const TOAST_DARK: &[u8] = include_bytes!("../../../resources/toast_c_dark_96.png");
const TOAST_LIGHT: &[u8] = include_bytes!("../../../resources/toast_c_light_96.png");

fn save_wic_png(f: &D2DFactories, bmp: &IWICBitmap, out_path: &PathBuf) -> windows::core::Result<()> {
    let wpath = to_wide_null(&out_path.to_string_lossy());
    unsafe {
        let stream = f.wic.CreateStream()?;
        stream.InitializeFromFilename(PCWSTR(wpath.as_ptr()), GENERIC_WRITE_ACCESS)?;
        let encoder = f.wic.CreateEncoder(&GUID_ContainerFormatPng, std::ptr::null())?;
        encoder.Initialize(&stream, WICBitmapEncoderNoCache)?;
        let mut frame = None;
        let mut props = None;
        encoder.CreateNewFrame(&mut frame, &mut props)?;
        let frame = frame.expect("WIC PNG frame");
        frame.Initialize(props.as_ref())?;
        let mut w = 0u32;
        let mut h = 0u32;
        bmp.GetSize(&mut w, &mut h)?;
        frame.SetSize(w, h)?;
        let mut fmt = GUID_WICPixelFormat32bppPBGRA;
        frame.SetPixelFormat(&mut fmt)?;
        frame.WriteSource(bmp, std::ptr::null())?;
        frame.Commit()?;
        encoder.Commit()?;
    }
    Ok(())
}

fn render_window_scene_dpi(
    f: &D2DFactories,
    out_dir: &PathBuf,
    file_name: &str,
    snap: &UiSnapshot,
    ui: &MainRenderState,
    palette: &ThemePalette,
    custom_size: Option<(f32, f32)>,
    scale: f32,
) {
    let ts = TextSize::from_config(&snap.cfg.text_size);
    let (min_w, min_h) = main_window_size(ts);
    let (win_w, win_h) = custom_size
        .map(|(w, h)| (w.max(min_w), h.max(min_h)))
        .unwrap_or((min_w, min_h));
    let mut ui_sized = ui.clone();
    ui_sized.win_w = win_w;
    ui_sized.win_h = win_h;

    let dpi = 96.0f32 * scale;
    let w_px = (win_w * scale).round() as u32;
    let h_px = (win_h * scale).round() as u32;
    let (wic_bmp, rt) = f.create_wic_target(w_px, h_px, dpi).expect("create_wic_target");
    let bmps = UiBitmaps::from_bytes(f, &rt, LOGO_DARK, LOGO_LIGHT, TOAST_DARK, TOAST_LIGHT);
    unsafe {
        rt.BeginDraw();
        render_main_window(&rt, None, f, Some(&bmps), snap, &ui_sized, palette);
        rt.EndDraw(None, None).expect("EndDraw");
    }
    let out = out_dir.join(file_name);
    save_wic_png(f, &wic_bmp, &out).expect("save_wic_png");
    println!("[CAPTURE] Wrote {} ({}x{})", out.display(), w_px, h_px);
}

fn render_window_scene_sized(
    f: &D2DFactories,
    out_dir: &PathBuf,
    file_name: &str,
    snap: &UiSnapshot,
    ui: &MainRenderState,
    palette: &ThemePalette,
    custom_size: Option<(f32, f32)>,
) {
    render_window_scene_dpi(f, out_dir, file_name, snap, ui, palette, custom_size, 2.0);
}

fn render_window_scene(
    f: &D2DFactories,
    out_dir: &PathBuf,
    file_name: &str,
    snap: &UiSnapshot,
    ui: &MainRenderState,
    palette: &ThemePalette,
) {
    render_window_scene_sized(f, out_dir, file_name, snap, ui, palette, None);
}

fn make_base_snapshot() -> UiSnapshot {
    UiSnapshot {
        phase: "Ready".to_string(),
        auth_state: "Licensed".to_string(),
        lang: "EN".to_string(),
        channel_label: "RELEASE".to_string(),
        is_release_channel: true,
        mod_version: "2.8.1".to_string(),
        preferred_client: "STEAM".to_string(),
        active_client: String::new(),
        active_pid: 0,
        monitor_hz: 240,
        target_fps: 225,
        trial_remaining_sec: 0,
        cooldown_retry_after_sec: 0,
        masked_key: "CR1M-SPDU-****-SAF9".to_string(),
        gpu_label: "RX 7900 XTX".to_string(),
        pipeline_label: "OS Flip".to_string(),
        vrr_supported: true,
        vrr_needs_fix: false,
        vrr_manual_app_hint: false,
        win_vrr_enabled: true,
        vrr_driver_off: false,
        gpu_panel_vendor: "AMD".to_string(),
        show_pipeline_toggle: true,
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
        clients: ClientInventorySnap {
            has_ms: true,
            has_steam: true,
            has_wgc: true,
            pid_ms: 0,
            pid_steam: 0,
            pid_wgc: 0,
        },
        cfg: ModConfigSnap {
            target_fps_override: 0,
            smooth_vrr_cap: true,
            store: "STEAM".to_string(),
            auto_vrr: "YES".to_string(),
            language: "AUTO".to_string(),
            display_pipeline: "AUTO".to_string(),
            pacer_mode: "AUTO".to_string(),
            theme: "DARK".to_string(),
            text_size: "NORMAL".to_string(),
            detected_country: "US".to_string(),
            tray_left_click: "LAUNCH".to_string(),
            minimize_on_close: true,
            start_with_windows: false,
            classic_console_mode: false,
            window_width: 0,
            window_height: 0,
            window_maximized: false,
        },
        latest_toast: Default::default(),
    }
}

fn render_showcase_set(f: &D2DFactories, out_dir: &PathBuf) {
    let dark = ThemePalette::dark();
    let light = ThemePalette::light();
    let themes = [
        ("dark", "DARK", &dark),
        ("light", "LIGHT", &light),
    ];
    let editions = [
        ("msstore", "MSSTORE"),
        ("steam", "STEAM"),
        ("wgc", "WGC"),
    ];
    // Website locales with native Direct2D app translations: EN (no prefix), RU, AR
    let langs = [
        ("", "EN", "US"),
        ("ru-", "RU", "RU"),
        ("ar-", "AR", "SA"),
    ];

    // 2.5x scale (240 DPI) => exact 1060x1300 showcase resolution matching CR1Mwebsite/public/media/cr1m-ui/*.webp
    let scale = 2.5f32;

    for (l_prefix, l_code, country) in langs {
        for (t_slug, t_cfg, pal) in themes {
            for (e_slug, store) in editions {
                // Ready state
                let mut snap_ready = make_base_snapshot();
                snap_ready.lang = l_code.to_string();
                snap_ready.cfg.language = l_code.to_string();
                snap_ready.cfg.detected_country = country.to_string();
                snap_ready.phase = "Ready".to_string();
                snap_ready.preferred_client = store.to_string();
                snap_ready.cfg.store = store.to_string();
                snap_ready.cfg.theme = t_cfg.to_string();
                render_window_scene_dpi(
                    f,
                    out_dir,
                    &format!("{l_prefix}{t_slug}-ready-{e_slug}.png"),
                    &snap_ready,
                    &MainRenderState::default(),
                    pal,
                    None,
                    scale,
                );

                // Active state
                let mut snap_active = snap_ready.clone();
                snap_active.phase = "Active".to_string();
                snap_active.active_client = store.to_string();
                snap_active.active_pid = 8420;
                match store {
                    "MSSTORE" => snap_active.clients.pid_ms = 8420,
                    "STEAM" => snap_active.clients.pid_steam = 8420,
                    "WGC" => snap_active.clients.pid_wgc = 8420,
                    _ => {}
                }
                render_window_scene_dpi(
                    f,
                    out_dir,
                    &format!("{l_prefix}{t_slug}-active-{e_slug}.png"),
                    &snap_active,
                    &MainRenderState::default(),
                    pal,
                    None,
                    scale,
                );
            }

            // Gear settings popover (Main view)
            let mut snap_gear = make_base_snapshot();
            snap_gear.lang = l_code.to_string();
            snap_gear.cfg.language = l_code.to_string();
            snap_gear.cfg.detected_country = country.to_string();
            snap_gear.phase = "Ready".to_string();
            snap_gear.preferred_client = "MSSTORE".to_string();
            snap_gear.cfg.store = "MSSTORE".to_string();
            snap_gear.cfg.theme = t_cfg.to_string();
            let mut ui_gear = MainRenderState::default();
            ui_gear.popover = PopoverView::Main;
            render_window_scene_dpi(
                f,
                out_dir,
                &format!("{l_prefix}{t_slug}-gear.png"),
                &snap_gear,
                &ui_gear,
                pal,
                None,
                scale,
            );
        }
    }
}

fn render_fps_hd_set(f: &D2DFactories, out_dir: &PathBuf) {
    let dark = ThemePalette::dark();
    let light = ThemePalette::light();
    let themes = [
        ("dark", "DARK", &dark),
        ("light", "LIGHT", &light),
    ];
    let editions = [
        ("msstore", "MSSTORE"),
        ("steam", "STEAM"),
        ("wgc", "WGC"),
    ];
    // All 6 real CR1M Pro app languages so both website locale AND in-app Language switcher use authentic 4x HD Direct2D captures
    let langs = [
        ("", "EN", "US"),
        ("ru-", "RU", "RU"),
        ("ar-", "AR", "SA"),
        ("fr-", "FR", "FR"),
        ("tr-", "TR", "TR"),
        ("pl-", "PL", "PL"),
    ];

    // 4.0x scale (384 DPI) => 1696x2080 Ultra HD Direct2D captures that stay razor sharp during zoom in
    let scale = 4.0f32;

    for (l_prefix, l_code, country) in langs {
        for (t_slug, t_cfg, pal) in themes {
            for (e_slug, store) in editions {
                let mut snap_ready = make_base_snapshot();
                snap_ready.lang = l_code.to_string();
                snap_ready.cfg.language = l_code.to_string();
                snap_ready.cfg.detected_country = country.to_string();
                snap_ready.phase = "Ready".to_string();
                snap_ready.preferred_client = store.to_string();
                snap_ready.cfg.store = store.to_string();
                snap_ready.cfg.theme = t_cfg.to_string();
                render_window_scene_dpi(
                    f,
                    out_dir,
                    &format!("{l_prefix}{t_slug}-hd-ready-{e_slug}.png"),
                    &snap_ready,
                    &MainRenderState::default(),
                    pal,
                    None,
                    scale,
                );
            }

            // Active state (Steam) for interactive Launch preview
            let mut snap_active = make_base_snapshot();
            snap_active.lang = l_code.to_string();
            snap_active.cfg.language = l_code.to_string();
            snap_active.cfg.detected_country = country.to_string();
            snap_active.phase = "Active".to_string();
            snap_active.preferred_client = "STEAM".to_string();
            snap_active.active_client = "STEAM".to_string();
            snap_active.active_pid = 8420;
            snap_active.clients.pid_steam = 8420;
            snap_active.cfg.store = "STEAM".to_string();
            snap_active.cfg.theme = t_cfg.to_string();
            render_window_scene_dpi(
                f,
                out_dir,
                &format!("{l_prefix}{t_slug}-hd-active-steam.png"),
                &snap_active,
                &MainRenderState::default(),
                pal,
                None,
                scale,
            );
        }
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let mode = args.get(1).map(String::as_str);
    let (capture_mode, out_dir) = if mode == Some("--showcase") {
        let dir = args
            .get(2)
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from("target/visual_capture_showcase"));
        ("showcase", dir)
    } else if mode == Some("--fps-hd") {
        let dir = args
            .get(2)
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from("target/visual_capture_fps_hd"));
        ("fps-hd", dir)
    } else {
        let dir = args
            .get(1)
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from("target/visual_capture"));
        ("default", dir)
    };
    std::fs::create_dir_all(&out_dir).expect("create output dir");

    unsafe {
        let _ = CoInitializeEx(None, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    }

    {
        let f = D2DFactories::new().expect("D2DFactories::new");
        if capture_mode == "showcase" {
            render_showcase_set(&f, &out_dir);
        } else if capture_mode == "fps-hd" {
            render_fps_hd_set(&f, &out_dir);
        } else {
        let dark = ThemePalette::dark();
        let light = ThemePalette::light();

        // 1. Dark Mode Ready (v2.8 default 424x520 with Maximize button + Policies footer)
        let snap_ready = make_base_snapshot();
        render_window_scene(
            &f,
            &out_dir,
            "01_dark_ready.png",
            &snap_ready,
            &MainRenderState::default(),
            &dark,
        );

        // 2. Dark Mode Widened Resizable Window (760x640)
        render_window_scene_sized(
            &f,
            &out_dir,
            "02_dark_widened_760x640.png",
            &snap_ready,
            &MainRenderState::default(),
            &dark,
            Some((760.0, 640.0)),
        );

        // 3. Dark Mode Active
        let mut snap_active = make_base_snapshot();
        snap_active.phase = "Active".to_string();
        snap_active.active_client = "STEAM".to_string();
        snap_active.active_pid = 8420;
        snap_active.clients.pid_steam = 8420;
        render_window_scene(
            &f,
            &out_dir,
            "03_dark_active.png",
            &snap_active,
            &MainRenderState::default(),
            &dark,
        );

        // 4. Paid Cooldown (24h PC switch cooldown + Retry button + Key Strip)
        let mut snap_cd = make_base_snapshot();
        snap_cd.phase = "AttentionRequired".to_string();
        snap_cd.auth_state = "PaidCooldown".to_string();
        snap_cd.cooldown_retry_after_sec = 81_900; // 22h 45m
        render_window_scene(
            &f,
            &out_dir,
            "04_dark_paid_cooldown.png",
            &snap_cd,
            &MainRenderState::default(),
            &dark,
        );

        // 4b. Paid Transfers Locked (support@cr1m.net guidance + Retry + Key Strip)
        let mut snap_locked = make_base_snapshot();
        snap_locked.phase = "AttentionRequired".to_string();
        snap_locked.auth_state = "PaidTransfersLocked".to_string();
        render_window_scene(
            &f,
            &out_dir,
            "04b_dark_transfers_locked.png",
            &snap_locked,
            &MainRenderState::default(),
            &dark,
        );

        // 4c. Dark Mode Arabic RTL Home (Active + Banner to verify full RTL mirroring)
        let mut snap_ar_home = snap_active.clone();
        snap_ar_home.lang = "AR".to_string();
        snap_ar_home.cfg.language = "AR".to_string();
        snap_ar_home.banner_kind = "Info".to_string();
        snap_ar_home.banner_text = "تم تحسين اللعبة · 225 FPS".to_string();
        render_window_scene(
            &f,
            &out_dir,
            "04c_dark_arabic_rtl_home.png",
            &snap_ar_home,
            &MainRenderState::default(),
            &dark,
        );

        // 5. Light Mode Free Test Drive
        let mut snap_trial = make_base_snapshot();
        snap_trial.auth_state = "TrialAvailable".to_string();
        snap_trial.trial_remaining_sec = 525;
        snap_trial.cfg.theme = "LIGHT".to_string();
        let mut ui_trial = MainRenderState::default();
        ui_trial.key_input.set_focus(true);
        render_window_scene(
            &f,
            &out_dir,
            "05_light_test_drive.png",
            &snap_trial,
            &ui_trial,
            &light,
        );

        // 6. Dark Mode Gear Popover Main (includes Support & Policies row)
        let mut ui_pop_main = MainRenderState::default();
        ui_pop_main.popover = PopoverView::Main;
        render_window_scene(
            &f,
            &out_dir,
            "06_gear_main_dark.png",
            &snap_ready,
            &ui_pop_main,
            &dark,
        );

        // 6b. Dark Mode Gear Popover Advanced (Target FPS up to 225 + Windows VRR & GPU buttons, zero colored dot)
        let mut snap_vrr_off = make_base_snapshot();
        snap_vrr_off.win_vrr_enabled = false;
        snap_vrr_off.gpu_panel_vendor = "NVIDIA".to_string();
        let mut ui_pop_adv = MainRenderState::default();
        ui_pop_adv.popover = PopoverView::Advanced;
        render_window_scene(
            &f,
            &out_dir,
            "06b_gear_adv_225_vrr_off_dark.png",
            &snap_vrr_off,
            &ui_pop_adv,
            &dark,
        );
        render_window_scene(
            &f,
            &out_dir,
            "06c_gear_adv_225_vrr_on_dark.png",
            &snap_ready,
            &ui_pop_adv,
            &dark,
        );
        render_window_scene(
            &f,
            &out_dir,
            "06d_gear_adv_arabic_rtl.png",
            &snap_ar_home,
            &ui_pop_adv,
            &dark,
        );

        // 7. Support & Policies View Dark (640x620 wide desktop layout)
        let mut ui_sp = MainRenderState::default();
        ui_sp.view = AppView::SupportPolicies;
        ui_sp.policy_tab = PolicyTab::Terms;
        render_window_scene_sized(
            &f,
            &out_dir,
            "07_support_policies_dark.png",
            &snap_ready,
            &ui_sp,
            &dark,
            Some((640.0, 620.0)),
        );

        // 8. Support & Policies View Light (default narrow 424x520 layout, Privacy tab)
        let mut ui_sp_light = MainRenderState::default();
        ui_sp_light.view = AppView::SupportPolicies;
        ui_sp_light.policy_tab = PolicyTab::Privacy;
        ui_sp_light.copied_feedback = true;
        render_window_scene(
            &f,
            &out_dir,
            "08_support_policies_light_narrow.png",
            &snap_ready,
            &ui_sp_light,
            &light,
        );

        // 9. Support & Policies View Arabic RTL (640x620)
        let mut snap_ar = snap_active.clone();
        snap_ar.lang = "AR".to_string();
        snap_ar.cfg.language = "AR".to_string();
        let mut ui_sp_ar = MainRenderState::default();
        ui_sp_ar.view = AppView::SupportPolicies;
        ui_sp_ar.policy_tab = PolicyTab::Terms;
        render_window_scene_sized(
            &f,
            &out_dir,
            "09_support_policies_arabic_rtl.png",
            &snap_ar,
            &ui_sp_ar,
            &dark,
            Some((640.0, 620.0)),
        );

        // 10. Tray Menu Active (shows "Quit (reverts Blitz to 60 FPS)")
        let rows = build_tray_menu_rows(&snap_active);
        let (menu_w, menu_h, _) = compute_tray_menu_rects(&rows, TextSize::Normal);
        let (menu_bmp, menu_rt) = f
            .create_wic_target((menu_w * 2.0) as u32, (menu_h * 2.0) as u32, 192.0)
            .expect("menu wic");
        unsafe {
            menu_rt.BeginDraw();
            render_tray_menu(&menu_rt, None, &f, &rows, Some(0), &dark, TextSize::Normal, UiLang::En);
            menu_rt.EndDraw(None, None).expect("EndDraw menu");
        }
        let menu_out = out_dir.join("10_tray_menu_active.png");
        save_wic_png(&f, &menu_bmp, &menu_out).expect("save menu png");
        println!("[CAPTURE] Wrote {}", menu_out.display());

        // 11. Corner Toast Dark
        let (tw, th) = toast_size(TextSize::Normal);
        let (toast_bmp, toast_rt) = f
            .create_wic_target((tw * 2.0) as u32, (th * 2.0) as u32, 192.0)
            .expect("toast wic");
        let toast_bmps = UiBitmaps::from_bytes(&f, &toast_rt, LOGO_DARK, LOGO_LIGHT, TOAST_DARK, TOAST_LIGHT);
        unsafe {
            toast_rt.BeginDraw();
            render_toast(
                &toast_rt,
                None,
                &f,
                Some(&toast_bmps),
                "CR1M Pro \u{00B7} Game optimized",
                "Steam \u{00B7} 154 FPS",
                &dark,
                TextSize::Normal,
                UiLang::En,
            );
            toast_rt.EndDraw(None, None).expect("EndDraw toast");
        }
        let toast_out = out_dir.join("11_corner_toast_dark.png");
        save_wic_png(&f, &toast_bmp, &toast_out).expect("save toast png");
        println!("[CAPTURE] Wrote {}", toast_out.display());
        }
    }

    unsafe {
        CoUninitialize();
    }
}
