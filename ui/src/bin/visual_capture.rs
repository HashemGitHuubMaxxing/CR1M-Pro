use cr1m_ui::d2d::{D2DFactories, UiBitmaps, to_wide_null};
use cr1m_ui::ffi::{ClientInventorySnap, ModConfigSnap, UiSnapshot};
use cr1m_ui::layout::{TextSize, main_window_size, toast_size};
use cr1m_ui::main_window::{HoverTarget, MainRenderState, PopoverView, render_main_window};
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

fn render_window_scene(
    f: &D2DFactories,
    out_dir: &PathBuf,
    file_name: &str,
    snap: &UiSnapshot,
    ui: &MainRenderState,
    palette: &ThemePalette,
) {
    let ts = TextSize::from_config(&snap.cfg.text_size);
    let (win_w, win_h) = main_window_size(ts);
    let dpi = 192.0f32;
    let w_px = (win_w * 2.0) as u32;
    let h_px = (win_h * 2.0) as u32;
    let (wic_bmp, rt) = f.create_wic_target(w_px, h_px, dpi).expect("create_wic_target");
    let bmps = UiBitmaps::from_bytes(f, &rt, LOGO_DARK, LOGO_LIGHT, TOAST_DARK, TOAST_LIGHT);
    unsafe {
        rt.BeginDraw();
        render_main_window(&rt, None, f, Some(&bmps), snap, ui, palette);
        rt.EndDraw(None, None).expect("EndDraw");
    }
    let out = out_dir.join(file_name);
    save_wic_png(f, &wic_bmp, &out).expect("save_wic_png");
    println!("[CAPTURE] Wrote {}", out.display());
}

fn make_base_snapshot() -> UiSnapshot {
    UiSnapshot {
        phase: "Ready".to_string(),
        auth_state: "Licensed".to_string(),
        lang: "EN".to_string(),
        channel_label: "RELEASE".to_string(),
        is_release_channel: true,
        mod_version: "2.7.0".to_string(),
        preferred_client: "STEAM".to_string(),
        active_client: String::new(),
        active_pid: 0,
        monitor_hz: 240,
        target_fps: 154,
        trial_remaining_sec: 0,
        masked_key: "CR1M-SPDU-****-SAF9".to_string(),
        gpu_label: "RX 7900 XTX".to_string(),
        pipeline_label: "OS Flip".to_string(),
        vrr_supported: true,
        vrr_needs_fix: false,
        vrr_manual_app_hint: false,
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
            target_fps_override: 154,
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
        },
        latest_toast: Default::default(),
    }
}

fn main() {
    let out_dir = std::env::args()
        .nth(1)
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("target/visual_capture"));
    std::fs::create_dir_all(&out_dir).expect("create output dir");

    unsafe {
        let _ = CoInitializeEx(None, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    }

    {
        let f = D2DFactories::new().expect("D2DFactories::new");
        let dark = ThemePalette::dark();
        let light = ThemePalette::light();

        // 1. Dark Mode Ready (No C1 badge, no "Ready to launch" pill!)
        let snap_ready = make_base_snapshot();
        render_window_scene(
            &f,
            &out_dir,
            "01_dark_ready.png",
            &snap_ready,
            &MainRenderState::default(),
            &dark,
        );

        // 2. Dark Mode Active (Clean "Game optimized" button — zero 1:1 Aim clutter!)
        let mut snap_active = make_base_snapshot();
        snap_active.phase = "Active".to_string();
        snap_active.active_client = "STEAM".to_string();
        snap_active.active_pid = 8420;
        snap_active.clients.pid_steam = 8420;
        render_window_scene(
            &f,
            &out_dir,
            "02_dark_active.png",
            &snap_active,
            &MainRenderState::default(),
            &dark,
        );

        // 3. Light Mode Free Test Drive (+ Inline Key Paste Strip)
        let mut snap_trial = make_base_snapshot();
        snap_trial.auth_state = "TrialAvailable".to_string();
        snap_trial.trial_remaining_sec = 525;
        snap_trial.cfg.theme = "LIGHT".to_string();
        let mut ui_trial = MainRenderState::default();
        ui_trial.key_input.set_focus(true);
        render_window_scene(
            &f,
            &out_dir,
            "03_light_test_drive.png",
            &snap_trial,
            &ui_trial,
            &light,
        );

        // 4. Dark Mode Gear Popover Main (Appearance + Text Size + Language > + toggles)
        let mut ui_pop_main = MainRenderState::default();
        ui_pop_main.popover = PopoverView::Main;
        render_window_scene(
            &f,
            &out_dir,
            "04_gear_main_dark.png",
            &snap_ready,
            &ui_pop_main,
            &dark,
        );

        // 5. Dark Mode Gear Popover Language Sub-View (Auto + all 6 languages!)
        let mut ui_pop_lang = MainRenderState::default();
        ui_pop_lang.popover = PopoverView::Language;
        ui_pop_lang.hover = HoverTarget::PopItem(36);
        render_window_scene(
            &f,
            &out_dir,
            "05_gear_lang_dark.png",
            &snap_ready,
            &ui_pop_lang,
            &dark,
        );

        // 6. Dark Mode Gear Popover Advanced (VRR [On | Ask | Off] + Classic CMD)
        let mut ui_pop_adv = MainRenderState::default();
        ui_pop_adv.popover = PopoverView::Advanced;
        ui_pop_adv.hover = HoverTarget::PopItem(80);
        render_window_scene(
            &f,
            &out_dir,
            "06_gear_adv_dark.png",
            &snap_ready,
            &ui_pop_adv,
            &dark,
        );

        // 7. Dark Mode Large Text Scale
        let mut snap_large = make_base_snapshot();
        snap_large.cfg.text_size = "LARGE".to_string();
        render_window_scene(
            &f,
            &out_dir,
            "07_dark_large_text.png",
            &snap_large,
            &MainRenderState::default(),
            &dark,
        );

        // 8. Arabic RTL Dark Active
        let mut snap_ar = snap_active.clone();
        snap_ar.lang = "AR".to_string();
        snap_ar.cfg.language = "AR".to_string();
        render_window_scene(
            &f,
            &out_dir,
            "08_dark_arabic_rtl.png",
            &snap_ar,
            &MainRenderState::default(),
            &dark,
        );

        // 9. Tray Menu (Dark)
        let rows = build_tray_menu_rows(&snap_ready);
        let (menu_w, menu_h, _) = compute_tray_menu_rects(&rows, TextSize::Normal);
        let (menu_bmp, menu_rt) = f
            .create_wic_target((menu_w * 2.0) as u32, (menu_h * 2.0) as u32, 192.0)
            .expect("menu wic");
        unsafe {
            menu_rt.BeginDraw();
            render_tray_menu(&menu_rt, None, &f, &rows, Some(0), &dark, TextSize::Normal, UiLang::En);
            menu_rt.EndDraw(None, None).expect("EndDraw menu");
        }
        let menu_out = out_dir.join("09_tray_menu_dark.png");
        save_wic_png(&f, &menu_bmp, &menu_out).expect("save menu png");
        println!("[CAPTURE] Wrote {}", menu_out.display());

        // 10. Corner Toast (Dark with single-letter C icon + clean "Game optimized")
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
        let toast_out = out_dir.join("10_corner_toast_dark.png");
        save_wic_png(&f, &toast_bmp, &toast_out).expect("save toast png");
        println!("[CAPTURE] Wrote {}", toast_out.display());
    }

    unsafe {
        CoUninitialize();
    }
}
