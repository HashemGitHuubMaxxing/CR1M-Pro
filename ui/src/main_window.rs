use crate::d2d::{
    Canvas, D2DFactories, UiBitmaps, measure_text_width, measure_wrapped_text_height,
};
use crate::ffi::UiSnapshot;
use crate::layout::{
    LayoutFlags, MainLayout, RectF, TextSize, compute_main_layout, compute_popover_adv_layout,
    compute_popover_lang_layout, compute_popover_main_layout, compute_support_policies_layout,
    main_window_size, popover_card_rect,
};
use crate::legal_docs::{PolicyTab, SUPPORT_EMAIL, legal_bundle, legal_doc};
use crate::strings::{
    UiLang, format_cooldown_remaining, format_trial_mmss, store_pretty, strings,
};
use crate::text_input::KeyTextInput;
use crate::theme::ThemePalette;
use std::cell::Cell;
use windows::Win32::Graphics::Direct2D::{ID2D1RenderTarget, ID2D1SolidColorBrush};

pub const WM_CR1M_STATE_UPDATED: u32 = 0x8000 + 10;
pub const WM_CR1M_TRAY_CALLBACK: u32 = 0x8000 + 11;
pub const WM_CR1M_OTA_EXIT: u32 = 0x8000 + 12;
pub const WM_CR1M_RELAUNCH_CMD: u32 = 0x8000 + 13;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AppView {
    Home,
    SupportPolicies,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PopoverView {
    Closed,
    Main,
    Language,
    Advanced,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum HoverTarget {
    None,
    Gear,
    Minimize,
    Maximize,
    Close,
    PrimaryCta,
    RelaunchBtn,
    KeyInput,
    KeyUnlock,
    BannerPrimary,
    BannerSecondary,
    Tile(usize),
    Star(usize),
    LicPill,
    PoliciesLink,
    OtaPill,
    PopCardBackground,
    PopItem(u8),
    SpBack,
    SpCopyEmail,
    SpEmailSupport,
    SpQuickLink(usize),
    SpOpenFullPage,
    SpTab(usize),
    SpScrollbar,
}

#[derive(Debug, Clone)]
pub struct MainRenderState {
    pub view: AppView,
    pub policy_tab: PolicyTab,
    pub scroll_y: Cell<f32>,
    pub scroll_max: Cell<f32>,
    pub scroll_thumb: Cell<RectF>,
    pub is_maximized: bool,
    pub copied_feedback: bool,
    pub win_w: f32,
    pub win_h: f32,
    pub popover: PopoverView,
    pub hover: HoverTarget,
    pub key_input: KeyTextInput,
}

impl Default for MainRenderState {
    fn default() -> Self {
        let (w, h) = main_window_size(TextSize::Normal);
        Self {
            view: AppView::Home,
            policy_tab: PolicyTab::Terms,
            scroll_y: Cell::new(0.0),
            scroll_max: Cell::new(0.0),
            scroll_thumb: Cell::new(RectF::new(0.0, 0.0, 0.0, 0.0)),
            is_maximized: false,
            copied_feedback: false,
            win_w: w,
            win_h: h,
            popover: PopoverView::Closed,
            hover: HoverTarget::None,
            key_input: KeyTextInput::default(),
        }
    }
}

pub fn footer_license_label(snap: &UiSnapshot, s: &crate::strings::Strings) -> &'static str {
    if snap.is_licensed() {
        s.lic_lifetime
    } else {
        s.test_drive_prefix
    }
}

pub fn should_show_status_pill(snap: &UiSnapshot) -> bool {
    match snap.phase.as_str() {
        "Launching" | "Patching" | "Updating" | "Initializing" => true,
        "AttentionRequired" => !matches!(snap.auth_state.as_str(), "PaidOffline" | "TrialOffline"),
        "Active" => !snap.is_licensed() && (snap.is_trial_available() || snap.trial_remaining_sec > 0),
        _ => !snap.is_licensed() && !matches!(snap.auth_state.as_str(), "PaidOffline" | "TrialOffline"),
    }
}

pub fn banner_has_primary_btn(kind: &str) -> bool {
    matches!(
        kind,
        "SpooferConfirm" | "RelaunchTip" | "VrrFixPrompt" | "OtaConfirm" | "ClassicCmdConfirm"
    )
}

pub fn layout_flags_for(snap: &UiSnapshot) -> LayoutFlags {
    let ts = TextSize::from_config(&snap.cfg.text_size);
    let show_key = snap.should_show_key_strip();
    let show_err = show_key && !snap.key_error_text.is_empty();
    let has_banner = snap.banner_kind != "None" && !snap.banner_text.is_empty();
    let banner_has_primary = banner_has_primary_btn(&snap.banner_kind);
    let banner_has_secondary = matches!(
        snap.banner_kind.as_str(),
        "SpooferConfirm" | "ClassicCmdConfirm"
    ) || (snap.banner_kind == "VrrFixPrompt" && snap.vrr_manual_app_hint);

    LayoutFlags {
        text_size: ts,
        show_status_pill: should_show_status_pill(snap),
        show_relaunch_btn: snap.is_active(),
        show_key_strip: show_key,
        show_key_error: show_err,
        show_banner: has_banner,
        banner_has_primary,
        banner_has_secondary,
        show_ota_pill: snap.ota_ready,
        is_rtl: UiLang::from_str(&snap.lang).is_rtl(),
    }
}

fn gpu_panel_btn_label(vendor: &str, s: &crate::strings::Strings, compact: bool) -> &'static str {
    match vendor {
        "NVIDIA" => {
            if compact {
                "NVIDIA"
            } else {
                "NVIDIA Panel"
            }
        }
        "AMD" => {
            if compact {
                "AMD"
            } else {
                "AMD Panel"
            }
        }
        "INTEL" => {
            if compact {
                "Intel"
            } else {
                "Intel Panel"
            }
        }
        _ => s.vrr_open_panel_win,
    }
}

fn vrr_state_value_label(snap: &UiSnapshot, s: &crate::strings::Strings) -> &'static str {
    if !snap.win_vrr_enabled {
        s.vrr_state_off
    } else if snap.vrr_driver_off {
        s.vrr_state_gpu_off
    } else {
        s.vrr_state_on
    }
}

fn draw_titlebar_controls(
    c: &Canvas<'_>,
    f: &D2DFactories,
    gear_btn: RectF,
    min_btn: RectF,
    max_btn: RectF,
    close_btn: RectF,
    ui: &MainRenderState,
    palette: &ThemePalette,
) {
    let gear_active = ui.popover != PopoverView::Closed;
    if gear_active || ui.hover == HoverTarget::Gear {
        c.fill_rounded_solid(gear_btn, gear_btn.h * 0.5, palette.icon_hover_bg);
        if gear_active {
            c.stroke_rounded(gear_btn, gear_btn.h * 0.5, palette.hairline, 1.0);
        }
    }
    c.draw_gear_icon(
        f,
        gear_btn.center_x(),
        gear_btn.center_y(),
        if gear_active || ui.hover == HoverTarget::Gear {
            palette.ink
        } else {
            palette.ink_2
        },
    );

    if ui.hover == HoverTarget::Minimize {
        c.fill_rounded_solid(min_btn, min_btn.h * 0.5, palette.icon_hover_bg);
    }
    c.draw_min_icon(
        f,
        min_btn.center_x(),
        min_btn.center_y(),
        if ui.hover == HoverTarget::Minimize {
            palette.ink
        } else {
            palette.ink_2
        },
    );

    if ui.hover == HoverTarget::Maximize {
        c.fill_rounded_solid(max_btn, max_btn.h * 0.5, palette.icon_hover_bg);
    }
    let max_col = if ui.hover == HoverTarget::Maximize {
        palette.ink
    } else {
        palette.ink_2
    };
    if ui.is_maximized {
        c.draw_restore_icon(f, max_btn.center_x(), max_btn.center_y(), max_col);
    } else {
        c.draw_maximize_icon(max_btn.center_x(), max_btn.center_y(), max_col);
    }

    if ui.hover == HoverTarget::Close {
        c.fill_rounded_solid(close_btn, close_btn.h * 0.5, palette.close_hover_bg);
    }
    c.draw_close_icon(
        f,
        close_btn.center_x(),
        close_btn.center_y(),
        if ui.hover == HoverTarget::Close {
            palette.close_hover_ink
        } else {
            palette.ink_2
        },
    );
}

/// Shared pure Direct2D renderer for BOTH the live HWND window AND `visual_capture.rs`!
pub fn render_main_window(
    rt: &ID2D1RenderTarget,
    cached_brush: Option<&ID2D1SolidColorBrush>,
    f: &D2DFactories,
    bitmaps: Option<&UiBitmaps>,
    snap: &UiSnapshot,
    ui: &MainRenderState,
    palette: &ThemePalette,
) {
    let lang = UiLang::from_str(&snap.lang);
    let ts = TextSize::from_config(&snap.cfg.text_size);
    f.ensure_styles(ts, lang.is_rtl());
    let s = strings(lang);
    let sc = ts.ui_scale();
    let (min_w, min_h) = main_window_size(ts);
    let eff_w = ui.win_w.max(min_w);
    let eff_h = ui.win_h.max(min_h);
    let c = Canvas::new(rt, cached_brush);

    // 1. Background Void + Ambient Atmospheric Chrome Glows
    unsafe { rt.Clear(Some(&palette.void_bg.to_d2d())) };
    c.fill_radial_glow(
        eff_w * 0.22,
        eff_h * 0.16,
        (245.0 * sc).max(eff_w * 0.45),
        (235.0 * sc).max(eff_h * 0.40),
        palette.glow_top_left,
        None,
    );
    c.fill_radial_glow(
        eff_w * 0.80,
        eff_h * 0.78,
        (250.0 * sc).max(eff_w * 0.45),
        (240.0 * sc).max(eff_h * 0.40),
        palette.glow_bottom_right,
        None,
    );
    c.draw_top_specular_rim(RectF::new(0.0, 0.0, eff_w, eff_h), palette.spec_rim);

    let titlebar_h = match ui.view {
        AppView::Home => {
            let lay = render_home_view(&c, f, bitmaps, snap, ui, palette, lang, ts, eff_w, eff_h);
            lay.titlebar.h
        }
        AppView::SupportPolicies => {
            let sp = render_support_policies_view(&c, f, ui, palette, lang, ts, eff_w, eff_h);
            sp.titlebar.h
        }
    };

    // Gear Settings Popover Overlay (Main / Language / Advanced)
    if ui.popover != PopoverView::Closed {
        let scrim = if palette.is_dark {
            crate::theme::Rgba::rgba(0, 0, 0, 0.36)
        } else {
            crate::theme::Rgba::rgba(15, 22, 34, 0.16)
        };
        c.fill_rounded_solid(
            RectF::new(0.0, titlebar_h, eff_w, eff_h - titlebar_h),
            0.0,
            scrim,
        );
        render_gear_popover(
            &c, f, snap, eff_w, eff_h, ts, lang, ui.popover, ui.hover, palette, s,
        );
    }
}

#[allow(clippy::too_many_arguments)]
fn render_home_view(
    c: &Canvas<'_>,
    f: &D2DFactories,
    bitmaps: Option<&UiBitmaps>,
    snap: &UiSnapshot,
    ui: &MainRenderState,
    palette: &ThemePalette,
    lang: UiLang,
    ts: TextSize,
    eff_w: f32,
    eff_h: f32,
) -> MainLayout {
    let styles = f.styles();
    let s = strings(lang);
    let is_rtl = lang.is_rtl();
    let sc = ts.ui_scale();
    let flags = layout_flags_for(snap);
    let lay = compute_main_layout(eff_w, eff_h, flags);

    // 2. Integrated Titlebar (Gear / Minimize / Maximize / Close)
    draw_titlebar_controls(
        c,
        f,
        lay.gear_btn,
        lay.min_btn,
        lay.max_btn,
        lay.close_btn,
        ui,
        palette,
    );

    // 3. Hero Chrome Emblem + Halo
    c.fill_radial_glow(
        lay.logo_box.center_x(),
        lay.logo_box.center_y(),
        132.0 * sc,
        58.0 * sc,
        palette.logo_halo_inner,
        Some((0.46, palette.logo_halo_mid)),
    );
    if let Some(bmp) = bitmaps.and_then(|b| {
        if palette.is_dark {
            b.logo_dark.as_ref()
        } else {
            b.logo_light.as_ref()
        }
    }) {
        c.draw_bitmap(bmp, lay.logo_box, 1.0);
    } else {
        c.draw_text_center(f, "CR1M PRO", &styles.display_bold_cta, lay.logo_box, palette.ink);
    }

    // 4. Optional Status Pill
    if let Some(sp_slot) = lay.status_pill {
        let (dot_color, pill_text) = match snap.phase.as_str() {
            "Active" => (
                palette.dot_live,
                format!(
                    "{} \u{00B7} {} FPS \u{00B7} {}",
                    s.active_prefix,
                    snap.target_fps,
                    format_trial_mmss(snap.trial_remaining_sec)
                ),
            ),
            "Launching" => (palette.dot_trial, s.launching_ellipsis.to_string()),
            "Patching" => (palette.dot_trial, s.optimizing_ellipsis.to_string()),
            "Updating" => (palette.dot_trial, s.updating_now.to_string()),
            "Initializing" => (palette.dot_ready, s.initializing.to_string()),
            "AttentionRequired" => match snap.auth_state.as_str() {
                "TrialExpired" => (palette.dot_trial, format!("{} \u{00B7} 00:00", s.test_drive_prefix)),
                "UpdateRequired" => (palette.dot_trial, format!("{} v{}", s.ota_update_pill, snap.ota_version)),
                "PaidCooldown" => (
                    palette.dot_trial,
                    format!(
                        "{} \u{00B7} {}",
                        s.status_cooldown_prefix,
                        format_cooldown_remaining(snap.cooldown_retry_after_sec)
                    ),
                ),
                "PaidTransfersLocked" => (palette.dot_trial, s.status_transfers_locked.to_string()),
                "LicenseRevoked" => (palette.err_text, s.status_license_revoked.to_string()),
                _ => (palette.dot_trial, s.attention_required.to_string()),
            },
            _ => {
                if snap.is_trial_available() {
                    (
                        palette.dot_trial,
                        format!(
                            "{} \u{00B7} {}",
                            s.test_drive_prefix,
                            format_trial_mmss(snap.trial_remaining_sec)
                        ),
                    )
                } else if snap.auth_state == "PaidCooldown" {
                    (
                        palette.dot_trial,
                        format!(
                            "{} \u{00B7} {}",
                            s.status_cooldown_prefix,
                            format_cooldown_remaining(snap.cooldown_retry_after_sec)
                        ),
                    )
                } else if snap.auth_state == "PaidTransfersLocked" {
                    (palette.dot_trial, s.status_transfers_locked.to_string())
                } else if snap.auth_state == "LicenseRevoked" {
                    (palette.err_text, s.status_license_revoked.to_string())
                } else {
                    (palette.dot_trial, s.attention_required.to_string())
                }
            }
        };

        let text_w = measure_text_width(f, &pill_text, &styles.sans_semi_body);
        let pill_w = (text_w + 44.0 * sc).clamp(140.0 * sc, lay.win_w - 44.0 * sc);
        let pill_rc = RectF::new(
            ((lay.win_w - pill_w) * 0.5).round(),
            sp_slot.y,
            pill_w,
            sp_slot.h,
        );
        let rad = pill_rc.h * 0.5;
        c.fill_rounded_vgrad(pill_rc, rad, palette.pill_top, palette.pill_bottom);
        c.draw_top_specular_rim(pill_rc.inset(10.0, 0.0), palette.spec_rim);
        c.stroke_rounded(pill_rc, rad, palette.hairline, 1.0);
        if is_rtl {
            c.draw_glow_dot(pill_rc.right() - 16.0 * sc, pill_rc.center_y(), 3.6, dot_color);
            c.draw_text_left(
                f,
                &pill_text,
                &styles.sans_semi_body,
                RectF::new(pill_rc.x + 12.0 * sc, pill_rc.y, pill_rc.w - 38.0 * sc, pill_rc.h),
                palette.ink_2,
            );
        } else {
            c.draw_glow_dot(pill_rc.x + 16.0 * sc, pill_rc.center_y(), 3.6, dot_color);
            c.draw_text_left(
                f,
                &pill_text,
                &styles.sans_semi_body,
                RectF::new(pill_rc.x + 28.0 * sc, pill_rc.y, pill_rc.w - 38.0 * sc, pill_rc.h),
                palette.ink_2,
            );
        }
    }

    // 5. Primary Liquid Chrome Pill CTA (+ Circular Relaunch Button when Active)
    let cta_rc = lay.primary_cta;
    let cta_rad = cta_rc.h * 0.5;
    let cta_hov = ui.hover == HoverTarget::PrimaryCta;

    if snap.is_active() {
        c.fill_radial_glow(
            cta_rc.center_x(),
            cta_rc.center_y(),
            cta_rc.w * 0.55,
            cta_rc.h * 0.9,
            palette.live_glow,
            None,
        );
        c.fill_rounded_vgrad(
            cta_rc,
            cta_rad,
            palette.card_hover_top,
            palette.card_hover_bottom,
        );
        c.draw_top_specular_rim(cta_rc.inset(20.0, 0.0), palette.spec_rim);
        c.stroke_rounded(cta_rc, cta_rad, palette.live_border, 1.0);

        let label = s.game_optimized;
        let tw = measure_text_width(f, label, &styles.display_bold_cta);
        let gap = 22.0 * sc;
        let total = tw + gap;
        let start_x = cta_rc.center_x() - total * 0.5;
        if is_rtl {
            c.draw_check_icon(f, start_x + tw + gap - 7.0 * sc, cta_rc.center_y(), palette.dot_live);
            c.draw_text_left(
                f,
                label,
                &styles.display_bold_cta,
                RectF::new(start_x - 2.0, cta_rc.y, tw + 6.0, cta_rc.h),
                palette.ink,
            );
        } else {
            c.draw_check_icon(f, start_x + 7.0 * sc, cta_rc.center_y(), palette.dot_live);
            c.draw_text_left(
                f,
                label,
                &styles.display_bold_cta,
                RectF::new(start_x + gap - 2.0, cta_rc.y, tw + 8.0, cta_rc.h),
                palette.ink,
            );
        }

        if let Some(rel_rc) = lay.relaunch_btn {
            let rel_rad = rel_rc.h * 0.5;
            let rel_hov = ui.hover == HoverTarget::RelaunchBtn;
            c.fill_rounded_vgrad(
                rel_rc,
                rel_rad,
                if rel_hov {
                    palette.card_hover_top
                } else {
                    palette.pill_top
                },
                if rel_hov {
                    palette.card_hover_bottom
                } else {
                    palette.pill_bottom
                },
            );
            c.stroke_rounded(
                rel_rc,
                rel_rad,
                if rel_hov {
                    palette.border_strong
                } else {
                    palette.hairline
                },
                1.0,
            );
            c.draw_relaunch_icon(
                f,
                rel_rc.center_x(),
                rel_rc.center_y(),
                if rel_hov { palette.ink } else { palette.ink_2 },
            );
        }
    } else if snap.is_busy_launching() {
        c.fill_rounded_vgrad(cta_rc, cta_rad, palette.card_hover_top, palette.card_hover_bottom);
        c.stroke_rounded(
            cta_rc,
            cta_rad,
            if cta_hov {
                palette.border_strong
            } else {
                palette.hairline
            },
            1.0,
        );
        c.draw_text_center(f, s.cancel_launch, &styles.display_bold_cta, cta_rc, palette.ink);
    } else if snap.is_paid_blocked() {
        // Paid seat temporarily blocked (24h cooldown / transfers locked / offline): Retry button
        c.fill_rounded_vgrad(
            cta_rc,
            cta_rad,
            if cta_hov {
                palette.card_hover_top
            } else {
                palette.card_top
            },
            if cta_hov {
                palette.card_hover_bottom
            } else {
                palette.card_bottom
            },
        );
        c.stroke_rounded(
            cta_rc,
            cta_rad,
            if cta_hov {
                palette.border_strong
            } else {
                palette.hairline
            },
            1.0,
        );
        let tw = measure_text_width(f, s.btn_retry, &styles.display_bold_cta);
        let gap = 22.0 * sc;
        let total = tw + gap;
        let start_x = cta_rc.center_x() - total * 0.5;
        if is_rtl {
            c.draw_relaunch_icon(f, start_x + tw + gap - 7.0 * sc, cta_rc.center_y(), palette.ink);
            c.draw_text_left(
                f,
                s.btn_retry,
                &styles.display_bold_cta,
                RectF::new(start_x - 2.0, cta_rc.y, tw + 6.0, cta_rc.h),
                palette.ink,
            );
        } else {
            c.draw_relaunch_icon(f, start_x + 7.0 * sc, cta_rc.center_y(), palette.ink);
            c.draw_text_left(
                f,
                s.btn_retry,
                &styles.display_bold_cta,
                RectF::new(start_x + gap - 2.0, cta_rc.y, tw + 8.0, cta_rc.h),
                palette.ink,
            );
        }
    } else {
        let cta_enabled =
            snap.is_licensed() || snap.is_trial_available() || snap.auth_state == "UpdateRequired";
        let label = if snap.auth_state == "UpdateRequired" && snap.ota_ready {
            format!("{} v{}", s.tm_install_update, snap.ota_version)
        } else if !snap.is_licensed() && snap.is_trial_available() {
            s.start_test_drive.to_string()
        } else if let Some(pref) = snap.effective_preferred_store() {
            format!("{} {}", s.launch_preferred_prefix, store_pretty(pref))
        } else {
            s.launch_blitz.to_string()
        };

        if cta_enabled {
            c.fill_radial_glow(
                cta_rc.center_x(),
                cta_rc.bottom() - 4.0,
                cta_rc.w * 0.48,
                26.0 * sc,
                palette.cta_glow,
                None,
            );
            c.fill_rounded_vgrad(
                cta_rc,
                cta_rad,
                if cta_hov {
                    palette.cta_hover_top
                } else {
                    palette.cta_top
                },
                if cta_hov {
                    palette.cta_hover_bottom
                } else {
                    palette.cta_bottom
                },
            );
            let tw = measure_text_width(f, &label, &styles.display_bold_cta);
            let gap = 20.0 * sc;
            let total = tw + gap;
            let start_x = cta_rc.center_x() - total * 0.5;
            if is_rtl {
                c.draw_play_icon(f, start_x + tw + gap - 6.0 * sc, cta_rc.center_y(), palette.cta_ink);
                c.draw_text_left(
                    f,
                    &label,
                    &styles.display_bold_cta,
                    RectF::new(start_x - 2.0, cta_rc.y, tw + 6.0, cta_rc.h),
                    palette.cta_ink,
                );
            } else {
                c.draw_play_icon(f, start_x + 6.0 * sc, cta_rc.center_y(), palette.cta_ink);
                c.draw_text_left(
                    f,
                    &label,
                    &styles.display_bold_cta,
                    RectF::new(start_x + gap - 2.0, cta_rc.y, tw + 8.0, cta_rc.h),
                    palette.cta_ink,
                );
            }
        } else {
            let can_buy = matches!(
                snap.auth_state.as_str(),
                "TrialExpired" | "LicenseRevoked"
            );
            let show_hov = can_buy && cta_hov;
            c.fill_rounded_vgrad(
                cta_rc,
                cta_rad,
                if show_hov {
                    palette.card_hover_top
                } else {
                    palette.card_top
                },
                if show_hov {
                    palette.card_hover_bottom
                } else {
                    palette.card_bottom
                },
            );
            c.stroke_rounded(
                cta_rc,
                cta_rad,
                if show_hov {
                    palette.border_strong
                } else {
                    palette.hairline
                },
                1.0,
            );
            let muted_label = if can_buy {
                s.lic_buy_key
            } else {
                s.attention_required
            };
            c.draw_text_center(
                f,
                muted_label,
                &styles.display_bold_cta,
                cta_rc,
                if show_hov { palette.ink } else { palette.ink_2 },
            );
        }
    }

    // 6. Conditional Inline Key Paste Strip (Test Drive / Expired / Blocked / Offline)
    if let (Some(strip_rc), Some(inp_rc), Some(btn_rc)) =
        (lay.key_strip, lay.key_input, lay.key_unlock_btn)
    {
        let rad = strip_rc.h * 0.5;
        c.fill_rounded_vgrad(strip_rc, rad, palette.card_top, palette.card_bottom);
        let border_col = if ui.key_input.focused {
            palette.border_strong
        } else {
            palette.hairline
        };
        c.stroke_rounded(strip_rc, rad, border_col, 1.0);
        ui.key_input.render(c, f, inp_rc, s.key_placeholder, palette);

        let b_rad = btn_rc.h * 0.5;
        let b_hov = ui.hover == HoverTarget::KeyUnlock;
        c.fill_rounded_vgrad(
            btn_rc,
            b_rad,
            if b_hov {
                palette.cta_hover_top
            } else {
                palette.cta_top
            },
            if b_hov {
                palette.cta_hover_bottom
            } else {
                palette.cta_bottom
            },
        );
        let btn_lbl = if snap.key_activation_busy {
            s.unlocking_btn
        } else {
            s.unlock_btn
        };
        c.draw_text_center(f, btn_lbl, &styles.sans_semi_ui, btn_rc, palette.cta_ink);
    }

    if let Some(err_rc) = lay.key_error_line {
        c.draw_text_center(f, &snap.key_error_text, &styles.sans_semi_ui, err_rc, palette.err_text);
    }

    // 7. Conditional Compact Inline Banner
    if let Some(ban_rc) = lay.banner {
        render_inline_banner(c, f, snap, &lay, ban_rc, ui.hover, palette, s, is_rtl);
    }

    // 8. Blitz Editions Section (3 Horizontal Tiles)
    let half_w = lay.section_head.w * 0.52;
    if is_rtl {
        c.draw_text_left(
            f,
            s.section_blitz_editions,
            &styles.sans_semi_body,
            RectF::new(lay.section_head.right() - half_w, lay.section_head.y, half_w, lay.section_head.h),
            palette.ink_2,
        );
        c.draw_text_right(
            f,
            s.section_star_hint,
            &styles.sans_reg_ui,
            RectF::new(lay.section_head.x, lay.section_head.y, lay.section_head.w - half_w + 10.0, lay.section_head.h),
            palette.ink_3,
        );
    } else {
        c.draw_text_left(
            f,
            s.section_blitz_editions,
            &styles.sans_semi_body,
            RectF::new(lay.section_head.x, lay.section_head.y, half_w, lay.section_head.h),
            palette.ink_2,
        );
        c.draw_text_right(
            f,
            s.section_star_hint,
            &styles.sans_reg_ui,
            RectF::new(
                lay.section_head.right() - (lay.section_head.w - half_w + 10.0),
                lay.section_head.y,
                lay.section_head.w - half_w + 10.0,
                lay.section_head.h,
            ),
            palette.ink_3,
        );
    }

    for (idx, item) in lay.tiles.iter().enumerate() {
        let store = item.store;
        let installed = snap.clients.is_installed(store);
        let is_preferred = snap.preferred_client == store;
        let is_running = snap.is_active() && snap.active_client == store;
        let is_hov = ui.hover == HoverTarget::Tile(idx) || ui.hover == HoverTarget::Star(idx);

        let tile = item.tile;
        let rad = 14.0;

        if !installed {
            c.fill_rounded_vgrad(
                tile,
                rad,
                palette.card_top.with_alpha(palette.card_top.a * 0.52),
                palette.card_bottom.with_alpha(palette.card_bottom.a * 0.52),
            );
            c.stroke_rounded(tile, rad, palette.hairline_soft, 1.0);
        } else {
            let elevated = is_preferred || is_running || is_hov;
            c.fill_rounded_vgrad(
                tile,
                rad,
                if elevated {
                    palette.card_hover_top
                } else {
                    palette.card_top
                },
                if elevated {
                    palette.card_hover_bottom
                } else {
                    palette.card_bottom
                },
            );
            c.draw_top_specular_rim(tile.inset(10.0, 0.0), palette.spec_rim);
            let border = if is_running {
                palette.live_tile_border
            } else if is_preferred || is_hov {
                palette.border_strong
            } else {
                palette.hairline
            };
            c.stroke_rounded(tile, rad, border, 1.0);
        }

        let arch = if store == "MSSTORE" { "x64" } else { "x86" };
        let alpha = if installed { 1.0 } else { 0.46 };

        let star_hov = ui.hover == HoverTarget::Star(idx);
        let star_col = if is_preferred || star_hov {
            palette.ink.with_alpha(alpha)
        } else {
            palette.ink_3.with_alpha(alpha)
        };
        if is_rtl {
            c.draw_text_right(
                f,
                arch,
                &styles.mono_reg_tag,
                RectF::new(tile.right() - 54.0 * sc, tile.y + 10.0 * sc, 42.0 * sc, 16.0 * sc),
                palette.ink_3.with_alpha(alpha),
            );
            c.draw_star_icon(
                f,
                tile.x + 16.0 * sc,
                tile.y + 17.0 * sc,
                is_preferred,
                star_col,
            );
        } else {
            c.draw_text_left(
                f,
                arch,
                &styles.mono_reg_tag,
                RectF::new(tile.x + 12.0 * sc, tile.y + 10.0 * sc, 42.0 * sc, 16.0 * sc),
                palette.ink_3.with_alpha(alpha),
            );
            c.draw_star_icon(
                f,
                tile.right() - 16.0 * sc,
                tile.y + 17.0 * sc,
                is_preferred,
                star_col,
            );
        }

        c.draw_text_left(
            f,
            store_pretty(store),
            &styles.sans_bold_title,
            RectF::new(tile.x + 12.0 * sc, tile.y + 34.0 * sc, tile.w - 22.0 * sc, 21.0 * sc),
            palette.ink.with_alpha(alpha),
        );

        let state_y = tile.y + 60.0 * sc;
        let state_h = 18.0 * sc;
        if is_running {
            if is_rtl {
                c.draw_glow_dot(tile.right() - 16.0 * sc, state_y + state_h * 0.5, 3.3, palette.dot_live);
                c.draw_text_left(
                    f,
                    s.state_live_now,
                    &styles.sans_semi_ui,
                    RectF::new(tile.x + 10.0 * sc, state_y, tile.w - 34.0 * sc, state_h),
                    palette.live_text,
                );
            } else {
                c.draw_glow_dot(tile.x + 16.0 * sc, state_y + state_h * 0.5, 3.3, palette.dot_live);
                c.draw_text_left(
                    f,
                    s.state_live_now,
                    &styles.sans_semi_ui,
                    RectF::new(tile.x + 25.0 * sc, state_y, tile.w - 34.0 * sc, state_h),
                    palette.live_text,
                );
            }
        } else if !installed {
            c.draw_text_left(
                f,
                s.state_not_installed,
                &styles.sans_reg_ui,
                RectF::new(tile.x + 12.0 * sc, state_y, tile.w - 22.0 * sc, state_h),
                palette.ink_3.with_alpha(0.60),
            );
        } else if is_preferred {
            c.draw_text_left(
                f,
                s.state_preferred,
                &styles.sans_semi_ui,
                RectF::new(tile.x + 12.0 * sc, state_y, tile.w - 22.0 * sc, state_h),
                palette.ink_2,
            );
        } else {
            c.draw_text_left(
                f,
                s.state_installed,
                &styles.sans_reg_ui,
                RectF::new(tile.x + 12.0 * sc, state_y, tile.w - 22.0 * sc, state_h),
                palette.ink_3,
            );
        }
    }

    // 9. Quiet Minimal Footer (License + Version Pill | Policies & Support | Optional OTA Pill)
    c.fill_rounded_solid(lay.footer, 0.0, palette.footer_bg);
    c.draw_divider(0.0, lay.win_w, lay.footer.y, palette.hairline_soft);

    let short_ver = snap.short_version_label();
    let (lic_lbl, lic_ink) = (footer_license_label(snap, s), palette.ink_2);
    let lbl_w = measure_text_width(f, lic_lbl, &styles.sans_semi_ui);
    let ver_w = measure_text_width(f, &short_ver, &styles.mono_reg_tag);
    let item_gap = (7.0 * sc).round();
    let content_w = lbl_w + item_gap + ver_w;
    let needed_w = (content_w + 22.0 * sc).ceil();

    let lic_rc = if is_rtl {
        let max_lic_w = (lay.lic_pill.right() - lay.policies_link.right() - 8.0 * sc).max(lay.lic_pill.w);
        let actual_lic_w = needed_w.max(lay.lic_pill.w).min(max_lic_w);
        RectF::new(lay.lic_pill.right() - actual_lic_w, lay.lic_pill.y, actual_lic_w, lay.lic_pill.h)
    } else {
        let max_lic_w = (lay.policies_link.x - lay.lic_pill.x - 8.0 * sc).max(lay.lic_pill.w);
        let actual_lic_w = needed_w.max(lay.lic_pill.w).min(max_lic_w);
        RectF::new(lay.lic_pill.x, lay.lic_pill.y, actual_lic_w, lay.lic_pill.h)
    };

    let lic_hov = ui.hover == HoverTarget::LicPill;
    c.fill_rounded_vgrad(
        lic_rc,
        lic_rc.h * 0.5,
        if lic_hov {
            palette.card_hover_top
        } else {
            palette.pill_top
        },
        if lic_hov {
            palette.card_hover_bottom
        } else {
            palette.pill_bottom
        },
    );
    c.stroke_rounded(
        lic_rc,
        lic_rc.h * 0.5,
        if lic_hov {
            palette.border_strong
        } else {
            palette.hairline
        },
        1.0,
    );

    let start_x = (lic_rc.center_x() - content_w * 0.5).round();
    if is_rtl {
        let ver_x = start_x;
        let lbl_x = (ver_x + ver_w + item_gap).round();
        c.draw_text_center(
            f,
            &short_ver,
            &styles.mono_reg_tag,
            RectF::new(ver_x, lic_rc.y, ver_w + 2.0, lic_rc.h),
            palette.ink_3,
        );
        c.draw_text_center(
            f,
            lic_lbl,
            &styles.sans_semi_ui,
            RectF::new(lbl_x, lic_rc.y, lbl_w + 2.0, lic_rc.h),
            lic_ink,
        );
    } else {
        let lbl_x = start_x;
        let ver_x = (lbl_x + lbl_w + item_gap).round();
        c.draw_text_center(
            f,
            lic_lbl,
            &styles.sans_semi_ui,
            RectF::new(lbl_x, lic_rc.y, lbl_w + 2.0, lic_rc.h),
            lic_ink,
        );
        c.draw_text_center(
            f,
            &short_ver,
            &styles.mono_reg_tag,
            RectF::new(ver_x, lic_rc.y, ver_w + 2.0, lic_rc.h),
            palette.ink_3,
        );
    }

    // Subtle Policies & Support link in footer (aligned flush to outer edge, snug frosted pill on hover)
    let pol_hov = ui.hover == HoverTarget::PoliciesLink;
    let pol_tw = measure_text_width(f, s.footer_policies_link, &styles.sans_reg_sub);
    let pol_pill_w = (pol_tw + 18.0 * sc).clamp(64.0 * sc, lay.policies_link.w);
    let pol_rc = if is_rtl {
        RectF::new(lay.policies_link.x, lay.policies_link.y, pol_pill_w, lay.policies_link.h)
    } else {
        RectF::new(
            lay.policies_link.right() - pol_pill_w,
            lay.policies_link.y,
            pol_pill_w,
            lay.policies_link.h,
        )
    };
    if pol_hov {
        c.fill_rounded_solid(pol_rc, pol_rc.h * 0.5, palette.icon_hover_bg);
        c.stroke_rounded(pol_rc, pol_rc.h * 0.5, palette.hairline, 1.0);
        c.draw_text_center(
            f,
            s.footer_policies_link,
            &styles.sans_reg_sub,
            pol_rc,
            palette.ink,
        );
    } else if is_rtl {
        c.draw_text_right(
            f,
            s.footer_policies_link,
            &styles.sans_reg_sub,
            lay.policies_link,
            palette.ink_3,
        );
    } else {
        c.draw_text_right(
            f,
            s.footer_policies_link,
            &styles.sans_reg_sub,
            lay.policies_link,
            palette.ink_3,
        );
    }

    if let Some(ota_rc) = lay.ota_pill {
        let ota_hov = ui.hover == HoverTarget::OtaPill;
        c.fill_rounded_solid(
            ota_rc,
            ota_rc.h * 0.5,
            if ota_hov {
                palette.live_border
            } else {
                palette.live_glow
            },
        );
        c.stroke_rounded(ota_rc, ota_rc.h * 0.5, palette.live_border, 1.0);
        c.draw_text_center(f, s.ota_update_pill, &styles.sans_semi_ui, ota_rc, palette.live_text);
    }

    lay
}

#[allow(clippy::too_many_arguments)]
fn render_support_policies_view(
    c: &Canvas<'_>,
    f: &D2DFactories,
    ui: &MainRenderState,
    palette: &ThemePalette,
    lang: UiLang,
    ts: TextSize,
    eff_w: f32,
    eff_h: f32,
) -> crate::layout::SupportPoliciesLayout {
    let styles = f.styles();
    let s = strings(lang);
    let is_rtl = lang.is_rtl();
    let sc = ts.ui_scale();
    let sp = compute_support_policies_layout(eff_w, eff_h, ts, is_rtl);

    draw_titlebar_controls(
        c,
        f,
        sp.gear_btn,
        sp.min_btn,
        sp.max_btn,
        sp.close_btn,
        ui,
        palette,
    );

    // Header: Back Pill + Title
    let back_hov = ui.hover == HoverTarget::SpBack;
    c.fill_rounded_vgrad(
        sp.back_btn,
        sp.back_btn.h * 0.5,
        if back_hov {
            palette.card_hover_top
        } else {
            palette.pill_top
        },
        if back_hov {
            palette.card_hover_bottom
        } else {
            palette.pill_bottom
        },
    );
    c.stroke_rounded(
        sp.back_btn,
        sp.back_btn.h * 0.5,
        if back_hov {
            palette.border_strong
        } else {
            palette.hairline
        },
        1.0,
    );
    if is_rtl {
        c.draw_chevron_right(f, sp.back_btn.right() - 12.0 * sc, sp.back_btn.center_y(), palette.ink);
        c.draw_text_center(
            f,
            s.sp_back_home,
            &styles.sans_semi_ui,
            RectF::new(sp.back_btn.x + 4.0, sp.back_btn.y, sp.back_btn.w - 20.0 * sc, sp.back_btn.h),
            palette.ink,
        );
    } else {
        c.draw_chevron_left(f, sp.back_btn.x + 12.0 * sc, sp.back_btn.center_y(), palette.ink);
        c.draw_text_center(
            f,
            s.sp_back_home,
            &styles.sans_semi_ui,
            RectF::new(sp.back_btn.x + 16.0 * sc, sp.back_btn.y, sp.back_btn.w - 20.0 * sc, sp.back_btn.h),
            palette.ink,
        );
    }
    c.draw_text_left(f, s.sp_title, &styles.sans_bold_title, sp.header_title, palette.ink);

    // Unified Support & Quick Links Card
    c.fill_rounded_vgrad(sp.support_card, 14.0, palette.card_top, palette.card_bottom);
    c.draw_top_specular_rim(sp.support_card.inset(12.0, 0.0), palette.spec_rim);
    c.stroke_rounded(sp.support_card, 14.0, palette.hairline, 1.0);

    // Row 1: Direct Support email (clean typography at both wide and narrow widths)
    let wide_card = sp.support_card.w >= (540.0 * sc);
    if wide_card {
        let cap_rc = RectF::new(sp.email_rect.x, sp.email_rect.y, sp.email_rect.w, 15.0 * sc);
        let addr_rc = RectF::new(
            sp.email_rect.x,
            sp.email_rect.y + 16.0 * sc,
            sp.email_rect.w,
            19.0 * sc,
        );
        c.draw_text_left(f, s.sp_contact_title, &styles.sans_reg_sub, cap_rc, palette.ink_3);
        if is_rtl {
            c.draw_text_right(f, SUPPORT_EMAIL, &styles.mono_reg_ui, addr_rc, palette.ink);
        } else {
            c.draw_text_left(f, SUPPORT_EMAIL, &styles.mono_reg_ui, addr_rc, palette.ink);
        }
    } else if is_rtl {
        c.draw_text_right(f, SUPPORT_EMAIL, &styles.mono_reg_ui, sp.email_rect, palette.ink);
    } else {
        c.draw_text_left(f, SUPPORT_EMAIL, &styles.mono_reg_ui, sp.email_rect, palette.ink);
    }

    let draw_action_pill = |rc: RectF, label: &str, primary: bool, hov: bool| {
        let rad = rc.h * 0.5;
        if primary {
            c.fill_rounded_vgrad(
                rc,
                rad,
                if hov { palette.cta_hover_top } else { palette.cta_top },
                if hov { palette.cta_hover_bottom } else { palette.cta_bottom },
            );
            c.draw_text_center(f, label, &styles.sans_semi_ui, rc, palette.cta_ink);
        } else {
            c.fill_rounded_solid(
                rc,
                rad,
                if hov { palette.icon_hover_bg } else { palette.seg_track },
            );
            c.stroke_rounded(
                rc,
                rad,
                if hov { palette.border_strong } else { palette.hairline },
                1.0,
            );
            c.draw_text_center(
                f,
                label,
                &styles.sans_semi_ui,
                rc,
                if hov { palette.ink } else { palette.ink_2 },
            );
        }
    };

    let copy_lbl = if ui.copied_feedback {
        s.sp_copied
    } else {
        s.sp_copy_email
    };
    draw_action_pill(
        sp.copy_email_btn,
        copy_lbl,
        true,
        ui.hover == HoverTarget::SpCopyEmail,
    );
    draw_action_pill(
        sp.email_btn,
        s.sp_email_support,
        false,
        ui.hover == HoverTarget::SpEmailSupport,
    );

    // Subtle divider between Support Email row and Quick Links row
    c.draw_divider(
        sp.support_card.x + (12.0 * sc).round(),
        sp.support_card.right() - (12.0 * sc).round(),
        sp.support_divider_y,
        palette.hairline_soft,
    );

    // Row 2: 4 Quick Links (cr1m.net, Recover Key, GitHub, Ko-fi)
    let ql_labels = [
        s.sp_open_website,
        s.sp_recover_key,
        s.sp_github,
        s.sp_kofi,
    ];
    for (i, (&rc, &lbl)) in sp.quick_links.iter().zip(ql_labels.iter()).enumerate() {
        let hov = ui.hover == HoverTarget::SpQuickLink(i);
        let rad = rc.h * 0.5;
        c.fill_rounded_solid(
            rc,
            rad,
            if hov { palette.icon_hover_bg } else { palette.seg_track },
        );
        c.stroke_rounded(
            rc,
            rad,
            if hov { palette.border_strong } else { palette.hairline_soft },
            1.0,
        );
        c.draw_text_center(
            f,
            lbl,
            &styles.sans_reg_sub,
            rc,
            if hov { palette.ink } else { palette.ink_2 },
        );
    }

    // 4 Policy Tabs
    let tab_labels = [
        s.sp_tab_terms,
        s.sp_tab_privacy,
        s.sp_tab_refund,
        s.sp_tab_disclaimer,
    ];
    let tabs_left = sp.tabs[0].x.min(sp.tabs[3].x);
    let tabs_right = sp.tabs[0].right().max(sp.tabs[3].right());
    let outer_tabs = RectF::new(
        tabs_left - 3.0,
        sp.tabs[0].y - 3.0,
        (tabs_right - tabs_left) + 6.0,
        sp.tabs[0].h + 6.0,
    );
    c.fill_rounded_solid(outer_tabs, outer_tabs.h * 0.5, palette.seg_track);
    c.stroke_rounded(outer_tabs, outer_tabs.h * 0.5, palette.seg_border, 1.0);
    for (i, (&rc, &lbl)) in sp.tabs.iter().zip(tab_labels.iter()).enumerate() {
        let is_sel = ui.policy_tab as usize == i;
        let is_hov = ui.hover == HoverTarget::SpTab(i);
        let rad = rc.h * 0.5;
        if is_sel {
            c.fill_rounded_solid(rc, rad, palette.seg_sel_bg);
            if !palette.is_dark {
                c.stroke_rounded(rc, rad, palette.hairline_soft, 1.0);
            }
        } else if is_hov {
            c.fill_rounded_solid(rc, rad, palette.icon_hover_bg);
        }
        c.draw_text_center(
            f,
            lbl,
            &styles.sans_semi_ui,
            rc,
            if is_sel {
                palette.seg_sel_ink
            } else {
                palette.seg_idle_ink
            },
        );
    }

    // Scrollable Document Panel
    c.fill_rounded_vgrad(sp.scroll_viewport, 14.0, palette.card_top, palette.card_bottom);
    c.stroke_rounded(sp.scroll_viewport, 14.0, palette.hairline, 1.0);

    let bundle = legal_bundle(lang);
    let doc = legal_doc(lang, ui.policy_tab);
    let text_w = sp.content_rect.w.max(120.0);

    // Measure total content height first so scroll_max and scrollbar thumb are exact
    let pad_box = (10.0 * sc).round();
    let mut total_h = 0.0f32;

    // 1) License Rules Quick Summary Box (only at top of Terms tab for scannability)
    let rules_inner_w = (text_w - 2.0 * pad_box).max(100.0);
    let mut rules_box_h = 0.0f32;
    if ui.policy_tab == PolicyTab::Terms {
        let mut rh = pad_box + measure_wrapped_text_height(f, s.sp_license_rules_title, &styles.sans_bold_doc_h, rules_inner_w) + 6.0 * sc;
        for rule in bundle.license_rules {
            let line = format!("\u{2022} {}", rule);
            rh += measure_wrapped_text_height(f, &line, &styles.sans_reg_doc_body, rules_inner_w) + 5.0 * sc;
        }
        rules_box_h = rh + pad_box * 0.6;
        total_h += rules_box_h + 12.0 * sc;
    }

    // 2) Document Header + Effective Date + Summary Callout
    let title_h = measure_wrapped_text_height(f, doc.title, &styles.sans_bold_doc_h, text_w);
    let eff_line = format!("{}: {}", s.sp_effective_label, bundle.effective_date);
    let eff_h = measure_wrapped_text_height(f, &eff_line, &styles.sans_reg_sub, text_w);
    let sub_h = measure_wrapped_text_height(f, doc.subtitle, &styles.sans_reg_doc_body, text_w);
    total_h += title_h + 4.0 * sc + eff_h + 6.0 * sc + sub_h + 10.0 * sc;

    let badge_h = measure_wrapped_text_height(f, doc.summary_badge, &styles.sans_semi_doc_sub, rules_inner_w);
    let sum_txt_h = measure_wrapped_text_height(f, doc.summary_text, &styles.sans_reg_doc_body, rules_inner_w);
    let sum_box_h = pad_box + badge_h + 4.0 * sc + sum_txt_h + pad_box;
    total_h += sum_box_h + 14.0 * sc;

    // 3) Sections
    for sec in doc.sections {
        total_h += measure_wrapped_text_height(f, sec.heading, &styles.sans_bold_doc_h, text_w) + 6.0 * sc;
        for p in sec.paragraphs {
            total_h += measure_wrapped_text_height(f, p, &styles.sans_reg_doc_body, text_w) + 8.0 * sc;
        }
        total_h += 6.0 * sc;
    }
    total_h += 12.0 * sc;

    let max_scroll = (total_h - sp.content_rect.h).max(0.0);
    ui.scroll_max.set(max_scroll);
    let scroll_y = ui.scroll_y.get().clamp(0.0, max_scroll);
    ui.scroll_y.set(scroll_y);

    // Draw clipped scrollable content (clipped cleanly to content_rect vertically so text never bleeds into rounded borders)
    let clip_rc = RectF::new(
        sp.scroll_viewport.x + 1.0,
        sp.content_rect.y,
        sp.scroll_viewport.w - 2.0,
        sp.content_rect.h,
    );
    c.with_clip(clip_rc, || {
        let mut y = sp.content_rect.y - scroll_y;
        let x = sp.content_rect.x;
        let vp_top = sp.scroll_viewport.y - 40.0;
        let vp_bot = sp.scroll_viewport.bottom() + 40.0;

        if ui.policy_tab == PolicyTab::Terms {
            let box_rc = RectF::new(x, y, text_w, rules_box_h);
            if box_rc.bottom() >= vp_top && box_rc.y <= vp_bot {
                c.fill_rounded_solid(box_rc, 10.0, palette.info_bg);
                c.stroke_rounded(box_rc, 10.0, palette.info_border, 1.0);
                let mut ry = y + pad_box;
                let h_title = measure_wrapped_text_height(f, s.sp_license_rules_title, &styles.sans_bold_doc_h, rules_inner_w);
                c.draw_wrapped_text(
                    f,
                    s.sp_license_rules_title,
                    &styles.sans_bold_doc_h,
                    RectF::new(x + pad_box, ry, rules_inner_w, h_title + 4.0),
                    palette.ink,
                );
                ry += h_title + 6.0 * sc;
                for rule in bundle.license_rules {
                    let line = format!("\u{2022} {}", rule);
                    let lh = measure_wrapped_text_height(f, &line, &styles.sans_reg_doc_body, rules_inner_w);
                    c.draw_wrapped_text(
                        f,
                        &line,
                        &styles.sans_reg_doc_body,
                        RectF::new(x + pad_box, ry, rules_inner_w, lh + 4.0),
                        palette.ink_2,
                    );
                    ry += lh + 5.0 * sc;
                }
            }
            y += rules_box_h + 12.0 * sc;
        }

        if y + title_h >= vp_top && y <= vp_bot {
            c.draw_wrapped_text(
                f,
                doc.title,
                &styles.sans_bold_doc_h,
                RectF::new(x, y, text_w, title_h + 4.0),
                palette.ink,
            );
        }
        y += title_h + 4.0 * sc;

        if y + eff_h >= vp_top && y <= vp_bot {
            c.draw_wrapped_text(
                f,
                &eff_line,
                &styles.sans_reg_sub,
                RectF::new(x, y, text_w, eff_h + 4.0),
                palette.ink_3,
            );
        }
        y += eff_h + 6.0 * sc;

        if y + sub_h >= vp_top && y <= vp_bot {
            c.draw_wrapped_text(
                f,
                doc.subtitle,
                &styles.sans_reg_doc_body,
                RectF::new(x, y, text_w, sub_h + 4.0),
                palette.ink_2,
            );
        }
        y += sub_h + 10.0 * sc;

        let sum_rc = RectF::new(x, y, text_w, sum_box_h);
        if sum_rc.bottom() >= vp_top && sum_rc.y <= vp_bot {
            c.fill_rounded_solid(sum_rc, 10.0, palette.seg_track);
            c.stroke_rounded(sum_rc, 10.0, palette.hairline_soft, 1.0);
            let mut sy = y + pad_box;
            c.draw_wrapped_text(
                f,
                doc.summary_badge,
                &styles.sans_semi_doc_sub,
                RectF::new(x + pad_box, sy, rules_inner_w, badge_h + 4.0),
                palette.ink,
            );
            sy += badge_h + 4.0 * sc;
            c.draw_wrapped_text(
                f,
                doc.summary_text,
                &styles.sans_reg_doc_body,
                RectF::new(x + pad_box, sy, rules_inner_w, sum_txt_h + 4.0),
                palette.ink_2,
            );
        }
        y += sum_box_h + 14.0 * sc;

        for sec in doc.sections {
            let sh = measure_wrapped_text_height(f, sec.heading, &styles.sans_bold_doc_h, text_w);
            if y + sh >= vp_top && y <= vp_bot {
                c.draw_wrapped_text(
                    f,
                    sec.heading,
                    &styles.sans_bold_doc_h,
                    RectF::new(x, y, text_w, sh + 4.0),
                    palette.ink,
                );
            }
            y += sh + 6.0 * sc;
            for p in sec.paragraphs {
                let ph = measure_wrapped_text_height(f, p, &styles.sans_reg_doc_body, text_w);
                if y + ph >= vp_top && y <= vp_bot {
                    c.draw_wrapped_text(
                        f,
                        p,
                        &styles.sans_reg_doc_body,
                        RectF::new(x, y, text_w, ph + 4.0),
                        palette.ink_2,
                    );
                }
                y += ph + 8.0 * sc;
            }
            y += 6.0 * sc;
        }
    });

    // Sleek custom scrollbar
    if max_scroll > 1.0 {
        c.fill_rounded_solid(
            sp.scrollbar_track,
            sp.scrollbar_track.w * 0.5,
            palette.seg_track,
        );
        let ratio = (sp.content_rect.h / total_h).clamp(0.12, 1.0);
        let thumb_h = (sp.scrollbar_track.h * ratio).max(28.0 * sc);
        let travel = (sp.scrollbar_track.h - thumb_h).max(1.0);
        let thumb_y = sp.scrollbar_track.y + (scroll_y / max_scroll) * travel;
        let thumb = RectF::new(sp.scrollbar_track.x, thumb_y, sp.scrollbar_track.w, thumb_h);
        ui.scroll_thumb.set(thumb);
        c.fill_rounded_solid(
            thumb,
            thumb.w * 0.5,
            if ui.hover == HoverTarget::SpScrollbar {
                palette.ink_2
            } else {
                palette.ink_3
            },
        );
    } else {
        ui.scroll_thumb.set(RectF::new(0.0, 0.0, 0.0, 0.0));
    }

    // Bottom Action Bar: Canonical URL + "Open Full Page on cr1m.net" button
    if is_rtl {
        c.draw_text_right(
            f,
            ui.policy_tab.short_path(),
            &styles.mono_reg_tag,
            sp.doc_footer_url,
            palette.ink_3,
        );
    } else {
        c.draw_text_left(
            f,
            ui.policy_tab.short_path(),
            &styles.mono_reg_tag,
            sp.doc_footer_url,
            palette.ink_3,
        );
    }
    let open_lbl = if wide_card {
        s.sp_open_full_page
    } else {
        s.sp_open_full_short
    };
    draw_action_pill(
        sp.open_full_page_btn,
        open_lbl,
        false,
        ui.hover == HoverTarget::SpOpenFullPage,
    );

    sp
}

#[allow(clippy::too_many_arguments)]
fn render_inline_banner(
    c: &Canvas<'_>,
    f: &D2DFactories,
    snap: &UiSnapshot,
    lay: &MainLayout,
    ban_rc: RectF,
    hover: HoverTarget,
    palette: &ThemePalette,
    s: &crate::strings::Strings,
    is_rtl: bool,
) {
    let styles = f.styles();
    let (bg, border, txt_col) = match snap.banner_kind.as_str() {
        "Error" => (palette.err_bg, palette.err_border, palette.err_text),
        "LicenseKeyInfo" | "Info" => (palette.info_bg, palette.info_border, palette.ink),
        _ => (palette.warn_bg, palette.warn_border, palette.ink),
    };
    c.fill_rounded_solid(ban_rc, 10.0, bg);
    c.stroke_rounded(ban_rc, 10.0, border, 1.0);

    let (text_x, text_w) = if is_rtl {
        let btns_right = lay
            .banner_primary_btn
            .or(lay.banner_secondary_btn)
            .map(|r| r.right() + 8.0)
            .unwrap_or(ban_rc.x + 12.0);
        (btns_right, (ban_rc.right() - 12.0 - btns_right).max(60.0))
    } else {
        let btns_left = lay
            .banner_primary_btn
            .or(lay.banner_secondary_btn)
            .map(|r| r.x - 8.0)
            .unwrap_or(ban_rc.right() - 12.0);
        (ban_rc.x + 12.0, (btns_left - (ban_rc.x + 12.0)).max(60.0))
    };
    let txt_fmt = if snap.banner_kind == "LicenseKeyInfo" {
        &styles.mono_reg_ui
    } else {
        &styles.sans_reg_ui
    };
    c.draw_text_left(
        f,
        &snap.banner_text,
        txt_fmt,
        RectF::new(text_x, ban_rc.y, text_w, ban_rc.h),
        txt_col,
    );

    let (pri_lbl, sec_lbl) = match snap.banner_kind.as_str() {
        "SpooferConfirm" => (Some(s.btn_bind), Some(s.btn_cancel)),
        "RelaunchTip" => (Some(s.btn_relaunch), None),
        "VrrFixPrompt" => (
            Some(s.btn_fix_vrr),
            if snap.vrr_manual_app_hint {
                Some(s.btn_gpu_app)
            } else {
                None
            },
        ),
        "OtaConfirm" => (Some(s.btn_update), None),
        "ClassicCmdConfirm" => (Some(s.btn_switch_now), Some(s.btn_next_launch)),
        _ => (None, None),
    };

    if let (Some(pri_rc), Some(lbl)) = (lay.banner_primary_btn, pri_lbl) {
        let hov = hover == HoverTarget::BannerPrimary;
        c.fill_rounded_vgrad(
            pri_rc,
            pri_rc.h * 0.5,
            if hov { palette.cta_hover_top } else { palette.cta_top },
            if hov { palette.cta_hover_bottom } else { palette.cta_bottom },
        );
        c.draw_text_center(f, lbl, &styles.sans_semi_ui, pri_rc, palette.cta_ink);
    }

    if let Some(sec_rc) = lay.banner_secondary_btn {
        let hov = hover == HoverTarget::BannerSecondary;
        if let Some(lbl) = sec_lbl {
            c.fill_rounded_solid(
                sec_rc,
                sec_rc.h * 0.5,
                if hov {
                    palette.icon_hover_bg
                } else {
                    palette.seg_track
                },
            );
            c.stroke_rounded(sec_rc, sec_rc.h * 0.5, palette.hairline, 1.0);
            c.draw_text_center(f, lbl, &styles.sans_semi_ui, sec_rc, palette.ink_2);
        } else {
            if hov {
                c.fill_rounded_solid(sec_rc, sec_rc.h * 0.5, palette.icon_hover_bg);
            }
            c.draw_close_icon(f, sec_rc.center_x(), sec_rc.center_y(), palette.ink_2);
        }
    }
}

fn draw_segmented_control(
    c: &Canvas<'_>,
    f: &D2DFactories,
    segments: &[RectF],
    labels: &[&str],
    selected_idx: usize,
    hover_base: u8,
    hover: HoverTarget,
    palette: &ThemePalette,
) {
    if segments.is_empty() {
        return;
    }
    let styles = f.styles();
    let outer = RectF::new(
        segments[0].x - 3.0,
        segments[0].y - 3.0,
        (segments[segments.len() - 1].right() - segments[0].x) + 6.0,
        segments[0].h + 6.0,
    );
    let outer_r = outer.h * 0.5;
    c.fill_rounded_solid(outer, outer_r, palette.seg_track);
    c.stroke_rounded(outer, outer_r, palette.seg_border, 1.0);

    for (i, (&rc, &lbl)) in segments.iter().zip(labels.iter()).enumerate() {
        let is_sel = i == selected_idx;
        let is_hov = hover == HoverTarget::PopItem(hover_base + i as u8);
        let r = rc.h * 0.5;
        if is_sel {
            c.fill_rounded_solid(rc, r, palette.seg_sel_bg);
            if !palette.is_dark {
                c.stroke_rounded(rc, r, palette.hairline_soft, 1.0);
            } else {
                c.draw_top_specular_rim(rc.inset(6.0, 0.0), palette.spec_rim);
            }
        } else if is_hov {
            c.fill_rounded_solid(rc, r, palette.icon_hover_bg);
        }
        c.draw_text_center(
            f,
            lbl,
            &styles.sans_semi_ui,
            rc,
            if is_sel {
                palette.seg_sel_ink
            } else {
                palette.seg_idle_ink
            },
        );
    }
}

#[allow(clippy::too_many_arguments)]
fn render_gear_popover(
    c: &Canvas<'_>,
    f: &D2DFactories,
    snap: &UiSnapshot,
    win_w: f32,
    win_h: f32,
    ts: TextSize,
    lang: UiLang,
    view: PopoverView,
    hover: HoverTarget,
    palette: &ThemePalette,
    s: &crate::strings::Strings,
) {
    let styles = f.styles();
    let sc = ts.ui_scale();
    let is_rtl = lang.is_rtl();
    let card = popover_card_rect(win_w, win_h, ts);
    c.fill_rounded_solid(card, 16.0, palette.pop_bg);
    c.with_clip(card.inset(1.0, 1.0), || {
        c.fill_radial_glow(
            card.center_x(),
            card.y + 8.0,
            card.w * 0.58,
            72.0 * sc,
            palette.pop_glow,
            None,
        );
    });
    c.draw_top_specular_rim(card.inset(14.0, 0.0), palette.spec_rim);
    c.stroke_rounded(card, 16.0, palette.pop_border, 1.0);

    let ix = card.x + (14.0 * sc).round();
    let iw = card.w - (28.0 * sc).round();

    match view {
        PopoverView::Main => {
            let p = compute_popover_main_layout(win_w, win_h, ts);

            // Appearance
            c.draw_text_left(
                f,
                s.pop_appearance,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (10.0 * sc).round(), iw, (18.0 * sc).round()),
                palette.pop_label,
            );
            let theme_sel = match snap.cfg.theme.as_str() {
                "DARK" => 1,
                "LIGHT" => 2,
                _ => 0,
            };
            draw_segmented_control(
                c,
                f,
                &p.theme_seg,
                &[s.pop_auto, s.pop_dark, s.pop_light],
                theme_sel,
                0,
                hover,
                palette,
            );

            // Text Size
            c.draw_text_left(
                f,
                s.pop_text_size,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (66.0 * sc).round(), iw, (18.0 * sc).round()),
                palette.pop_label,
            );
            let ts_sel = match ts {
                TextSize::Compact => 0,
                TextSize::Normal => 1,
                TextSize::Large => 2,
            };
            draw_segmented_control(
                c,
                f,
                &p.text_size_seg,
                &[s.pop_ts_compact, s.pop_ts_normal, s.pop_ts_large],
                ts_sel,
                5,
                hover,
                palette,
            );

            // Language Row
            if hover == HoverTarget::PopItem(10) {
                c.fill_rounded_solid(p.lang_row.inset(-5.0, -1.0), 8.0, palette.icon_hover_bg);
            }
            let cur_lang_val = if snap.cfg.language.eq_ignore_ascii_case("AUTO") {
                format!("{} ({})", s.pop_auto, lang.native_name())
            } else {
                lang.native_name().to_string()
            };
            if is_rtl {
                c.draw_chevron_left(f, p.lang_row.x + 6.0, p.lang_row.center_y(), palette.ink_2);
                c.draw_text_left(
                    f,
                    s.pop_language,
                    &styles.sans_semi_ui,
                    RectF::new(p.lang_row.x + 20.0, p.lang_row.y, p.lang_row.w - 20.0, p.lang_row.h),
                    palette.pop_label,
                );
                c.draw_text_right(
                    f,
                    &cur_lang_val,
                    &styles.sans_reg_ui,
                    RectF::new(p.lang_row.x + 18.0, p.lang_row.y, p.lang_row.w * 0.56, p.lang_row.h),
                    palette.pop_sub,
                );
            } else {
                c.draw_text_left(
                    f,
                    s.pop_language,
                    &styles.sans_semi_ui,
                    RectF::new(p.lang_row.x, p.lang_row.y, p.lang_row.w * 0.44, p.lang_row.h),
                    palette.pop_label,
                );
                c.draw_text_right(
                    f,
                    &cur_lang_val,
                    &styles.sans_reg_ui,
                    RectF::new(p.lang_row.x + p.lang_row.w * 0.42, p.lang_row.y, p.lang_row.w * 0.58 - 18.0, p.lang_row.h),
                    palette.pop_sub,
                );
                c.draw_chevron_right(f, p.lang_row.right() - 6.0, p.lang_row.center_y(), palette.ink_2);
            }

            c.draw_divider(ix, ix + iw, card.y + (168.0 * sc).round(), palette.hairline_soft);

            // Toggle Rows
            let rows = [
                (
                    p.tray_left_row,
                    p.tray_left_toggle,
                    s.pop_tray_left_title,
                    s.pop_tray_left_sub,
                    snap.cfg.tray_left_click != "OPEN",
                    20u8,
                ),
                (
                    p.min_close_row,
                    p.min_close_toggle,
                    s.pop_min_close_title,
                    s.pop_min_close_sub,
                    snap.cfg.minimize_on_close,
                    21u8,
                ),
                (
                    p.startup_row,
                    p.startup_toggle,
                    s.pop_startup_title,
                    s.pop_startup_sub,
                    snap.cfg.start_with_windows,
                    22u8,
                ),
            ];
            for (row_rc, tog_rc, title, sub, is_on, hid) in rows {
                if hover == HoverTarget::PopItem(hid) {
                    c.fill_rounded_solid(row_rc.inset(-5.0, -2.0), 8.0, palette.icon_hover_bg);
                }
                if is_rtl {
                    let rtl_tog = RectF::new(row_rc.x, tog_rc.y, tog_rc.w, tog_rc.h);
                    let tx = row_rc.x + 42.0 * sc;
                    let tw = row_rc.w - 42.0 * sc;
                    c.draw_text_left(
                        f,
                        title,
                        &styles.sans_semi_ui,
                        RectF::new(tx, row_rc.y + (1.0 * sc).round(), tw, (17.0 * sc).round()),
                        palette.pop_label,
                    );
                    c.draw_text_left(
                        f,
                        sub,
                        &styles.sans_reg_sub,
                        RectF::new(tx, row_rc.y + (18.0 * sc).round(), tw, (16.0 * sc).round()),
                        palette.pop_sub,
                    );
                    c.draw_toggle_pill(rtl_tog, is_on, palette);
                } else {
                    c.draw_text_left(
                        f,
                        title,
                        &styles.sans_semi_ui,
                        RectF::new(row_rc.x, row_rc.y + (1.0 * sc).round(), row_rc.w - 42.0 * sc, (17.0 * sc).round()),
                        palette.pop_label,
                    );
                    c.draw_text_left(
                        f,
                        sub,
                        &styles.sans_reg_sub,
                        RectF::new(row_rc.x, row_rc.y + (18.0 * sc).round(), row_rc.w - 42.0 * sc, (16.0 * sc).round()),
                        palette.pop_sub,
                    );
                    c.draw_toggle_pill(tog_rc, is_on, palette);
                }
            }

            c.draw_divider(ix, ix + iw, card.y + (308.0 * sc).round(), palette.hairline_soft);

            // Advanced / FPS & Pipeline Row
            if hover == HoverTarget::PopItem(23) {
                c.fill_rounded_solid(p.advanced_row.inset(-5.0, -1.0), 8.0, palette.icon_hover_bg);
            }
            if is_rtl {
                c.draw_chevron_left(f, p.advanced_row.x + 6.0, p.advanced_row.center_y(), palette.ink_2);
                c.draw_text_left(
                    f,
                    s.pop_advanced_title,
                    &styles.sans_semi_ui,
                    RectF::new(p.advanced_row.x + 22.0, p.advanced_row.y + (3.0 * sc).round(), p.advanced_row.w - 22.0, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    s.pop_advanced_sub,
                    &styles.sans_reg_sub,
                    RectF::new(p.advanced_row.x + 22.0, p.advanced_row.y + (21.0 * sc).round(), p.advanced_row.w - 22.0, (16.0 * sc).round()),
                    palette.pop_sub,
                );
            } else {
                c.draw_text_left(
                    f,
                    s.pop_advanced_title,
                    &styles.sans_semi_ui,
                    RectF::new(p.advanced_row.x, p.advanced_row.y + (3.0 * sc).round(), p.advanced_row.w - 22.0, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    s.pop_advanced_sub,
                    &styles.sans_reg_sub,
                    RectF::new(p.advanced_row.x, p.advanced_row.y + (21.0 * sc).round(), p.advanced_row.w - 22.0, (16.0 * sc).round()),
                    palette.pop_sub,
                );
                c.draw_chevron_right(f, p.advanced_row.right() - 6.0, p.advanced_row.center_y(), palette.ink_2);
            }

            c.draw_divider(ix, ix + iw, card.y + (364.0 * sc).round(), palette.hairline_soft);

            // Support & Policies Row (RTL-aware chevron)
            if hover == HoverTarget::PopItem(24) {
                c.fill_rounded_solid(p.support_row.inset(-5.0, -1.0), 8.0, palette.icon_hover_bg);
            }
            if is_rtl {
                c.draw_chevron_left(f, p.support_row.x + 6.0, p.support_row.center_y(), palette.ink_2);
                c.draw_text_left(
                    f,
                    s.pop_support_policies_title,
                    &styles.sans_semi_ui,
                    RectF::new(p.support_row.x + 22.0, p.support_row.y + (4.0 * sc).round(), p.support_row.w - 22.0, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    s.pop_support_policies_sub,
                    &styles.sans_reg_sub,
                    RectF::new(p.support_row.x + 22.0, p.support_row.y + (23.0 * sc).round(), p.support_row.w - 22.0, (16.0 * sc).round()),
                    palette.pop_sub,
                );
            } else {
                c.draw_text_left(
                    f,
                    s.pop_support_policies_title,
                    &styles.sans_semi_ui,
                    RectF::new(p.support_row.x, p.support_row.y + (4.0 * sc).round(), p.support_row.w - 22.0, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    s.pop_support_policies_sub,
                    &styles.sans_reg_sub,
                    RectF::new(p.support_row.x, p.support_row.y + (23.0 * sc).round(), p.support_row.w - 22.0, (16.0 * sc).round()),
                    palette.pop_sub,
                );
                c.draw_chevron_right(f, p.support_row.right() - 6.0, p.support_row.center_y(), palette.ink_2);
            }
        }
        PopoverView::Language => {
            let l = compute_popover_lang_layout(win_w, win_h, ts);

            if hover == HoverTarget::PopItem(30) {
                c.fill_rounded_solid(l.back_row, 8.0, palette.icon_hover_bg);
            }
            if is_rtl {
                c.draw_chevron_right(f, l.back_row.right() - 8.0, l.back_row.center_y(), palette.ink);
                c.draw_text_left(
                    f,
                    s.pop_language,
                    &styles.sans_semi_body,
                    RectF::new(l.back_row.x + 4.0, l.back_row.y, l.back_row.w - 24.0, l.back_row.h),
                    palette.ink,
                );
            } else {
                c.draw_chevron_left(f, l.back_row.x + 8.0, l.back_row.center_y(), palette.ink);
                c.draw_text_left(
                    f,
                    s.pop_language,
                    &styles.sans_semi_body,
                    RectF::new(l.back_row.x + 20.0, l.back_row.y, l.back_row.w - 24.0, l.back_row.h),
                    palette.ink,
                );
            }

            let is_auto_mode = snap.cfg.language.eq_ignore_ascii_case("AUTO");
            let auto_sub = if !snap.cfg.detected_country.is_empty() {
                format!("{} \u{00B7} {}", snap.cfg.detected_country, lang.native_name())
            } else {
                lang.native_name().to_string()
            };

            let items: [(String, Option<String>, bool, u8); 7] = [
                (s.pop_lang_auto_label.to_string(), Some(auto_sub), is_auto_mode, 31),
                ("English".to_string(), None, !is_auto_mode && snap.cfg.language == "EN", 32),
                ("Русский".to_string(), None, !is_auto_mode && snap.cfg.language == "RU", 33),
                ("Français".to_string(), None, !is_auto_mode && snap.cfg.language == "FR", 34),
                ("Türkçe".to_string(), None, !is_auto_mode && snap.cfg.language == "TR", 35),
                ("العربية".to_string(), None, !is_auto_mode && snap.cfg.language == "AR", 36),
                ("Polski".to_string(), None, !is_auto_mode && snap.cfg.language == "PL", 37),
            ];

            for (idx, (title, sub, selected, hid)) in items.iter().enumerate() {
                let rc = l.lang_rows[idx];
                let is_hov = hover == HoverTarget::PopItem(*hid);
                if *selected {
                    c.fill_rounded_solid(rc, 9.0, palette.seg_sel_bg);
                    if !palette.is_dark {
                        c.stroke_rounded(rc, 9.0, palette.hairline_soft, 1.0);
                    }
                } else if is_hov {
                    c.fill_rounded_solid(rc, 9.0, palette.icon_hover_bg);
                }

                let text_col = if *selected { palette.seg_sel_ink } else { palette.pop_label };
                let tx = if is_rtl { rc.x + 28.0 } else { rc.x + 10.0 };
                let tw = rc.w - 38.0;
                if let Some(sub_txt) = sub {
                    c.draw_text_left(
                        f,
                        title,
                        &styles.sans_semi_ui,
                        RectF::new(tx, rc.y + (5.0 * sc).round(), tw, (19.0 * sc).round()),
                        text_col,
                    );
                    c.draw_text_left(
                        f,
                        sub_txt,
                        &styles.sans_reg_sub,
                        RectF::new(tx, rc.y + (24.0 * sc).round(), tw, (16.0 * sc).round()),
                        palette.pop_sub,
                    );
                } else {
                    c.draw_text_left(
                        f,
                        title,
                        &styles.sans_semi_body,
                        RectF::new(tx, rc.y, tw, rc.h),
                        text_col,
                    );
                }
                if *selected {
                    let check_x = if is_rtl { rc.x + 14.0 } else { rc.right() - 14.0 };
                    c.draw_check_icon(f, check_x, rc.center_y(), palette.dot_live);
                }
            }
        }
        PopoverView::Advanced => {
            let a = compute_popover_adv_layout(win_w, win_h, ts);

            if hover == HoverTarget::PopItem(40) {
                c.fill_rounded_solid(a.back_row, 8.0, palette.icon_hover_bg);
            }
            if is_rtl {
                c.draw_chevron_right(f, a.back_row.right() - 8.0, a.back_row.center_y(), palette.ink);
                c.draw_text_left(
                    f,
                    s.adv_back_title,
                    &styles.sans_semi_body,
                    RectF::new(a.back_row.x + 4.0, a.back_row.y, a.back_row.w - 24.0, a.back_row.h),
                    palette.ink,
                );
            } else {
                c.draw_chevron_left(f, a.back_row.x + 8.0, a.back_row.center_y(), palette.ink);
                c.draw_text_left(
                    f,
                    s.adv_back_title,
                    &styles.sans_semi_body,
                    RectF::new(a.back_row.x + 20.0, a.back_row.y, a.back_row.w - 24.0, a.back_row.h),
                    palette.ink,
                );
            }

            // Target FPS (+ live effective target readout on the opposite side, RTL-safe)
            let fps_hdr_y = card.y + (46.0 * sc).round();
            let fps_hdr_h = (17.0 * sc).round();
            let eff_lbl = format!("{} FPS \u{00B7} {} Hz", snap.target_fps, snap.monitor_hz);
            if is_rtl {
                c.draw_text_left(
                    f,
                    &eff_lbl,
                    &styles.mono_reg_tag,
                    RectF::new(ix, fps_hdr_y, iw * 0.56, fps_hdr_h),
                    palette.pop_sub,
                );
                c.draw_text_left(
                    f,
                    s.adv_target_fps,
                    &styles.sans_semi_ui,
                    RectF::new(ix + iw * 0.52, fps_hdr_y, iw * 0.48, fps_hdr_h),
                    palette.pop_label,
                );
            } else {
                c.draw_text_left(
                    f,
                    s.adv_target_fps,
                    &styles.sans_semi_ui,
                    RectF::new(ix, fps_hdr_y, iw * 0.48, fps_hdr_h),
                    palette.pop_label,
                );
                c.draw_text_right(
                    f,
                    &eff_lbl,
                    &styles.mono_reg_tag,
                    RectF::new(ix + iw * 0.44, fps_hdr_y, iw * 0.56, fps_hdr_h),
                    palette.pop_sub,
                );
            }
            let fps_sel = match snap.cfg.target_fps_override {
                0 => 0,
                120 => 1,
                144 => 2,
                154 => 3,
                225..=240 => 4,
                _ => usize::MAX,
            };
            draw_segmented_control(
                c,
                f,
                &a.fps_seg,
                &[s.pop_auto, "120", "144", "154", "225"],
                fps_sel,
                50,
                hover,
                palette,
            );

            // Permanent Smooth VRR cap note
            c.draw_text_left(
                f,
                s.adv_vrr_cap_note,
                &styles.sans_reg_sub,
                RectF::new(ix, card.y + (100.0 * sc).round(), iw, (16.0 * sc).round()),
                palette.pop_sub,
            );

            // DX11 Pipeline
            c.draw_text_left(
                f,
                s.adv_dx11_pipeline,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (126.0 * sc).round(), iw, (17.0 * sc).round()),
                palette.pop_label,
            );
            let pipe_sel = match snap.cfg.display_pipeline.as_str() {
                "OS_UPGRADE" => 1,
                "FLIP" | "DX11_NATIVE" | "DX11" => 2,
                _ => 0,
            };
            draw_segmented_control(
                c,
                f,
                &a.pipeline_seg,
                &[s.pop_auto, "OS Flip", "DX11"],
                pipe_sel,
                60,
                hover,
                palette,
            );

            // Pacer Mode
            c.draw_text_left(
                f,
                s.adv_pacer_mode,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (186.0 * sc).round(), iw, (17.0 * sc).round()),
                palette.pop_label,
            );
            let pacer_sel = match snap.cfg.pacer_mode.as_str() {
                "HYBRID" => 1,
                "SPIN" => 2,
                _ => 0,
            };
            draw_segmented_control(
                c,
                f,
                &a.pacer_seg,
                &[s.pop_auto, "Hybrid", "Spin"],
                pacer_sel,
                70,
                hover,
                palette,
            );

            c.draw_divider(ix, ix + iw, card.y + (248.0 * sc).round(), palette.hairline_soft);

            // Windows VRR Header + Clean Text State (zero colored status dot) + GPU Control Panel Action
            let needs_en = snap.vrr_needs_enable();
            let vrr_hdr_y = card.y + (260.0 * sc).round();
            let vrr_hdr_h = (18.0 * sc).round();
            let vrr_val = vrr_state_value_label(snap, s);
            let vrr_val_col = if needs_en {
                palette.dot_trial
            } else {
                palette.pop_sub
            };
            if is_rtl {
                c.draw_text_right(
                    f,
                    vrr_val,
                    &styles.sans_semi_ui,
                    RectF::new(ix, vrr_hdr_y, iw * 0.44, vrr_hdr_h),
                    vrr_val_col,
                );
                c.draw_text_left(
                    f,
                    s.adv_vrr_title,
                    &styles.sans_semi_ui,
                    RectF::new(ix + iw * 0.42, vrr_hdr_y, iw * 0.58, vrr_hdr_h),
                    palette.pop_label,
                );
            } else {
                c.draw_text_left(
                    f,
                    s.adv_vrr_title,
                    &styles.sans_semi_ui,
                    RectF::new(ix, vrr_hdr_y, iw * 0.62, vrr_hdr_h),
                    palette.pop_label,
                );
                c.draw_text_right(
                    f,
                    vrr_val,
                    &styles.sans_semi_ui,
                    RectF::new(ix + iw * 0.56, vrr_hdr_y, iw * 0.44, vrr_hdr_h),
                    vrr_val_col,
                );
            }

            if needs_en {
                let en_hov = hover == HoverTarget::PopItem(80);
                let en_rad = a.vrr_enable_btn.h * 0.5;
                c.fill_rounded_vgrad(
                    a.vrr_enable_btn,
                    en_rad,
                    if en_hov { palette.cta_hover_top } else { palette.cta_top },
                    if en_hov { palette.cta_hover_bottom } else { palette.cta_bottom },
                );
                c.draw_text_center(
                    f,
                    s.vrr_enable_btn,
                    &styles.sans_semi_ui,
                    a.vrr_enable_btn,
                    palette.cta_ink,
                );

                let gpu_hov = hover == HoverTarget::PopItem(81);
                let gpu_rad = a.vrr_gpu_btn.h * 0.5;
                c.fill_rounded_solid(
                    a.vrr_gpu_btn,
                    gpu_rad,
                    if gpu_hov { palette.icon_hover_bg } else { palette.seg_track },
                );
                c.stroke_rounded(
                    a.vrr_gpu_btn,
                    gpu_rad,
                    if gpu_hov { palette.border_strong } else { palette.hairline },
                    1.0,
                );
                c.draw_text_center(
                    f,
                    gpu_panel_btn_label(&snap.gpu_panel_vendor, s, false),
                    &styles.sans_semi_ui,
                    a.vrr_gpu_btn,
                    if gpu_hov { palette.ink } else { palette.ink_2 },
                );
            } else {
                let gpu_hov = hover == HoverTarget::PopItem(81);
                let gpu_rad = a.vrr_gpu_full_btn.h * 0.5;
                c.fill_rounded_solid(
                    a.vrr_gpu_full_btn,
                    gpu_rad,
                    if gpu_hov { palette.icon_hover_bg } else { palette.seg_track },
                );
                c.stroke_rounded(
                    a.vrr_gpu_full_btn,
                    gpu_rad,
                    if gpu_hov { palette.border_strong } else { palette.hairline },
                    1.0,
                );
                c.draw_text_center(
                    f,
                    gpu_panel_btn_label(&snap.gpu_panel_vendor, s, false),
                    &styles.sans_semi_ui,
                    a.vrr_gpu_full_btn,
                    if gpu_hov { palette.ink } else { palette.ink_2 },
                );
            }

            c.draw_divider(ix, ix + iw, card.y + (340.0 * sc).round(), palette.hairline_soft);

            // Classic CMD Terminal Toggle
            if hover == HoverTarget::PopItem(90) {
                c.fill_rounded_solid(
                    a.classic_cmd_row.inset(-5.0, -1.0),
                    8.0,
                    palette.icon_hover_bg,
                );
            }
            if is_rtl {
                let rtl_tog = RectF::new(a.classic_cmd_row.x, a.classic_cmd_toggle.y, a.classic_cmd_toggle.w, a.classic_cmd_toggle.h);
                let tx = a.classic_cmd_row.x + 42.0 * sc;
                let tw = a.classic_cmd_row.w - 42.0 * sc;
                c.draw_text_left(
                    f,
                    s.adv_classic_cmd_title,
                    &styles.sans_semi_ui,
                    RectF::new(tx, a.classic_cmd_row.y + (7.0 * sc).round(), tw, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    s.adv_classic_cmd_sub,
                    &styles.sans_reg_sub,
                    RectF::new(tx, a.classic_cmd_row.y + (26.0 * sc).round(), tw, (16.0 * sc).round()),
                    palette.pop_sub,
                );
                c.draw_toggle_pill(rtl_tog, snap.cfg.classic_console_mode, palette);
            } else {
                c.draw_text_left(
                    f,
                    s.adv_classic_cmd_title,
                    &styles.sans_semi_ui,
                    RectF::new(a.classic_cmd_row.x, a.classic_cmd_row.y + (7.0 * sc).round(), a.classic_cmd_row.w - 42.0 * sc, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    s.adv_classic_cmd_sub,
                    &styles.sans_reg_sub,
                    RectF::new(a.classic_cmd_row.x, a.classic_cmd_row.y + (26.0 * sc).round(), a.classic_cmd_row.w - 42.0 * sc, (16.0 * sc).round()),
                    palette.pop_sub,
                );
                c.draw_toggle_pill(a.classic_cmd_toggle, snap.cfg.classic_console_mode, palette);
            }
        }
        PopoverView::Closed => {}
    }
}

pub fn hit_test_main(x: f32, y: f32, snap: &UiSnapshot, ui: &MainRenderState) -> HoverTarget {
    let ts = TextSize::from_config(&snap.cfg.text_size);
    let is_rtl = UiLang::from_str(&snap.lang).is_rtl();
    let (min_w, min_h) = main_window_size(ts);
    let eff_w = ui.win_w.max(min_w);
    let eff_h = ui.win_h.max(min_h);

    let (_tb, gear_btn, min_btn, max_btn, close_btn) =
        crate::layout::compute_titlebar_controls(eff_w, ts);

    if close_btn.contains(x, y) {
        return HoverTarget::Close;
    }
    if max_btn.contains(x, y) {
        return HoverTarget::Maximize;
    }
    if min_btn.contains(x, y) {
        return HoverTarget::Minimize;
    }
    if gear_btn.contains(x, y) {
        return HoverTarget::Gear;
    }

    let hit_seg = |segs: &[RectF], base_id: u8| -> Option<HoverTarget> {
        if segs.is_empty() {
            return None;
        }
        let outer = RectF::new(
            segs[0].x - 3.0,
            segs[0].y - 3.0,
            (segs[segs.len() - 1].right() - segs[0].x) + 6.0,
            segs[0].h + 6.0,
        );
        if !outer.contains(x, y) {
            return None;
        }
        for (i, r) in segs.iter().enumerate() {
            let left = if i == 0 { outer.x } else { (segs[i - 1].right() + r.x) * 0.5 };
            let right = if i + 1 == segs.len() { outer.right() } else { (r.right() + segs[i + 1].x) * 0.5 };
            if x >= left && x <= right {
                return Some(HoverTarget::PopItem(base_id + i as u8));
            }
        }
        None
    };

    match ui.popover {
        PopoverView::Main => {
            let p = compute_popover_main_layout(eff_w, eff_h, ts);
            if p.card.contains(x, y) {
                if let Some(h) = hit_seg(&p.theme_seg, 0) {
                    return h;
                }
                if let Some(h) = hit_seg(&p.text_size_seg, 5) {
                    return h;
                }
                if p.lang_row.inset(-5.0, -1.0).contains(x, y) {
                    return HoverTarget::PopItem(10);
                }
                if p.tray_left_row.inset(-5.0, -2.0).contains(x, y) {
                    return HoverTarget::PopItem(20);
                }
                if p.min_close_row.inset(-5.0, -2.0).contains(x, y) {
                    return HoverTarget::PopItem(21);
                }
                if p.startup_row.inset(-5.0, -2.0).contains(x, y) {
                    return HoverTarget::PopItem(22);
                }
                if p.advanced_row.inset(-5.0, -1.0).contains(x, y) {
                    return HoverTarget::PopItem(23);
                }
                if p.support_row.inset(-5.0, -1.0).contains(x, y) {
                    return HoverTarget::PopItem(24);
                }
                return HoverTarget::PopCardBackground;
            }
            return HoverTarget::None;
        }
        PopoverView::Language => {
            let l = compute_popover_lang_layout(eff_w, eff_h, ts);
            if l.card.contains(x, y) {
                if l.back_row.contains(x, y) {
                    return HoverTarget::PopItem(30);
                }
                for (i, r) in l.lang_rows.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(31 + i as u8);
                    }
                }
                return HoverTarget::PopCardBackground;
            }
            return HoverTarget::None;
        }
        PopoverView::Advanced => {
            let a = compute_popover_adv_layout(eff_w, eff_h, ts);
            if a.card.contains(x, y) {
                if a.back_row.contains(x, y) {
                    return HoverTarget::PopItem(40);
                }
                if let Some(h) = hit_seg(&a.fps_seg, 50) {
                    return h;
                }
                if let Some(h) = hit_seg(&a.pipeline_seg, 60) {
                    return h;
                }
                if let Some(h) = hit_seg(&a.pacer_seg, 70) {
                    return h;
                }
                if snap.vrr_needs_enable() {
                    if a.vrr_enable_btn.contains(x, y) {
                        return HoverTarget::PopItem(80);
                    }
                    if a.vrr_gpu_btn.contains(x, y) {
                        return HoverTarget::PopItem(81);
                    }
                } else if a.vrr_gpu_full_btn.contains(x, y) {
                    return HoverTarget::PopItem(81);
                }
                if a.classic_cmd_row.inset(-5.0, -1.0).contains(x, y) {
                    return HoverTarget::PopItem(90);
                }
                return HoverTarget::PopCardBackground;
            }
            return HoverTarget::None;
        }
        PopoverView::Closed => {}
    }

    if ui.view == AppView::SupportPolicies {
        let sp = compute_support_policies_layout(eff_w, eff_h, ts, is_rtl);
        if sp.back_btn.contains(x, y) {
            return HoverTarget::SpBack;
        }
        if sp.copy_email_btn.contains(x, y) {
            return HoverTarget::SpCopyEmail;
        }
        if sp.email_btn.contains(x, y) {
            return HoverTarget::SpEmailSupport;
        }
        for (i, ql) in sp.quick_links.iter().enumerate() {
            if ql.contains(x, y) {
                return HoverTarget::SpQuickLink(i);
            }
        }
        if sp.open_full_page_btn.contains(x, y) {
            return HoverTarget::SpOpenFullPage;
        }
        for (i, tab) in sp.tabs.iter().enumerate() {
            if tab.contains(x, y) {
                return HoverTarget::SpTab(i);
            }
        }
        if ui.scroll_max.get() > 1.0 && sp.scrollbar_track.inset(-4.0, 0.0).contains(x, y) {
            return HoverTarget::SpScrollbar;
        }
        return HoverTarget::None;
    }

    let lay = compute_main_layout(eff_w, eff_h, layout_flags_for(snap));

    if lay.primary_cta.contains(x, y) {
        return HoverTarget::PrimaryCta;
    }
    if let Some(r) = lay.relaunch_btn {
        if r.contains(x, y) {
            return HoverTarget::RelaunchBtn;
        }
    }
    if let Some(r) = lay.key_unlock_btn {
        if r.contains(x, y) {
            return HoverTarget::KeyUnlock;
        }
    }
    if let Some(r) = lay.key_strip {
        if r.contains(x, y) {
            return HoverTarget::KeyInput;
        }
    }
    if let Some(r) = lay.banner_primary_btn {
        if r.contains(x, y) {
            return HoverTarget::BannerPrimary;
        }
    }
    if let Some(r) = lay.banner_secondary_btn {
        if r.contains(x, y) {
            return HoverTarget::BannerSecondary;
        }
    }
    for (idx, item) in lay.tiles.iter().enumerate() {
        if item.star_hit.contains(x, y) {
            return HoverTarget::Star(idx);
        }
        if item.tile.contains(x, y) {
            return HoverTarget::Tile(idx);
        }
    }
    if let Some(r) = lay.ota_pill {
        if r.contains(x, y) {
            return HoverTarget::OtaPill;
        }
    }
    if lay.policies_link.contains(x, y) {
        return HoverTarget::PoliciesLink;
    }
    if lay.lic_pill.contains(x, y) {
        return HoverTarget::LicPill;
    }
    HoverTarget::None
}

// =========================================================================
// Live Win32 Companion Window + Native Resizable Chrome + Tray + Toast
// =========================================================================

#[cfg(feature = "engine-ffi")]
pub mod live {
    use super::*;
    use crate::d2d::{
        HwndD2DSurface, apply_window_frame_chrome_ex, is_windows_11_or_newer, to_wide_null,
    };
    use crate::ffi::{EngineClient, ModConfigSnap, StartupOptionsJson, compute_safe_target_fps};
    use crate::layout::main_window_size;
    use crate::legal_docs::{
        SITE_BUY_URL, SITE_GITHUB_URL, SITE_HOME_URL, SITE_KOFI_URL, SITE_LICENSE_URL,
    };
    use crate::resources::IDI_CR1M_APP;
    use crate::text_input::InputAction;
    use crate::theme::{
        ThemeMode, detect_system_dark_mode, detect_system_taskbar_dark_mode, resolve_dark_mode,
    };
    use crate::toast::{ToastWindow, WM_CR1M_TOAST_CLICKED};
    use crate::tray::{TRAY_CLICK_DISAMBIG_MS, TrayController, TrayEvent};
    use crate::tray_menu::{TrayMenuAction, TrayMenuWindow, WM_CR1M_TRAY_MENU_ACTION};
    use std::rc::Rc;
    use windows::Win32::Foundation::{
        CloseHandle, GlobalFree, HANDLE, HWND, LPARAM, LRESULT, POINT, RECT, WPARAM,
    };
    use windows::Win32::Graphics::Gdi::{
        BeginPaint, EndPaint, GetMonitorInfoW, InvalidateRect, MONITOR_DEFAULTTONEAREST,
        MONITORINFO, MonitorFromWindow, PAINTSTRUCT, ScreenToClient,
    };
    use windows::Win32::System::DataExchange::{
        CloseClipboard, EmptyClipboard, OpenClipboard, SetClipboardData,
    };
    use windows::Win32::System::LibraryLoader::GetModuleHandleW;
    use windows::Win32::System::Memory::{GMEM_MOVEABLE, GlobalAlloc, GlobalLock, GlobalUnlock};
    use windows::Win32::UI::HiDpi::{GetDpiForWindow, GetSystemMetricsForDpi};
    use windows::Win32::UI::Input::KeyboardAndMouse::{
        ReleaseCapture, SetCapture, TME_LEAVE, TME_NONCLIENT, TRACKMOUSEEVENT, TrackMouseEvent,
        VK_DOWN, VK_END, VK_ESCAPE, VK_HOME, VK_NEXT, VK_PRIOR, VK_UP,
    };
    const WM_NCMOUSELEAVE_MSG: u32 = 0x02A2;
    const WM_MOUSELEAVE_MSG: u32 = 0x02A3;
    const WM_DISPLAYCHANGE_MSG: u32 = 0x007E;
    const CF_UNICODETEXT_FMT: u32 = 13;
    use windows::Win32::UI::Shell::ShellExecuteW;
    use windows::Win32::UI::WindowsAndMessaging::{
        BringWindowToTop, CREATESTRUCTW, ChangeWindowMessageFilterEx, CreateWindowExW,
        DefWindowProcW, DestroyIcon, DestroyWindow, GWLP_USERDATA, GetClientRect, GetWindowLongPtrW,
        GetWindowRect, HICON, HTBOTTOM, HTBOTTOMLEFT, HTBOTTOMRIGHT, HTCAPTION, HTCLIENT, HTLEFT,
        HTMAXBUTTON, HTRIGHT, HTTOP, HTTOPLEFT, HTTOPRIGHT, ICON_BIG, ICON_SMALL, IDC_ARROW,
        IDC_HAND, IDC_IBEAM, IMAGE_ICON, IsIconic, IsWindowVisible, IsZoomed, KillTimer,
        LR_DEFAULTCOLOR, LR_DEFAULTSIZE, LR_SHARED, LoadCursorW, LoadImageW, MINMAXINFO,
        MSGFLT_ALLOW, NCCALCSIZE_PARAMS, PostQuitMessage, RegisterClassExW, RegisterWindowMessageW,
        SIZE_MINIMIZED, SM_CXICON, SM_CXSMICON, SM_CYICON, SM_CYSMICON, SPI_GETWORKAREA, SW_HIDE,
        SW_MAXIMIZE, SW_MINIMIZE, SW_RESTORE, SW_SHOW, SW_SHOWNORMAL, SWP_NOACTIVATE,
        SWP_NOZORDER, SendMessageW, SetCursor, SetForegroundWindow, SetTimer, SetWindowLongPtrW,
        SetWindowPos, ShowWindow, SystemParametersInfoW, WM_CAPTURECHANGED, WM_CHAR, WM_CLOSE,
        WM_DESTROY, WM_DPICHANGED, WM_ENDSESSION, WM_ERASEBKGND, WM_EXITSIZEMOVE,
        WM_GETMINMAXINFO, WM_KEYDOWN, WM_KILLFOCUS, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_MOUSEMOVE,
        WM_MOUSEWHEEL, WM_NCCALCSIZE, WM_NCCREATE, WM_NCHITTEST, WM_NCLBUTTONDBLCLK,
        WM_NCLBUTTONDOWN, WM_NCLBUTTONUP, WM_NCMOUSEMOVE, WM_PAINT, WM_QUERYENDSESSION,
        WM_SETCURSOR, WM_SETICON, WM_SETTINGCHANGE, WM_SIZE, WM_TIMER, WNDCLASSEXW,
        WS_MAXIMIZEBOX, WS_MINIMIZEBOX, WS_POPUP, WS_SYSMENU, WS_THICKFRAME,
    };
    use windows::core::{Interface, PCWSTR, w};

    const TIMER_CARET_BLINK: usize = 101;
    const TIMER_TRAY_SINGLE_CLICK: usize = 102;
    const TIMER_COPIED_RESET: usize = 103;

    pub const WAKE_MSG_NAME: windows::core::PCWSTR = w!("CR1M_Pro_WakeExisting_v1");

    pub struct LiveAppState {
        pub hwnd: HWND,
        pub factories: Rc<D2DFactories>,
        pub surface: HwndD2DSurface,
        pub engine: Option<EngineClient>,
        pub snap: UiSnapshot,
        pub ui: MainRenderState,
        pub system_is_dark: bool,
        pub taskbar_is_dark: bool,
        pub palette: ThemePalette,
        pub dpi: u32,
        pub applied_chrome_key: (bool, u32, i32, i32, bool),
        pub applied_text_size: TextSize,
        pub restored_dip_w: f32,
        pub restored_dip_h: f32,
        pub dragging_scrollbar: bool,
        pub scrollbar_grab_offset: f32,
        pub pending_maximize_on_first_show: bool,
        pub startup_done: bool,
        pub nc_max_pressed: bool,
        pub tracking_nc_leave: bool,
        pub minimized_active_toast_shown: bool,
        pub tray: Option<TrayController>,
        pub tray_menu: Option<TrayMenuWindow>,
        pub toast: Option<ToastWindow>,
        pub task_bar_created_msg: u32,
        pub wake_existing_msg: u32,
        pub single_instance_mutex: Option<HANDLE>,
        pub last_toast_seq: u64,
        pub last_show_window_seq: u64,
        pub pending_prefs_seq: u64,
        pub pressed_target: HoverTarget,
        pub dismissed_popover_on_down: bool,
        pub force_quit: bool,
        pub relaunch_classic_on_exit: bool,
        pub tracking_leave: bool,
        pub big_icon: HICON,
        pub small_icon: HICON,
    }

    impl LiveAppState {
        pub fn apply_dpi_window_icons(&mut self) {
            let Ok(hinst) = (unsafe { GetModuleHandleW(None) }) else {
                return;
            };
            let dpi = self.dpi.max(96);
            unsafe {
                let big_cx = GetSystemMetricsForDpi(SM_CXICON, dpi).max(32);
                let big_cy = GetSystemMetricsForDpi(SM_CYICON, dpi).max(32);
                let sm_cx = GetSystemMetricsForDpi(SM_CXSMICON, dpi).max(16);
                let sm_cy = GetSystemMetricsForDpi(SM_CYSMICON, dpi).max(16);

                let new_big = LoadImageW(
                    Some(hinst.into()),
                    PCWSTR(IDI_CR1M_APP as usize as *const u16),
                    IMAGE_ICON,
                    big_cx,
                    big_cy,
                    LR_DEFAULTCOLOR,
                )
                .map(|h| HICON(h.0))
                .unwrap_or_default();

                let new_sm = LoadImageW(
                    Some(hinst.into()),
                    PCWSTR(IDI_CR1M_APP as usize as *const u16),
                    IMAGE_ICON,
                    sm_cx,
                    sm_cy,
                    LR_DEFAULTCOLOR,
                )
                .map(|h| HICON(h.0))
                .unwrap_or_default();

                if !new_big.is_invalid() {
                    let _ = SendMessageW(
                        self.hwnd,
                        WM_SETICON,
                        Some(WPARAM(ICON_BIG as usize)),
                        Some(LPARAM(new_big.0 as isize)),
                    );
                    if !self.big_icon.is_invalid() {
                        let _ = DestroyIcon(self.big_icon);
                    }
                    self.big_icon = new_big;
                }
                if !new_sm.is_invalid() {
                    let _ = SendMessageW(
                        self.hwnd,
                        WM_SETICON,
                        Some(WPARAM(ICON_SMALL as usize)),
                        Some(LPARAM(new_sm.0 as isize)),
                    );
                    if !self.small_icon.is_invalid() {
                        let _ = DestroyIcon(self.small_icon);
                    }
                    self.small_icon = new_sm;
                }
            }
        }

        pub fn release_window_icons(&mut self) {
            unsafe {
                if !self.big_icon.is_invalid() {
                    let _ = DestroyIcon(self.big_icon);
                    self.big_icon = HICON::default();
                }
                if !self.small_icon.is_invalid() {
                    let _ = DestroyIcon(self.small_icon);
                    self.small_icon = HICON::default();
                }
            }
        }

        pub fn current_text_size(&self) -> TextSize {
            TextSize::from_config(&self.snap.cfg.text_size)
        }

        pub fn invalidate_if_visible(&self) {
            unsafe {
                if IsWindowVisible(self.hwnd).as_bool() {
                    let _ = InvalidateRect(Some(self.hwnd), None, false);
                }
            }
        }

        pub fn refresh_palette_and_size(&mut self) {
            let mode = ThemeMode::from_config(&self.snap.cfg.theme);
            let is_dark = resolve_dark_mode(mode, self.system_is_dark);
            self.palette = ThemePalette::for_dark(is_dark);

            let ts = self.current_text_size();
            let (min_w, min_h) = main_window_size(ts);

            if ts != self.applied_text_size {
                self.applied_text_size = ts;
                if !self.ui.is_maximized {
                    let mut target_w = self.ui.win_w.max(min_w);
                    let mut target_h = self.ui.win_h.max(min_h);
                    let hmon = unsafe { MonitorFromWindow(self.hwnd, MONITOR_DEFAULTTONEAREST) };
                    let mut mi = MONITORINFO {
                        cbSize: std::mem::size_of::<MONITORINFO>() as u32,
                        ..Default::default()
                    };
                    let has_mon = unsafe { GetMonitorInfoW(hmon, &mut mi).as_bool() };
                    if has_mon {
                        let wa_w_dip = ((mi.rcWork.right - mi.rcWork.left) as f32 * 96.0
                            / self.dpi.max(96) as f32)
                            .max(min_w);
                        let wa_h_dip = ((mi.rcWork.bottom - mi.rcWork.top) as f32 * 96.0
                            / self.dpi.max(96) as f32)
                            .max(min_h);
                        target_w = target_w.min(wa_w_dip);
                        target_h = target_h.min(wa_h_dip);
                    }
                    if (target_w - self.ui.win_w).abs() > 0.5
                        || (target_h - self.ui.win_h).abs() > 0.5
                    {
                        self.ui.win_w = target_w;
                        self.ui.win_h = target_h;
                        self.restored_dip_w = target_w;
                        self.restored_dip_h = target_h;
                        let w_px = ((target_w * self.dpi as f32) / 96.0).round() as i32;
                        let h_px = ((target_h * self.dpi as f32) / 96.0).round() as i32;
                        let mut cur_rc = RECT::default();
                        unsafe {
                            if GetWindowRect(self.hwnd, &mut cur_rc).is_ok() {
                                let cx = (cur_rc.left + cur_rc.right) / 2;
                                let cy = (cur_rc.top + cur_rc.bottom) / 2;
                                let mut nx = cx - w_px / 2;
                                let mut ny = cy - h_px / 2;
                                if has_mon {
                                    let max_x = (mi.rcWork.right - w_px).max(mi.rcWork.left);
                                    let max_y = (mi.rcWork.bottom - h_px).max(mi.rcWork.top);
                                    nx = nx.clamp(mi.rcWork.left, max_x);
                                    ny = ny.clamp(mi.rcWork.top, max_y);
                                }
                                let _ = SetWindowPos(
                                    self.hwnd,
                                    None,
                                    nx,
                                    ny,
                                    w_px,
                                    h_px,
                                    SWP_NOZORDER | SWP_NOACTIVATE,
                                );
                            }
                        }
                        self.surface.resize(
                            &self.factories,
                            self.hwnd,
                            w_px as u32,
                            h_px as u32,
                            self.dpi,
                        );
                    }
                }
            }

            let mut rc = RECT::default();
            unsafe {
                let _ = GetClientRect(self.hwnd, &mut rc);
            }
            let w_px = (rc.right - rc.left).max(1);
            let h_px = (rc.bottom - rc.top).max(1);
            let is_max = unsafe { IsZoomed(self.hwnd).as_bool() };
            self.ui.is_maximized = is_max;

            let (key_w, key_h) = if is_windows_11_or_newer() {
                (0, 0)
            } else {
                (w_px, h_px)
            };
            let key = (self.palette.is_dark, self.dpi, key_w, key_h, is_max);
            if key != self.applied_chrome_key {
                self.applied_chrome_key = key;
                apply_window_frame_chrome_ex(
                    self.hwnd,
                    self.palette.is_dark,
                    self.palette.dwm_border_colorref,
                    w_px,
                    h_px,
                    self.dpi,
                    is_max,
                );
            }
        }

        pub fn persist_window_geometry(&mut self) {
            let save_w = self.restored_dip_w.round() as i32;
            let save_h = self.restored_dip_h.round() as i32;
            let save_max = self.ui.is_maximized;
            if self.snap.cfg.window_width != save_w
                || self.snap.cfg.window_height != save_h
                || self.snap.cfg.window_maximized != save_max
            {
                self.update_cfg(|c| {
                    c.window_width = save_w;
                    c.window_height = save_h;
                    c.window_maximized = save_max;
                });
            }
        }

        pub fn toggle_maximize(&mut self) {
            unsafe {
                if IsZoomed(self.hwnd).as_bool() {
                    let _ = ShowWindow(self.hwnd, SW_RESTORE);
                } else {
                    let _ = ShowWindow(self.hwnd, SW_MAXIMIZE);
                }
            }
            self.ui.is_maximized = unsafe { IsZoomed(self.hwnd).as_bool() };
            self.persist_window_geometry();
            self.invalidate_if_visible();
        }

        pub fn update_tray_icon_and_tip(&mut self) {
            let s = strings(UiLang::from_str(&self.snap.lang));
            let tip = if self.snap.is_active() {
                format!(
                    "CR1M Pro \u{00B7} {} \u{00B7} {} FPS",
                    s.game_optimized, self.snap.target_fps
                )
            } else if let Some(pref) = self.snap.effective_preferred_store() {
                format!("CR1M Pro \u{00B7} {}", store_pretty(pref))
            } else {
                "CR1M Pro".to_string()
            };
            if let Some(ref mut tray) = self.tray {
                tray.update(self.snap.is_active(), self.taskbar_is_dark, &tip);
            }
        }

        pub fn release_mutex_and_tray(&mut self) {
            if let Some(ref mut t) = self.tray {
                t.remove();
            }
            if let Some(h) = self.single_instance_mutex.take() {
                unsafe {
                    let _ = CloseHandle(h);
                }
            }
        }

        pub fn sync_snapshot_from_engine(&mut self) {
            let Some(ref eng) = self.engine else {
                return;
            };
            let mut fresh = eng.snapshot();
            // Prevent rapid toggle clicks from snapping back visually while earlier worker updates are in flight
            if fresh.applied_prefs_seq < self.pending_prefs_seq {
                let pending_cfg = self.snap.cfg.clone();
                let pending_lang = self.snap.lang.clone();
                fresh.cfg = pending_cfg;
                if fresh.cfg.language != "AUTO" {
                    fresh.lang = pending_lang;
                }
                fresh.target_fps = compute_safe_target_fps(&fresh.cfg, fresh.monitor_hz);
            }
            let was_licensed = self.snap.is_licensed();
            self.snap = fresh;
            if !was_licensed && self.snap.is_licensed() {
                self.ui.key_input.text.clear();
                self.ui.key_input.caret = 0;
                self.ui.key_input.sel_anchor = 0;
                self.set_key_input_focus(false);
            }
            self.refresh_palette_and_size();
            self.update_tray_icon_and_tip();

            if self.snap.latest_toast.seq > self.last_toast_seq
                && !self.snap.latest_toast.title.is_empty()
            {
                self.last_toast_seq = self.snap.latest_toast.seq;
                let ts = self.current_text_size();
                let lang = UiLang::from_str(&self.snap.lang);
                if let Some(ref mut toast) = self.toast {
                    toast.show(
                        &self.snap.latest_toast.title,
                        &self.snap.latest_toast.subtitle,
                        self.snap.latest_toast.open_window_on_click,
                        self.palette,
                        ts,
                        lang,
                    );
                }
            }

            if self.snap.show_window_seq > self.last_show_window_seq {
                self.last_show_window_seq = self.snap.show_window_seq;
                self.show_and_focus();
            }

            self.invalidate_if_visible();
        }

        pub fn show_and_focus(&mut self) {
            if let Some(ref eng) = self.engine {
                eng.set_window_visible(true);
            }
            unsafe {
                if self.pending_maximize_on_first_show || self.ui.is_maximized {
                    self.pending_maximize_on_first_show = false;
                    let _ = ShowWindow(self.hwnd, SW_MAXIMIZE);
                } else if IsIconic(self.hwnd).as_bool() {
                    let _ = ShowWindow(self.hwnd, SW_RESTORE);
                } else {
                    let _ = ShowWindow(self.hwnd, SW_SHOW);
                }
                let _ = BringWindowToTop(self.hwnd);
                let _ = SetForegroundWindow(self.hwnd);
                let _ = InvalidateRect(Some(self.hwnd), None, false);
            }
        }

        pub fn hide_to_tray(&mut self, notify_active_if_needed: bool) {
            self.ui.popover = PopoverView::Closed;
            self.set_key_input_focus(false);
            unsafe {
                let _ = ShowWindow(self.hwnd, SW_HIDE);
            }
            self.surface.discard();
            if let Some(ref eng) = self.engine {
                eng.set_window_visible(false);
            }
            let should_explain_active_stay = self.snap.is_active()
                && (!self.minimized_active_toast_shown || !self.snap.cfg.minimize_on_close);
            if notify_active_if_needed && should_explain_active_stay {
                self.minimized_active_toast_shown = true;
                let lang = UiLang::from_str(&self.snap.lang);
                let s = strings(lang);
                let ts = self.current_text_size();
                let fps_display = if self.snap.target_fps > 0 {
                    self.snap.target_fps
                } else {
                    225
                };
                let sub = s
                    .toast_minimized_active_sub
                    .replace("{fps}", &fps_display.to_string());
                if let Some(ref mut toast) = self.toast {
                    toast.show(
                        s.toast_minimized_active_title,
                        &sub,
                        true,
                        self.palette,
                        ts,
                        lang,
                    );
                }
            }
        }

        pub fn set_key_input_focus(&mut self, focus: bool) {
            if self.ui.key_input.focused == focus {
                return;
            }
            self.ui.key_input.set_focus(focus);
            unsafe {
                if focus {
                    let _ = SetTimer(Some(self.hwnd), TIMER_CARET_BLINK, 530, None);
                } else {
                    let _ = KillTimer(Some(self.hwnd), TIMER_CARET_BLINK);
                }
            }
            self.invalidate_if_visible();
        }

        pub fn update_cfg<F: FnOnce(&mut ModConfigSnap)>(&mut self, mutate: F) {
            let mut cfg = self.snap.cfg.clone();
            mutate(&mut cfg);
            self.pending_prefs_seq = self.pending_prefs_seq.wrapping_add(1);
            self.snap.cfg = cfg.clone();
            self.snap.target_fps = compute_safe_target_fps(&cfg, self.snap.monitor_hz);
            if cfg.language != "AUTO" {
                self.snap.lang = cfg.language.clone();
            }
            self.refresh_palette_and_size();
            self.update_tray_icon_and_tip();
            if let Some(ref eng) = self.engine {
                eng.update_prefs_with_seq(&cfg, self.pending_prefs_seq);
            }
            self.invalidate_if_visible();
        }

        pub fn open_support_policies(&mut self, tab: PolicyTab) {
            self.ui.popover = PopoverView::Closed;
            self.ui.view = AppView::SupportPolicies;
            self.ui.policy_tab = tab;
            self.ui.scroll_y.set(0.0);
            self.set_key_input_focus(false);
            self.invalidate_if_visible();
        }

        pub fn scroll_to_pointer_y(&mut self, y_dip: f32) {
            let ts = self.current_text_size();
            let is_rtl = UiLang::from_str(&self.snap.lang).is_rtl();
            let sp = compute_support_policies_layout(self.ui.win_w, self.ui.win_h, ts, is_rtl);
            let max_s = self.ui.scroll_max.get();
            if max_s <= 1.0 || sp.scrollbar_track.h <= 1.0 {
                return;
            }
            let thumb_h = self.ui.scroll_thumb.get().h;
            let travel = (sp.scrollbar_track.h - thumb_h).max(1.0);
            let grab = if thumb_h > 0.0 {
                self.scrollbar_grab_offset
            } else {
                0.0
            };
            let ratio = ((y_dip - sp.scrollbar_track.y - grab) / travel).clamp(0.0, 1.0);
            self.ui.scroll_y.set(ratio * max_s);
            self.invalidate_if_visible();
        }

        pub fn should_hide_on_close(&self) -> bool {
            self.snap.cfg.minimize_on_close
                || self.snap.is_active()
                || self.snap.is_busy_launching()
                || self.snap.phase == "Updating"
        }

        pub fn handle_click(&mut self, x: f32, y: f32) {
            let target = hit_test_main(x, y, &self.snap, &self.ui);

            if target == HoverTarget::PopCardBackground {
                return;
            }

            if self.ui.popover != PopoverView::Closed
                && !matches!(
                    target,
                    HoverTarget::PopItem(_)
                        | HoverTarget::PopCardBackground
                        | HoverTarget::Gear
                        | HoverTarget::Close
                        | HoverTarget::Minimize
                        | HoverTarget::Maximize
                )
            {
                self.ui.popover = PopoverView::Closed;
                self.invalidate_if_visible();
                return;
            }

            if !matches!(target, HoverTarget::KeyInput | HoverTarget::KeyUnlock) {
                self.set_key_input_focus(false);
            }

            match target {
                HoverTarget::Gear => {
                    self.ui.popover = match self.ui.popover {
                        PopoverView::Closed => PopoverView::Main,
                        _ => PopoverView::Closed,
                    };
                    self.invalidate_if_visible();
                }
                HoverTarget::Minimize => unsafe {
                    let _ = ShowWindow(self.hwnd, SW_MINIMIZE);
                },
                HoverTarget::Maximize => {
                    self.toggle_maximize();
                }
                HoverTarget::Close => {
                    if self.should_hide_on_close() {
                        self.hide_to_tray(true);
                    } else {
                        self.force_quit = true;
                        unsafe {
                            let _ = DestroyWindow(self.hwnd);
                        }
                    }
                }
                HoverTarget::PoliciesLink => {
                    self.open_support_policies(PolicyTab::Terms);
                }
                HoverTarget::SpBack => {
                    self.ui.view = AppView::Home;
                    self.ui.scroll_y.set(0.0);
                    self.invalidate_if_visible();
                }
                HoverTarget::SpCopyEmail => {
                    if copy_text_to_clipboard(self.hwnd, SUPPORT_EMAIL) {
                        self.ui.copied_feedback = true;
                        unsafe {
                            let _ = SetTimer(Some(self.hwnd), TIMER_COPIED_RESET, 2000, None);
                        }
                        self.invalidate_if_visible();
                    }
                }
                HoverTarget::SpEmailSupport => {
                    open_url(&format!("mailto:{}?subject=CR1M%20Pro%20Support", SUPPORT_EMAIL));
                }
                HoverTarget::SpQuickLink(idx) => {
                    let url = match idx {
                        0 => SITE_HOME_URL,
                        1 => SITE_LICENSE_URL,
                        2 => SITE_GITHUB_URL,
                        3 => SITE_KOFI_URL,
                        _ => SITE_HOME_URL,
                    };
                    open_url(url);
                }
                HoverTarget::SpOpenFullPage => {
                    open_url(self.ui.policy_tab.canonical_url());
                }
                HoverTarget::SpTab(idx) => {
                    self.ui.policy_tab = PolicyTab::from_index(idx);
                    self.ui.scroll_y.set(0.0);
                    self.invalidate_if_visible();
                }
                HoverTarget::SpScrollbar => {
                    let thumb = self.ui.scroll_thumb.get();
                    self.scrollbar_grab_offset = thumb.h * 0.5;
                    self.scroll_to_pointer_y(y);
                }
                HoverTarget::PrimaryCta => {
                    if let Some(ref eng) = self.engine {
                        if self.snap.is_busy_launching() {
                            eng.cancel_launch();
                        } else if self.snap.is_paid_blocked() {
                            eng.refresh();
                        } else if self.snap.auth_state == "UpdateRequired" && self.snap.ota_ready {
                            eng.install_ota();
                        } else if self.snap.is_licensed() || self.snap.is_trial_available() {
                            if !self.snap.is_active() {
                                eng.activate_preferred(false);
                            }
                        } else if self.snap.auth_state == "TrialExpired"
                            || self.snap.auth_state == "LicenseRevoked"
                        {
                            open_url(SITE_BUY_URL);
                        }
                    }
                }
                HoverTarget::RelaunchBtn => {
                    if let Some(ref eng) = self.engine {
                        if !self.snap.active_client.is_empty() {
                            eng.launch_client(&self.snap.active_client, true);
                        }
                    }
                }
                HoverTarget::KeyInput => {
                    self.set_key_input_focus(true);
                }
                HoverTarget::KeyUnlock => {
                    let raw = self.ui.key_input.text.trim().to_string();
                    if !raw.is_empty() && !self.snap.key_activation_busy {
                        if let Some(ref eng) = self.engine {
                            eng.submit_license_key(&raw, false);
                        }
                    } else {
                        self.set_key_input_focus(true);
                    }
                }
                HoverTarget::BannerPrimary => {
                    if let Some(ref eng) = self.engine {
                        match self.snap.banner_kind.as_str() {
                            "SpooferConfirm" => {
                                let k = self.snap.pending_spoofer_key.clone();
                                if !k.is_empty() {
                                    eng.submit_license_key(&k, true);
                                }
                            }
                            "RelaunchTip" => {
                                if !self.snap.active_client.is_empty() {
                                    eng.launch_client(&self.snap.active_client, true);
                                }
                            }
                            "VrrFixPrompt" => eng.apply_vrr_fix(),
                            "OtaConfirm" => eng.install_ota(),
                            "ClassicCmdConfirm" => eng.relaunch_classic_cmd(),
                            _ => eng.dismiss_banner(),
                        }
                    }
                }
                HoverTarget::BannerSecondary => {
                    if self.snap.banner_kind == "LicenseKeyInfo" {
                        self.snap.banner_kind = "None".to_string();
                        self.snap.banner_text.clear();
                        self.invalidate_if_visible();
                    } else if let Some(ref eng) = self.engine {
                        if self.snap.banner_kind == "VrrFixPrompt" && self.snap.vrr_manual_app_hint
                        {
                            eng.open_gpu_app();
                        } else {
                            eng.dismiss_banner();
                        }
                    }
                }
                HoverTarget::Star(idx) => {
                    let stores = ["MSSTORE", "STEAM", "WGC"];
                    if let Some(&store) = stores.get(idx) {
                        if self.snap.clients.is_installed(store) {
                            if let Some(ref eng) = self.engine {
                                eng.set_preferred_client(store);
                            }
                        }
                    }
                }
                HoverTarget::Tile(idx) => {
                    let stores = ["MSSTORE", "STEAM", "WGC"];
                    if let Some(&store) = stores.get(idx) {
                        if self.snap.clients.is_installed(store) {
                            if let Some(ref eng) = self.engine {
                                eng.launch_client(store, false);
                            }
                        }
                    }
                }
                HoverTarget::OtaPill => {
                    if let Some(ref eng) = self.engine {
                        eng.install_ota();
                    }
                }
                HoverTarget::LicPill => {
                    if self.snap.is_licensed() {
                        if self.snap.banner_kind == "LicenseKeyInfo" {
                            self.snap.banner_kind = "None".to_string();
                            self.snap.banner_text.clear();
                            self.invalidate_if_visible();
                        } else if !self.snap.masked_key.is_empty() {
                            self.snap.banner_kind = "LicenseKeyInfo".to_string();
                            self.snap.banner_text = format!("Key: {}", self.snap.masked_key);
                            self.invalidate_if_visible();
                        }
                    } else if self.snap.is_paid_blocked() {
                        self.open_support_policies(PolicyTab::Terms);
                    } else {
                        open_url(SITE_BUY_URL);
                    }
                }
                HoverTarget::PopItem(id) => match id {
                    0 => self.update_cfg(|c| c.theme = "AUTO".to_string()),
                    1 => self.update_cfg(|c| c.theme = "DARK".to_string()),
                    2 => self.update_cfg(|c| c.theme = "LIGHT".to_string()),
                    5 => self.update_cfg(|c| c.text_size = "COMPACT".to_string()),
                    6 => self.update_cfg(|c| c.text_size = "NORMAL".to_string()),
                    7 => self.update_cfg(|c| c.text_size = "LARGE".to_string()),
                    10 => {
                        self.ui.popover = PopoverView::Language;
                        self.invalidate_if_visible();
                    }
                    20 => self.update_cfg(|c| {
                        c.tray_left_click = if c.tray_left_click == "OPEN" {
                            "LAUNCH".to_string()
                        } else {
                            "OPEN".to_string()
                        };
                    }),
                    21 => self.update_cfg(|c| c.minimize_on_close = !c.minimize_on_close),
                    22 => self.update_cfg(|c| c.start_with_windows = !c.start_with_windows),
                    23 => {
                        self.ui.popover = PopoverView::Advanced;
                        self.invalidate_if_visible();
                    }
                    24 => {
                        self.open_support_policies(PolicyTab::Terms);
                    }
                    30 => {
                        self.ui.popover = PopoverView::Main;
                        self.invalidate_if_visible();
                    }
                    31 => self.update_cfg(|c| c.language = "AUTO".to_string()),
                    32 => self.update_cfg(|c| c.language = "EN".to_string()),
                    33 => self.update_cfg(|c| c.language = "RU".to_string()),
                    34 => self.update_cfg(|c| c.language = "FR".to_string()),
                    35 => self.update_cfg(|c| c.language = "TR".to_string()),
                    36 => self.update_cfg(|c| c.language = "AR".to_string()),
                    37 => self.update_cfg(|c| c.language = "PL".to_string()),
                    40 => {
                        self.ui.popover = PopoverView::Main;
                        self.invalidate_if_visible();
                    }
                    50 => self.update_cfg(|c| c.target_fps_override = 0),
                    51 => self.update_cfg(|c| c.target_fps_override = 120),
                    52 => self.update_cfg(|c| c.target_fps_override = 144),
                    53 => self.update_cfg(|c| c.target_fps_override = 154),
                    54 => self.update_cfg(|c| c.target_fps_override = 225),
                    60 => self.update_cfg(|c| c.display_pipeline = "AUTO".to_string()),
                    61 => self.update_cfg(|c| c.display_pipeline = "OS_UPGRADE".to_string()),
                    62 => self.update_cfg(|c| c.display_pipeline = "FLIP".to_string()),
                    70 => self.update_cfg(|c| c.pacer_mode = "AUTO".to_string()),
                    71 => self.update_cfg(|c| c.pacer_mode = "HYBRID".to_string()),
                    72 => self.update_cfg(|c| c.pacer_mode = "SPIN".to_string()),
                    80 => {
                        if let Some(ref eng) = self.engine {
                            eng.apply_vrr_fix();
                        }
                    }
                    81 => {
                        if let Some(ref eng) = self.engine {
                            eng.open_gpu_app();
                        }
                    }
                    90 => {
                        let turning_on = !self.snap.cfg.classic_console_mode;
                        self.update_cfg(|c| c.classic_console_mode = !c.classic_console_mode);
                        if turning_on {
                            self.ui.popover = PopoverView::Closed;
                        }
                    }
                    _ => {}
                },
                HoverTarget::None | HoverTarget::PopCardBackground => {}
            }
        }

        pub fn handle_tray_action(&mut self, action: TrayMenuAction) {
            match action {
                TrayMenuAction::ActivatePreferred => {
                    if let Some(ref eng) = self.engine {
                        eng.activate_preferred(true);
                    }
                }
                TrayMenuAction::LaunchClient(store) => {
                    if let Some(ref eng) = self.engine {
                        eng.launch_client(&store, false);
                    }
                }
                TrayMenuAction::OpenWindow => self.show_and_focus(),
                TrayMenuAction::RelaunchClean => {
                    if let Some(ref eng) = self.engine {
                        if !self.snap.active_client.is_empty() {
                            eng.launch_client(&self.snap.active_client, true);
                        }
                    }
                }
                TrayMenuAction::CheckUpdates => {
                    if let Some(ref eng) = self.engine {
                        eng.check_updates();
                    }
                }
                TrayMenuAction::InstallUpdate => {
                    if let Some(ref eng) = self.engine {
                        eng.install_ota();
                    }
                }
                TrayMenuAction::Quit => {
                    self.force_quit = true;
                    unsafe {
                        let _ = DestroyWindow(self.hwnd);
                    }
                }
            }
        }
    }

    pub fn copy_text_to_clipboard(hwnd: HWND, text: &str) -> bool {
        let wide = to_wide_null(text);
        let bytes = wide.len() * std::mem::size_of::<u16>();
        unsafe {
            let mut opened = false;
            for attempt in 0..3 {
                if OpenClipboard(Some(hwnd)).is_ok() {
                    opened = true;
                    break;
                }
                if attempt < 2 {
                    std::thread::sleep(std::time::Duration::from_millis(5));
                }
            }
            if !opened {
                return false;
            }
            let mut ok = false;
            if EmptyClipboard().is_ok() {
                if let Ok(hmem) = GlobalAlloc(GMEM_MOVEABLE, bytes) {
                    let ptr = GlobalLock(hmem) as *mut u16;
                    if !ptr.is_null() {
                        std::ptr::copy_nonoverlapping(wide.as_ptr(), ptr, wide.len());
                        let _ = GlobalUnlock(hmem);
                        if SetClipboardData(CF_UNICODETEXT_FMT, Some(HANDLE(hmem.0))).is_ok() {
                            ok = true;
                        } else {
                            let _ = GlobalFree(Some(hmem));
                        }
                    } else {
                        let _ = GlobalFree(Some(hmem));
                    }
                }
            }
            let _ = CloseClipboard();
            ok
        }
    }

    pub fn open_url(url: &str) {
        let wurl = to_wide_null(url);
        unsafe {
            let _ = ShellExecuteW(
                None,
                w!("open"),
                PCWSTR(wurl.as_ptr()),
                None,
                None,
                SW_SHOWNORMAL,
            );
        }
    }

    pub fn run_gui_app(
        opts: StartupOptionsJson,
        single_instance_mutex: HANDLE,
    ) -> (i32, bool) {
        let Ok(factories) = D2DFactories::new().map(Rc::new) else {
            return (1, false);
        };
        let Ok(hinst) = (unsafe { GetModuleHandleW(None) }) else {
            return (1, false);
        };

        let app_icon = unsafe {
            LoadImageW(
                Some(hinst.into()),
                PCWSTR(IDI_CR1M_APP as usize as *const u16),
                IMAGE_ICON,
                0,
                0,
                LR_DEFAULTSIZE | LR_SHARED,
            )
            .map(|h| HICON(h.0))
            .unwrap_or_default()
        };

        let cls = w!("CR1M_Pro_MainWindow_v1");
        let wc = WNDCLASSEXW {
            cbSize: std::mem::size_of::<WNDCLASSEXW>() as u32,
            lpfnWndProc: Some(main_wnd_proc),
            hInstance: hinst.into(),
            hIcon: app_icon,
            hIconSm: app_icon,
            hCursor: unsafe { LoadCursorW(None, IDC_ARROW).unwrap_or_default() },
            lpszClassName: cls,
            ..Default::default()
        };
        unsafe {
            let _ = RegisterClassExW(&wc);
        }

        let taskbar_msg = unsafe { RegisterWindowMessageW(w!("TaskbarCreated")) };
        let wake_msg = unsafe { RegisterWindowMessageW(WAKE_MSG_NAME) };
        let sys_dark = detect_system_dark_mode();
        let tb_dark = detect_system_taskbar_dark_mode();
        let (init_w, init_h) = main_window_size(TextSize::Normal);

        let state = Box::into_raw(Box::new(LiveAppState {
            hwnd: HWND::default(),
            factories: Rc::clone(&factories),
            surface: HwndD2DSurface::new(),
            engine: None,
            snap: UiSnapshot::default(),
            ui: MainRenderState::default(),
            system_is_dark: sys_dark,
            taskbar_is_dark: tb_dark,
            palette: ThemePalette::for_dark(sys_dark),
            dpi: 96,
            applied_chrome_key: (false, 0, 0, 0, false),
            applied_text_size: TextSize::Normal,
            restored_dip_w: init_w,
            restored_dip_h: init_h,
            dragging_scrollbar: false,
            scrollbar_grab_offset: 0.0,
            pending_maximize_on_first_show: false,
            startup_done: false,
            nc_max_pressed: false,
            tracking_nc_leave: false,
            minimized_active_toast_shown: false,
            tray: None,
            tray_menu: None,
            toast: None,
            task_bar_created_msg: taskbar_msg,
            wake_existing_msg: wake_msg,
            single_instance_mutex: Some(single_instance_mutex),
            last_toast_seq: 0,
            last_show_window_seq: 0,
            pending_prefs_seq: 0,
            pressed_target: HoverTarget::None,
            dismissed_popover_on_down: false,
            force_quit: false,
            relaunch_classic_on_exit: false,
            tracking_leave: false,
            big_icon: HICON::default(),
            small_icon: HICON::default(),
        }));

        let mut wa = RECT {
            left: 0,
            top: 0,
            right: 1920,
            bottom: 1040,
        };
        unsafe {
            let _ = SystemParametersInfoW(
                SPI_GETWORKAREA,
                0,
                Some(&mut wa as *mut RECT as *mut core::ffi::c_void),
                Default::default(),
            );
        }

        let hwnd = match unsafe {
            CreateWindowExW(
                Default::default(),
                cls,
                w!("CR1M Pro"),
                WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU,
                wa.left + 100,
                wa.top + 100,
                init_w as i32,
                init_h as i32,
                None,
                None,
                Some(hinst.into()),
                Some(state as *const core::ffi::c_void),
            )
        } {
            Ok(h) => h,
            Err(_) => {
                unsafe { drop(Box::from_raw(state)) };
                return (1, false);
            }
        };

        let relaunch_cmd: bool;
        unsafe {
            let st = &mut *state;
            st.hwnd = hwnd;
            st.dpi = GetDpiForWindow(hwnd).max(96);
            st.apply_dpi_window_icons();

            if taskbar_msg != 0 {
                let _ = ChangeWindowMessageFilterEx(hwnd, taskbar_msg, MSGFLT_ALLOW, None);
            }
            if wake_msg != 0 {
                let _ = ChangeWindowMessageFilterEx(hwnd, wake_msg, MSGFLT_ALLOW, None);
            }

            let mut tray = TrayController::new(hwnd, WM_CR1M_TRAY_CALLBACK, st.dpi);
            tray.add(false, st.taskbar_is_dark, "CR1M Pro");
            st.tray = Some(tray);
            st.tray_menu = TrayMenuWindow::create(hwnd, Rc::clone(&factories));
            st.toast = ToastWindow::create(hwnd, Rc::clone(&factories));

            st.engine = EngineClient::create(
                hwnd.0,
                WM_CR1M_STATE_UPDATED,
                WM_CR1M_OTA_EXIT,
                WM_CR1M_RELAUNCH_CMD,
                &opts,
            );

            // Seed initial snapshot & restore user's saved window geometry (clamped to current work area)
            st.snap = st
                .engine
                .as_ref()
                .map(|e| e.snapshot())
                .unwrap_or_default();
            let ts = st.current_text_size();
            st.applied_text_size = ts;
            let (min_w, min_h) = main_window_size(ts);
            let wa_w_dip = ((wa.right - wa.left) as f32 * 96.0 / st.dpi as f32).max(min_w);
            let wa_h_dip = ((wa.bottom - wa.top) as f32 * 96.0 / st.dpi as f32).max(min_h);

            let saved_w = if st.snap.cfg.window_width > 0 {
                (st.snap.cfg.window_width as f32).clamp(min_w, wa_w_dip)
            } else {
                min_w
            };
            let saved_h = if st.snap.cfg.window_height > 0 {
                (st.snap.cfg.window_height as f32).clamp(min_h, wa_h_dip)
            } else {
                min_h
            };
            st.ui.win_w = saved_w;
            st.ui.win_h = saved_h;
            st.restored_dip_w = saved_w;
            st.restored_dip_h = saved_h;

            let w_px = ((saved_w * st.dpi as f32) / 96.0).round() as i32;
            let h_px = ((saved_h * st.dpi as f32) / 96.0).round() as i32;
            let cx = wa.left + ((wa.right - wa.left) - w_px) / 2;
            let cy = wa.top + ((wa.bottom - wa.top) - h_px) / 2;
            let _ = SetWindowPos(hwnd, None, cx, cy, w_px, h_px, SWP_NOZORDER | SWP_NOACTIVATE);
            st.refresh_palette_and_size();
            st.update_tray_icon_and_tip();

            if opts.start_minimized {
                st.pending_maximize_on_first_show = st.snap.cfg.window_maximized;
                st.startup_done = true;
            } else {
                if st.snap.cfg.window_maximized {
                    let _ = ShowWindow(hwnd, SW_MAXIMIZE);
                } else {
                    let _ = ShowWindow(hwnd, SW_SHOW);
                }
                st.startup_done = true;
                let _ = SetForegroundWindow(hwnd);
            }

            let mut msg = windows::Win32::UI::WindowsAndMessaging::MSG::default();
            while windows::Win32::UI::WindowsAndMessaging::GetMessageW(&mut msg, None, 0, 0)
                .as_bool()
            {
                let _ = windows::Win32::UI::WindowsAndMessaging::TranslateMessage(&msg);
                let _ = windows::Win32::UI::WindowsAndMessaging::DispatchMessageW(&msg);
            }

            st.engine = None;
            st.tray_menu = None;
            st.toast = None;
            st.release_mutex_and_tray();
            st.release_window_icons();
            relaunch_cmd = st.relaunch_classic_on_exit;
            drop(Box::from_raw(state));
        }

        (0, relaunch_cmd)
    }

    unsafe extern "system" fn main_wnd_proc(
        hwnd: HWND,
        msg: u32,
        wparam: WPARAM,
        lparam: LPARAM,
    ) -> LRESULT {
        if msg == WM_NCCREATE {
            let cs = unsafe { &*(lparam.0 as *const CREATESTRUCTW) };
            unsafe { SetWindowLongPtrW(hwnd, GWLP_USERDATA, cs.lpCreateParams as isize) };
            return unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) };
        }
        let ptr = unsafe { GetWindowLongPtrW(hwnd, GWLP_USERDATA) as *mut LiveAppState };
        if ptr.is_null() {
            return unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) };
        }
        let st = unsafe { &mut *ptr };

        if msg != 0 && msg == st.task_bar_created_msg {
            st.taskbar_is_dark = detect_system_taskbar_dark_mode();
            if let Some(ref mut tray) = st.tray {
                tray.recreate(st.taskbar_is_dark);
            }
            return LRESULT(0);
        }
        if msg != 0 && msg == st.wake_existing_msg {
            st.show_and_focus();
            if wparam.0 == 1 {
                if let Some(ref eng) = st.engine {
                    eng.activate_preferred(true);
                }
            }
            return LRESULT(0);
        }

        match msg {
            WM_ERASEBKGND => LRESULT(1),
            WM_NCCALCSIZE => {
                if wparam.0 != 0 {
                    let params = unsafe { &mut *(lparam.0 as *mut NCCALCSIZE_PARAMS) };
                    if unsafe { IsZoomed(hwnd).as_bool() } {
                        let hmon = unsafe { MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) };
                        let mut mi = MONITORINFO {
                            cbSize: std::mem::size_of::<MONITORINFO>() as u32,
                            ..Default::default()
                        };
                        if unsafe { GetMonitorInfoW(hmon, &mut mi).as_bool() } {
                            params.rgrc[0] = mi.rcWork;
                        }
                    }
                    return LRESULT(0);
                }
                LRESULT(0)
            }
            WM_GETMINMAXINFO => {
                let mmi = unsafe { &mut *(lparam.0 as *mut MINMAXINFO) };
                let (min_w, min_h) = main_window_size(st.current_text_size());
                let dpi = st.dpi.max(96) as f32;
                mmi.ptMinTrackSize.x = ((min_w * dpi) / 96.0).round() as i32;
                mmi.ptMinTrackSize.y = ((min_h * dpi) / 96.0).round() as i32;

                let hmon = unsafe { MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) };
                let mut mi = MONITORINFO {
                    cbSize: std::mem::size_of::<MONITORINFO>() as u32,
                    ..Default::default()
                };
                if unsafe { GetMonitorInfoW(hmon, &mut mi).as_bool() } {
                    mmi.ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                    mmi.ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                    mmi.ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                    mmi.ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
                    let mon_w = (mi.rcMonitor.right - mi.rcMonitor.left) + 64;
                    let mon_h = (mi.rcMonitor.bottom - mi.rcMonitor.top) + 64;
                    if mmi.ptMaxTrackSize.x < mon_w {
                        mmi.ptMaxTrackSize.x = mon_w;
                    }
                    if mmi.ptMaxTrackSize.y < mon_h {
                        mmi.ptMaxTrackSize.y = mon_h;
                    }
                }
                LRESULT(0)
            }
            WM_SIZE => {
                if wparam.0 as u32 != SIZE_MINIMIZED {
                    let w_px = (lparam.0 & 0xFFFF) as u32;
                    let h_px = ((lparam.0 >> 16) & 0xFFFF) as u32;
                    if w_px > 0 && h_px > 0 {
                        let prev_max = st.ui.is_maximized;
                        let is_max = unsafe { IsZoomed(hwnd).as_bool() };
                        st.ui.is_maximized = is_max;
                        let dpi_f = st.dpi.max(96) as f32;
                        let w_dip = (w_px as f32 * 96.0 / dpi_f).round();
                        let h_dip = (h_px as f32 * 96.0 / dpi_f).round();
                        st.ui.win_w = w_dip;
                        st.ui.win_h = h_dip;
                        if !is_max {
                            st.restored_dip_w = w_dip;
                            st.restored_dip_h = h_dip;
                        }
                        st.surface.resize(&st.factories, hwnd, w_px, h_px, st.dpi);
                        st.refresh_palette_and_size();
                        if st.startup_done && prev_max != is_max {
                            st.persist_window_geometry();
                        }
                        st.invalidate_if_visible();
                    }
                }
                LRESULT(0)
            }
            WM_EXITSIZEMOVE => {
                st.persist_window_geometry();
                LRESULT(0)
            }
            WM_NCLBUTTONDBLCLK => {
                if wparam.0 as u32 == HTCAPTION {
                    st.toggle_maximize();
                }
                LRESULT(0)
            }
            WM_NCLBUTTONDOWN => {
                if wparam.0 as u32 == HTMAXBUTTON {
                    st.nc_max_pressed = true;
                    return LRESULT(0);
                }
                unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) }
            }
            WM_NCLBUTTONUP => {
                if wparam.0 as u32 == HTMAXBUTTON {
                    let was_pressed = st.nc_max_pressed;
                    st.nc_max_pressed = false;
                    if was_pressed {
                        st.toggle_maximize();
                    }
                    return LRESULT(0);
                }
                st.nc_max_pressed = false;
                unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) }
            }
            WM_NCMOUSEMOVE => {
                if !st.tracking_nc_leave {
                    let mut tme = TRACKMOUSEEVENT {
                        cbSize: std::mem::size_of::<TRACKMOUSEEVENT>() as u32,
                        dwFlags: TME_LEAVE | TME_NONCLIENT,
                        hwndTrack: hwnd,
                        dwHoverTime: 0,
                    };
                    unsafe {
                        let _ = TrackMouseEvent(&mut tme);
                    }
                    st.tracking_nc_leave = true;
                }
                if wparam.0 as u32 == HTMAXBUTTON {
                    if st.ui.hover != HoverTarget::Maximize {
                        st.ui.hover = HoverTarget::Maximize;
                        st.invalidate_if_visible();
                    }
                } else if st.ui.hover == HoverTarget::Maximize {
                    st.ui.hover = HoverTarget::None;
                    st.invalidate_if_visible();
                }
                unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) }
            }
            WM_NCMOUSELEAVE_MSG => {
                st.tracking_nc_leave = false;
                st.nc_max_pressed = false;
                if st.ui.hover == HoverTarget::Maximize {
                    st.ui.hover = HoverTarget::None;
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_CAPTURECHANGED => {
                st.dragging_scrollbar = false;
                st.pressed_target = HoverTarget::None;
                st.dismissed_popover_on_down = false;
                LRESULT(0)
            }
            WM_NCHITTEST => {
                let mut pt = POINT {
                    x: (lparam.0 & 0xFFFF) as i16 as i32,
                    y: ((lparam.0 >> 16) & 0xFFFF) as i16 as i32,
                };
                unsafe {
                    let _ = ScreenToClient(hwnd, &mut pt);
                }
                let mut client_rc = RECT::default();
                unsafe {
                    let _ = GetClientRect(hwnd, &mut client_rc);
                }
                let is_max = unsafe { IsZoomed(hwnd).as_bool() };
                let x = pt.x as f32 * 96.0 / st.dpi as f32;
                let y = pt.y as f32 * 96.0 / st.dpi as f32;
                let ts = st.current_text_size();
                let (titlebar, gear_btn, min_btn, max_btn, close_btn) =
                    crate::layout::compute_titlebar_controls(st.ui.win_w, ts);
                let over_tb_btn = gear_btn.contains(x, y)
                    || min_btn.contains(x, y)
                    || max_btn.contains(x, y)
                    || close_btn.contains(x, y);
                if !is_max {
                    let border = ((8.0 * st.dpi as f32) / 96.0).round() as i32;
                    let left = pt.x < border;
                    let right = pt.x >= client_rc.right - border;
                    let top = pt.y < border && !over_tb_btn;
                    let bottom = pt.y >= client_rc.bottom - border;
                    if top && left {
                        return LRESULT(HTTOPLEFT as isize);
                    }
                    if top && right {
                        return LRESULT(HTTOPRIGHT as isize);
                    }
                    if bottom && left {
                        return LRESULT(HTBOTTOMLEFT as isize);
                    }
                    if bottom && right {
                        return LRESULT(HTBOTTOMRIGHT as isize);
                    }
                    if left {
                        return LRESULT(HTLEFT as isize);
                    }
                    if right {
                        return LRESULT(HTRIGHT as isize);
                    }
                    if top {
                        return LRESULT(HTTOP as isize);
                    }
                    if bottom {
                        return LRESULT(HTBOTTOM as isize);
                    }
                }

                if st.ui.popover == PopoverView::Closed {
                    if max_btn.contains(x, y) {
                        return LRESULT(HTMAXBUTTON as isize);
                    }
                    if titlebar.contains(x, y) && !over_tb_btn {
                        return LRESULT(HTCAPTION as isize);
                    }
                }
                LRESULT(HTCLIENT as isize)
            }
            WM_SETCURSOR => {
                if (lparam.0 & 0xFFFF) as u32 == HTCLIENT {
                    let cursor_id = match st.ui.hover {
                        HoverTarget::None | HoverTarget::PopCardBackground => IDC_ARROW,
                        HoverTarget::KeyInput => IDC_IBEAM,
                        _ => IDC_HAND,
                    };
                    unsafe {
                        if let Ok(c) = LoadCursorW(None, cursor_id) {
                            let _ = SetCursor(Some(c));
                            return LRESULT(1);
                        }
                    }
                }
                unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) }
            }
            WM_PAINT => {
                let mut ps = PAINTSTRUCT::default();
                unsafe {
                    let _ = BeginPaint(hwnd, &mut ps);
                    if st.surface.ensure(&st.factories, hwnd, st.dpi).is_ok() {
                        if let Some(ref rt_hwnd) = st.surface.rt {
                            if let Ok(rt) = rt_hwnd.cast::<ID2D1RenderTarget>() {
                                rt.BeginDraw();
                                render_main_window(
                                    &rt,
                                    st.surface.brush.as_ref(),
                                    &st.factories,
                                    st.surface.bitmaps.as_ref(),
                                    &st.snap,
                                    &st.ui,
                                    &st.palette,
                                );
                                let res = rt.EndDraw(None, None);
                                st.surface.end_draw_check(res);
                            }
                        }
                    }
                    let _ = EndPaint(hwnd, &ps);
                }
                LRESULT(0)
            }
            WM_LBUTTONDOWN => {
                let x = (lparam.0 & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                let target = hit_test_main(x, y, &st.snap, &st.ui);
                st.dismissed_popover_on_down = false;
                if st.ui.popover != PopoverView::Closed
                    && !matches!(
                        target,
                        HoverTarget::PopItem(_)
                            | HoverTarget::PopCardBackground
                            | HoverTarget::Gear
                            | HoverTarget::Close
                            | HoverTarget::Minimize
                            | HoverTarget::Maximize
                    )
                {
                    st.ui.popover = PopoverView::Closed;
                    st.pressed_target = HoverTarget::None;
                    st.dismissed_popover_on_down = true;
                    st.ui.hover = hit_test_main(x, y, &st.snap, &st.ui);
                    st.invalidate_if_visible();
                    return LRESULT(0);
                }
                if st.ui.view == AppView::SupportPolicies
                    && st.ui.popover == PopoverView::Closed
                    && target == HoverTarget::SpScrollbar
                {
                    let thumb = st.ui.scroll_thumb.get();
                    if thumb.h > 0.0 && y >= thumb.y && y <= thumb.bottom() {
                        st.scrollbar_grab_offset = y - thumb.y;
                    } else {
                        st.scrollbar_grab_offset = thumb.h * 0.5;
                    }
                    st.dragging_scrollbar = true;
                    st.pressed_target = HoverTarget::None;
                    unsafe {
                        let _ = SetCapture(hwnd);
                    }
                    st.scroll_to_pointer_y(y);
                    return LRESULT(0);
                }
                if target == HoverTarget::KeyInput {
                    st.set_key_input_focus(true);
                }
                st.pressed_target = target;
                LRESULT(0)
            }
            WM_MOUSEMOVE => {
                if !st.tracking_leave {
                    let mut tme = TRACKMOUSEEVENT {
                        cbSize: std::mem::size_of::<TRACKMOUSEEVENT>() as u32,
                        dwFlags: TME_LEAVE,
                        hwndTrack: hwnd,
                        dwHoverTime: 0,
                    };
                    unsafe {
                        let _ = TrackMouseEvent(&mut tme);
                    }
                    st.tracking_leave = true;
                }
                let x = (lparam.0 & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                if st.dragging_scrollbar {
                    st.scroll_to_pointer_y(y);
                    return LRESULT(0);
                }
                let h = hit_test_main(x, y, &st.snap, &st.ui);
                if h != st.ui.hover {
                    st.ui.hover = h;
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_MOUSELEAVE_MSG => {
                st.tracking_leave = false;
                if !st.dragging_scrollbar && st.ui.hover != HoverTarget::None {
                    st.ui.hover = HoverTarget::None;
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_LBUTTONUP => {
                st.nc_max_pressed = false;
                if st.dragging_scrollbar {
                    st.dragging_scrollbar = false;
                    st.pressed_target = HoverTarget::None;
                    unsafe {
                        let _ = ReleaseCapture();
                    }
                    return LRESULT(0);
                }
                if st.dismissed_popover_on_down {
                    st.dismissed_popover_on_down = false;
                    st.pressed_target = HoverTarget::None;
                    return LRESULT(0);
                }
                let x = (lparam.0 & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                let pressed = st.pressed_target;
                st.pressed_target = HoverTarget::None;
                let release_target = hit_test_main(x, y, &st.snap, &st.ui);
                if release_target == pressed
                    && !matches!(release_target, HoverTarget::None | HoverTarget::PopCardBackground)
                {
                    st.handle_click(x, y);
                } else if pressed != HoverTarget::KeyInput && pressed != HoverTarget::KeyUnlock {
                    st.set_key_input_focus(false);
                }
                LRESULT(0)
            }
            WM_MOUSEWHEEL => {
                if st.ui.view == AppView::SupportPolicies && st.ui.popover == PopoverView::Closed {
                    let delta = ((wparam.0 >> 16) & 0xFFFF) as i16 as f32;
                    let step = -(delta / 120.0) * 56.0;
                    let max_s = st.ui.scroll_max.get();
                    let cur = st.ui.scroll_y.get();
                    let next = (cur + step).clamp(0.0, max_s);
                    if (next - cur).abs() > 0.25 {
                        st.ui.scroll_y.set(next);
                        st.invalidate_if_visible();
                    }
                }
                LRESULT(0)
            }
            WM_KEYDOWN => {
                let vk = wparam.0 as u16;
                if vk == VK_ESCAPE.0 {
                    if st.ui.popover != PopoverView::Closed {
                        st.ui.popover = match st.ui.popover {
                            PopoverView::Language | PopoverView::Advanced => PopoverView::Main,
                            _ => PopoverView::Closed,
                        };
                        st.invalidate_if_visible();
                        return LRESULT(0);
                    }
                    if st.ui.view == AppView::SupportPolicies {
                        st.ui.view = AppView::Home;
                        st.ui.scroll_y.set(0.0);
                        st.invalidate_if_visible();
                        return LRESULT(0);
                    }
                }
                if st.ui.view == AppView::SupportPolicies && st.ui.popover == PopoverView::Closed {
                    let max_s = st.ui.scroll_max.get();
                    if max_s > 0.5 {
                        let ts = st.current_text_size();
                        let is_rtl = UiLang::from_str(&st.snap.lang).is_rtl();
                        let sp = compute_support_policies_layout(
                            st.ui.win_w,
                            st.ui.win_h,
                            ts,
                            is_rtl,
                        );
                        let page = (sp.content_rect.h - 32.0).max(120.0);
                        let cur = st.ui.scroll_y.get();
                        let next_opt = if vk == VK_UP.0 {
                            Some((cur - 48.0).clamp(0.0, max_s))
                        } else if vk == VK_DOWN.0 {
                            Some((cur + 48.0).clamp(0.0, max_s))
                        } else if vk == VK_PRIOR.0 {
                            Some((cur - page).clamp(0.0, max_s))
                        } else if vk == VK_NEXT.0 {
                            Some((cur + page).clamp(0.0, max_s))
                        } else if vk == VK_HOME.0 {
                            Some(0.0)
                        } else if vk == VK_END.0 {
                            Some(max_s)
                        } else {
                            None
                        };
                        if let Some(next) = next_opt {
                            if (next - cur).abs() > 0.25 {
                                st.ui.scroll_y.set(next);
                                st.invalidate_if_visible();
                            }
                            return LRESULT(0);
                        }
                    }
                }
                if st.ui.view == AppView::Home {
                    match st.ui.key_input.handle_keydown(vk, hwnd) {
                        InputAction::Changed => st.invalidate_if_visible(),
                        InputAction::Submit => {
                            let raw = st.ui.key_input.text.trim().to_string();
                            if !raw.is_empty() && !st.snap.key_activation_busy {
                                if let Some(ref eng) = st.engine {
                                    eng.submit_license_key(&raw, false);
                                }
                            }
                        }
                        InputAction::None => {}
                    }
                }
                LRESULT(0)
            }
            WM_CHAR => {
                if st.ui.view == AppView::Home
                    && st.ui.key_input.handle_char(wparam.0 as u32) == InputAction::Changed
                {
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_KILLFOCUS => {
                st.set_key_input_focus(false);
                st.pressed_target = HoverTarget::None;
                st.nc_max_pressed = false;
                st.dismissed_popover_on_down = false;
                if st.dragging_scrollbar {
                    st.dragging_scrollbar = false;
                    unsafe {
                        let _ = ReleaseCapture();
                    }
                }
                LRESULT(0)
            }
            WM_TIMER => {
                if wparam.0 == TIMER_CARET_BLINK {
                    if st.ui.key_input.blink_tick() {
                        st.invalidate_if_visible();
                    }
                } else if wparam.0 == TIMER_COPIED_RESET {
                    unsafe {
                        let _ = KillTimer(Some(hwnd), TIMER_COPIED_RESET);
                    }
                    st.ui.copied_feedback = false;
                    st.invalidate_if_visible();
                } else if wparam.0 == TIMER_TRAY_SINGLE_CLICK {
                    unsafe {
                        let _ = KillTimer(Some(hwnd), TIMER_TRAY_SINGLE_CLICK);
                    }
                    let ev = st
                        .tray
                        .as_mut()
                        .map(|t| t.click_state.on_single_click_timer())
                        .unwrap_or(TrayEvent::None);
                    if ev == TrayEvent::SingleLeftClick {
                        if st.snap.cfg.tray_left_click == "OPEN" {
                            st.show_and_focus();
                        } else if let Some(ref eng) = st.engine {
                            eng.activate_preferred(true);
                        }
                    }
                }
                LRESULT(0)
            }
            WM_CR1M_TRAY_CALLBACK => {
                let tray_msg = (lparam.0 & 0xFFFF) as u32;
                let wp_x = (wparam.0 & 0xFFFF) as i16 as i32;
                let wp_y = ((wparam.0 >> 16) & 0xFFFF) as i16 as i32;
                let anchor = if wp_x != 0 || wp_y != 0 {
                    (wp_x, wp_y)
                } else {
                    st.tray
                        .as_ref()
                        .map(|t| t.get_anchor_point())
                        .unwrap_or((0, 0))
                };
                let instant_open = st.snap.cfg.tray_left_click == "OPEN";
                let ev = st
                    .tray
                    .as_mut()
                    .map(|t| t.click_state.on_tray_message_for_mode(tray_msg, anchor, instant_open))
                    .unwrap_or(TrayEvent::None);
                match ev {
                    TrayEvent::ArmSingleClickTimer => unsafe {
                        let _ = SetTimer(
                            Some(hwnd),
                            TIMER_TRAY_SINGLE_CLICK,
                            TRAY_CLICK_DISAMBIG_MS,
                            None,
                        );
                    },
                    TrayEvent::SingleLeftClick => {
                        if st.snap.cfg.tray_left_click == "OPEN" {
                            st.show_and_focus();
                        } else if let Some(ref eng) = st.engine {
                            eng.activate_preferred(true);
                        }
                    }
                    TrayEvent::DoubleLeftClick => {
                        unsafe {
                            let _ = KillTimer(Some(hwnd), TIMER_TRAY_SINGLE_CLICK);
                        }
                        st.show_and_focus();
                    }
                    TrayEvent::ShowContextMenu { anchor_x, anchor_y } => {
                        if let Some(ref mut menu) = st.tray_menu {
                            menu.show_at(anchor_x, anchor_y, &st.snap, st.palette);
                        }
                    }
                    TrayEvent::None => {}
                }
                LRESULT(0)
            }
            WM_CR1M_TRAY_MENU_ACTION => {
                if let Some(action) = st.tray_menu.as_mut().and_then(|m| m.take_action()) {
                    st.handle_tray_action(action);
                }
                LRESULT(0)
            }
            WM_CR1M_TOAST_CLICKED => {
                st.show_and_focus();
                LRESULT(0)
            }
            WM_CR1M_STATE_UPDATED => {
                st.sync_snapshot_from_engine();
                LRESULT(0)
            }
            WM_CR1M_OTA_EXIT => {
                if wparam.0 == 1 {
                    st.release_mutex_and_tray();
                } else if wparam.0 == 2 {
                    st.force_quit = true;
                    unsafe {
                        let _ = DestroyWindow(hwnd);
                    }
                }
                LRESULT(0)
            }
            WM_CR1M_RELAUNCH_CMD => {
                st.relaunch_classic_on_exit = true;
                st.force_quit = true;
                st.release_mutex_and_tray();
                unsafe {
                    let _ = DestroyWindow(hwnd);
                }
                LRESULT(0)
            }
            WM_DPICHANGED => {
                st.dpi = ((wparam.0 & 0xFFFF) as u32).max(96);
                let suggested = unsafe { &*(lparam.0 as *const RECT) };
                let w_px = (suggested.right - suggested.left).max(1);
                let h_px = (suggested.bottom - suggested.top).max(1);
                unsafe {
                    let _ = SetWindowPos(
                        hwnd,
                        None,
                        suggested.left,
                        suggested.top,
                        w_px,
                        h_px,
                        SWP_NOZORDER | SWP_NOACTIVATE,
                    );
                }
                st.surface
                    .resize(&st.factories, hwnd, w_px as u32, h_px as u32, st.dpi);
                if let Some(ref mut tray) = st.tray {
                    tray.reload_for_dpi(st.dpi);
                }
                st.apply_dpi_window_icons();
                st.refresh_palette_and_size();
                st.invalidate_if_visible();
                LRESULT(0)
            }
            WM_SETTINGCHANGE => {
                st.system_is_dark = detect_system_dark_mode();
                st.taskbar_is_dark = detect_system_taskbar_dark_mode();
                st.refresh_palette_and_size();
                st.update_tray_icon_and_tip();
                st.invalidate_if_visible();
                LRESULT(0)
            }
            WM_DISPLAYCHANGE_MSG => {
                if let Some(ref eng) = st.engine {
                    eng.refresh();
                }
                LRESULT(0)
            }
            WM_QUERYENDSESSION => LRESULT(1),
            WM_ENDSESSION => {
                if wparam.0 != 0 {
                    if let Some(ref eng) = st.engine {
                        eng.emergency_revert();
                    }
                    st.release_mutex_and_tray();
                }
                LRESULT(0)
            }
            WM_CLOSE => {
                if !st.force_quit && st.should_hide_on_close() {
                    st.hide_to_tray(true);
                    return LRESULT(0);
                }
                if st.startup_done {
                    st.persist_window_geometry();
                }
                unsafe {
                    let _ = DestroyWindow(hwnd);
                }
                LRESULT(0)
            }
            WM_DESTROY => {
                unsafe {
                    let _ = KillTimer(Some(hwnd), TIMER_CARET_BLINK);
                    let _ = KillTimer(Some(hwnd), TIMER_TRAY_SINGLE_CLICK);
                    let _ = KillTimer(Some(hwnd), TIMER_COPIED_RESET);
                    PostQuitMessage(0);
                }
                LRESULT(0)
            }
            _ => unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) },
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::ffi::{compute_safe_target_fps, compute_vrr_smooth_ceiling};

    #[test]
    fn popover_gaps_hit_card_background_not_dismiss() {
        let snap = UiSnapshot::default();
        let mut ui = MainRenderState::default();
        ui.popover = PopoverView::Main;

        let p = compute_popover_main_layout(ui.win_w, ui.win_h, TextSize::Normal);
        // Clicking the 8px gap between tray_left_row and min_close_row must stay inside popover!
        let gap_y = (p.tray_left_row.bottom() + p.min_close_row.y) * 0.5;
        assert_eq!(
            hit_test_main(p.card.center_x(), gap_y, &snap, &ui),
            HoverTarget::PopCardBackground
        );
        // Clicking the toggle rows hits exact PopItem IDs
        assert_eq!(
            hit_test_main(p.tray_left_toggle.center_x(), p.tray_left_toggle.center_y(), &snap, &ui),
            HoverTarget::PopItem(20)
        );
        assert_eq!(
            hit_test_main(p.min_close_toggle.center_x(), p.min_close_toggle.center_y(), &snap, &ui),
            HoverTarget::PopItem(21)
        );
        assert_eq!(
            hit_test_main(p.startup_toggle.center_x(), p.startup_toggle.center_y(), &snap, &ui),
            HoverTarget::PopItem(22)
        );
        // Clicking outside the card returns None (dismisses cleanly)
        assert_eq!(hit_test_main(12.0, 260.0, &snap, &ui), HoverTarget::None);

        // Advanced popover: all 5 FPS segments + Windows VRR Enable & GPU Panel buttons + seamless track
        ui.popover = PopoverView::Advanced;
        let a = compute_popover_adv_layout(ui.win_w, ui.win_h, TextSize::Normal);
        for (i, r) in a.fps_seg.iter().enumerate() {
            assert_eq!(
                hit_test_main(r.center_x(), r.center_y(), &snap, &ui),
                HoverTarget::PopItem(50 + i as u8)
            );
        }
        // Seam between segment 3 (154) and 4 (225) must hit a segment, NOT close the popover
        let seam_x = (a.fps_seg[3].right() + a.fps_seg[4].x) * 0.5;
        assert!(matches!(
            hit_test_main(seam_x, a.fps_seg[3].center_y(), &snap, &ui),
            HoverTarget::PopItem(53 | 54)
        ));
        // When win_vrr_enabled is false (default), Enable + GPU buttons both hit cleanly
        assert_eq!(
            hit_test_main(a.vrr_enable_btn.center_x(), a.vrr_enable_btn.center_y(), &snap, &ui),
            HoverTarget::PopItem(80)
        );
        assert_eq!(
            hit_test_main(a.vrr_gpu_btn.center_x(), a.vrr_gpu_btn.center_y(), &snap, &ui),
            HoverTarget::PopItem(81)
        );
        let mut snap_vrr_on = snap.clone();
        snap_vrr_on.win_vrr_enabled = true;
        assert_eq!(
            hit_test_main(a.vrr_gpu_full_btn.center_x(), a.vrr_gpu_full_btn.center_y(), &snap_vrr_on, &ui),
            HoverTarget::PopItem(81)
        );
    }

    #[test]
    fn support_policies_hit_testing_and_no_home_vrr_strip() {
        let mut snap = UiSnapshot::default();
        snap.phase = "Ready".to_string();
        snap.auth_state = "Licensed".to_string();
        snap.win_vrr_enabled = true;
        let mut ui = MainRenderState::default();

        // Home view: PoliciesLink in footer hits cleanly; empty space between CTA and Blitz Editions hits None
        let lay = compute_main_layout(ui.win_w, ui.win_h, layout_flags_for(&snap));
        let mid_y = (lay.primary_cta.bottom() + lay.section_head.y) * 0.5;
        assert_eq!(
            hit_test_main(lay.win_w * 0.5, mid_y, &snap, &ui),
            HoverTarget::None
        );
        assert_eq!(
            hit_test_main(lay.policies_link.center_x(), lay.policies_link.center_y(), &snap, &ui),
            HoverTarget::PoliciesLink
        );

        // Support & Policies view: Copy Email, Email, 4 Quick Links, 4 Tabs, Open Full Page all hit cleanly
        ui.view = AppView::SupportPolicies;
        for is_rtl in [false, true] {
            snap.lang = if is_rtl { "AR".to_string() } else { "EN".to_string() };
            let sp = compute_support_policies_layout(ui.win_w, ui.win_h, TextSize::Normal, is_rtl);
            assert_eq!(
                hit_test_main(sp.back_btn.center_x(), sp.back_btn.center_y(), &snap, &ui),
                HoverTarget::SpBack
            );
            assert_eq!(
                hit_test_main(sp.copy_email_btn.center_x(), sp.copy_email_btn.center_y(), &snap, &ui),
                HoverTarget::SpCopyEmail
            );
            assert_eq!(
                hit_test_main(sp.email_btn.center_x(), sp.email_btn.center_y(), &snap, &ui),
                HoverTarget::SpEmailSupport
            );
            for (i, ql) in sp.quick_links.iter().enumerate() {
                assert_eq!(
                    hit_test_main(ql.center_x(), ql.center_y(), &snap, &ui),
                    HoverTarget::SpQuickLink(i)
                );
            }
            for (i, tab) in sp.tabs.iter().enumerate() {
                assert_eq!(
                    hit_test_main(tab.center_x(), tab.center_y(), &snap, &ui),
                    HoverTarget::SpTab(i)
                );
            }
            assert_eq!(
                hit_test_main(
                    sp.open_full_page_btn.center_x(),
                    sp.open_full_page_btn.center_y(),
                    &snap,
                    &ui
                ),
                HoverTarget::SpOpenFullPage
            );
        }
    }

    #[test]
    fn rust_vrr_ceiling_matches_cpp_across_refresh_rates() {
        assert_eq!(compute_vrr_smooth_ceiling(60), 120);
        assert_eq!(compute_vrr_smooth_ceiling(75), 72);
        assert_eq!(compute_vrr_smooth_ceiling(95), 92);
        assert_eq!(compute_vrr_smooth_ceiling(100), 95);
        assert_eq!(compute_vrr_smooth_ceiling(115), 110);
        assert_eq!(compute_vrr_smooth_ceiling(120), 114);
        assert_eq!(compute_vrr_smooth_ceiling(144), 136);
        assert_eq!(compute_vrr_smooth_ceiling(165), 154);
        assert_eq!(compute_vrr_smooth_ceiling(180), 172);
        assert_eq!(compute_vrr_smooth_ceiling(200), 190);
        assert_eq!(compute_vrr_smooth_ceiling(240), 225);
        assert_eq!(compute_vrr_smooth_ceiling(360), 225);

        let mut cfg = crate::ffi::ModConfigSnap::default();
        cfg.target_fps_override = 225;
        cfg.smooth_vrr_cap = true;
        assert_eq!(compute_safe_target_fps(&cfg, 240), 225);
        assert_eq!(compute_safe_target_fps(&cfg, 144), 136);
        // Smooth VRR cap is permanently enforced even if a legacy config had smooth_vrr_cap=false
        cfg.target_fps_override = 240;
        cfg.smooth_vrr_cap = false;
        assert_eq!(compute_safe_target_fps(&cfg, 240), 225);
        assert_eq!(compute_safe_target_fps(&cfg, 360), 225);
    }

    #[test]
    fn offline_warning_removed_and_unlicensed_footer_shows_test_drive() {
        let s = strings(UiLang::En);

        for st in ["PaidOffline", "TrialOffline"] {
            let mut snap = UiSnapshot::default();
            snap.phase = "AttentionRequired".to_string();
            snap.auth_state = st.to_string();
            assert!(!should_show_status_pill(&snap), "offline pill must stay hidden for {st}");
            assert_eq!(footer_license_label(&snap, s), "Test Drive");
        }

        // Initializing still displays the hardware check pill
        let mut init_snap = UiSnapshot::default();
        init_snap.phase = "Initializing".to_string();
        init_snap.auth_state = "TrialOffline".to_string();
        assert!(should_show_status_pill(&init_snap));

        // Any unlicensed state shows Test Drive in the footer, never Lifetime
        for st in [
            "TrialAvailable",
            "TrialExpired",
            "TrialOffline",
            "PaidOffline",
            "PaidCooldown",
            "PaidTransfersLocked",
            "LicenseRevoked",
        ] {
            let mut snap = UiSnapshot::default();
            snap.phase = "AttentionRequired".to_string();
            snap.auth_state = st.to_string();
            assert_eq!(footer_license_label(&snap, s), "Test Drive");
        }

        // Only active licensed state shows Lifetime
        let mut lic = UiSnapshot::default();
        lic.phase = "Ready".to_string();
        lic.auth_state = "Licensed".to_string();
        assert_eq!(footer_license_label(&lic, s), "Lifetime");
        assert!(!should_show_status_pill(&lic));
    }
}
