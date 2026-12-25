use crate::d2d::{Canvas, D2DFactories, UiBitmaps, measure_text_width};
use crate::ffi::UiSnapshot;
use crate::layout::{
    LayoutFlags, MainLayout, RectF, TextSize, compute_main_layout, compute_popover_adv_layout,
    compute_popover_lang_layout, compute_popover_main_layout, popover_card_rect,
};
use crate::strings::{UiLang, format_trial_mmss, store_pretty, strings};
use crate::text_input::KeyTextInput;
use crate::theme::ThemePalette;
use windows::Win32::Graphics::Direct2D::{ID2D1RenderTarget, ID2D1SolidColorBrush};

pub const WM_CR1M_STATE_UPDATED: u32 = 0x8000 + 10;
pub const WM_CR1M_TRAY_CALLBACK: u32 = 0x8000 + 11;
pub const WM_CR1M_OTA_EXIT: u32 = 0x8000 + 12;
pub const WM_CR1M_RELAUNCH_CMD: u32 = 0x8000 + 13;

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
    OtaPill,
    PopItem(u8),
}

#[derive(Debug, Clone)]
pub struct MainRenderState {
    pub popover: PopoverView,
    pub hover: HoverTarget,
    pub key_input: KeyTextInput,
}

impl Default for MainRenderState {
    fn default() -> Self {
        Self {
            popover: PopoverView::Closed,
            hover: HoverTarget::None,
            key_input: KeyTextInput::default(),
        }
    }
}

pub fn should_show_status_pill(snap: &UiSnapshot) -> bool {
    match snap.phase.as_str() {
        "Launching" | "Patching" | "Updating" | "Initializing" | "AttentionRequired" => true,
        "Active" => !snap.is_licensed() && (snap.is_trial_available() || snap.trial_remaining_sec > 0),
        _ => !snap.is_licensed(), // Licensed Ready hides the redundant "Ready to launch · Hz" pill!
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
    let styles = f.styles();
    let s = strings(lang);
    let is_rtl = lang.is_rtl();
    let flags = layout_flags_for(snap);
    let lay = compute_main_layout(flags);
    let sc = ts.ui_scale();
    let c = Canvas::new(rt, cached_brush);

    // 1. Background Void + Ambient Atmospheric Chrome Glows
    unsafe { rt.Clear(Some(&palette.void_bg.to_d2d())) };
    c.fill_radial_glow(
        lay.win_w * 0.22,
        lay.win_h * 0.16,
        245.0 * sc,
        235.0 * sc,
        palette.glow_top_left,
        None,
    );
    c.fill_radial_glow(
        lay.win_w * 0.80,
        lay.win_h * 0.78,
        250.0 * sc,
        240.0 * sc,
        palette.glow_bottom_right,
        None,
    );
    c.draw_top_specular_rim(RectF::new(0.0, 0.0, lay.win_w, lay.win_h), palette.spec_rim);

    // 2. Integrated Titlebar (clean Icon Controls only — Gear / Minimize / Close)
    let gear_active = ui.popover != PopoverView::Closed;
    if gear_active || ui.hover == HoverTarget::Gear {
        c.fill_rounded_solid(lay.gear_btn, lay.gear_btn.h * 0.5, palette.icon_hover_bg);
        if gear_active {
            c.stroke_rounded(lay.gear_btn, lay.gear_btn.h * 0.5, palette.hairline, 1.0);
        }
    }
    c.draw_gear_icon(
        f,
        lay.gear_btn.center_x(),
        lay.gear_btn.center_y(),
        if gear_active || ui.hover == HoverTarget::Gear {
            palette.ink
        } else {
            palette.ink_2
        },
    );

    if ui.hover == HoverTarget::Minimize {
        c.fill_rounded_solid(lay.min_btn, lay.min_btn.h * 0.5, palette.icon_hover_bg);
    }
    c.draw_min_icon(
        f,
        lay.min_btn.center_x(),
        lay.min_btn.center_y(),
        if ui.hover == HoverTarget::Minimize {
            palette.ink
        } else {
            palette.ink_2
        },
    );

    if ui.hover == HoverTarget::Close {
        c.fill_rounded_solid(lay.close_btn, lay.close_btn.h * 0.5, palette.close_hover_bg);
    }
    c.draw_close_icon(
        f,
        lay.close_btn.center_x(),
        lay.close_btn.center_y(),
        if ui.hover == HoverTarget::Close {
            palette.close_hover_ink
        } else {
            palette.ink_2
        },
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

    // 4. Optional Status Pill (Only shown for Test Drive countdown, Launching, Patching, Updating, Attention)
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
            "AttentionRequired" => (
                palette.dot_trial,
                match snap.auth_state.as_str() {
                    "TrialExpired" => format!("{} \u{00B7} 00:00", s.test_drive_prefix),
                    "UpdateRequired" => format!("{} v{}", s.ota_update_pill, snap.ota_version),
                    _ => s.attention_required.to_string(),
                },
            ),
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

        // Clean, direct "Game optimized" with crisp checkmark — zero 1:1 Aim clutter!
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
            c.fill_rounded_vgrad(cta_rc, cta_rad, palette.card_top, palette.card_bottom);
            c.stroke_rounded(cta_rc, cta_rad, palette.hairline, 1.0);
            let muted_label = match snap.auth_state.as_str() {
                "TrialExpired" => s.lic_buy_key,
                _ => s.attention_required,
            };
            c.draw_text_center(f, muted_label, &styles.display_bold_cta, cta_rc, palette.ink_2);
        }
    }

    // 6. Conditional Inline Key Paste Strip (Test Drive / Expired / Offline)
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
        ui.key_input.render(&c, f, inp_rc, s.key_placeholder, palette);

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

    // 7. Conditional Compact Inline Banner (Info / Spoofer / Relaunch / VRR / OTA / Classic CMD / Warning)
    if let Some(ban_rc) = lay.banner {
        render_inline_banner(&c, f, snap, &lay, ban_rc, ui.hover, palette, s);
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

        c.draw_text_left(
            f,
            arch,
            &styles.mono_reg_tag,
            RectF::new(tile.x + 12.0 * sc, tile.y + 10.0 * sc, 42.0 * sc, 16.0 * sc),
            palette.ink_3.with_alpha(alpha),
        );
        let star_hov = ui.hover == HoverTarget::Star(idx);
        let star_col = if is_preferred || star_hov {
            palette.ink.with_alpha(alpha)
        } else {
            palette.ink_3.with_alpha(alpha)
        };
        c.draw_star_icon(
            f,
            tile.right() - 16.0 * sc,
            tile.y + 17.0 * sc,
            is_preferred,
            star_col,
        );

        // Edition Name (always crisp LTR product name: MS Store / Steam / WGC)
        c.draw_text_left(
            f,
            store_pretty(store),
            &styles.sans_bold_title,
            RectF::new(tile.x + 12.0 * sc, tile.y + 34.0 * sc, tile.w - 22.0 * sc, 21.0 * sc),
            palette.ink.with_alpha(alpha),
        );

        // Status Line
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

    // 9. Quiet Minimal Footer (Combined License + Version Pill, No Hardware Specs or Status Dot)
    c.fill_rounded_solid(lay.footer, 0.0, palette.footer_bg);
    c.draw_divider(0.0, lay.win_w, lay.footer.y, palette.hairline_soft);

    let short_ver = if snap.is_release_channel {
        "v2.7".to_string()
    } else {
        format!("v2.7 {}", snap.channel_label.chars().take(3).collect::<String>())
    };
    let (lic_lbl, lic_ink) = if snap.is_licensed() {
        (s.lic_lifetime, palette.ink_2)
    } else if snap.is_trial_available() {
        (s.lic_free_trial, palette.dot_trial)
    } else {
        (s.lic_buy_key, palette.dot_trial)
    };
    let lbl_w = measure_text_width(f, lic_lbl, &styles.sans_semi_ui);
    let ver_w = measure_text_width(f, &short_ver, &styles.mono_reg_tag);
    let item_gap = (7.0 * sc).round();
    let content_w = lbl_w + item_gap + ver_w;
    let needed_w = (content_w + 24.0 * sc).ceil();

    let (lic_rc, ota_rc_opt) = if is_rtl {
        let max_lic_w = if let Some(ota_base) = lay.ota_pill {
            (lay.lic_pill.right() - ota_base.right() - 10.0 * sc).max(lay.lic_pill.w)
        } else {
            lay.win_w - (lay.win_w - lay.lic_pill.right()) * 2.0
        };
        let actual_lic_w = needed_w.max(lay.lic_pill.w).min(max_lic_w);
        (
            RectF::new(lay.lic_pill.right() - actual_lic_w, lay.lic_pill.y, actual_lic_w, lay.lic_pill.h),
            lay.ota_pill,
        )
    } else {
        let max_lic_w = if let Some(ota_base) = lay.ota_pill {
            (ota_base.x - lay.lic_pill.x - 10.0 * sc).max(lay.lic_pill.w)
        } else {
            lay.win_w - lay.lic_pill.x * 2.0
        };
        let actual_lic_w = needed_w.max(lay.lic_pill.w).min(max_lic_w);
        (
            RectF::new(lay.lic_pill.x, lay.lic_pill.y, actual_lic_w, lay.lic_pill.h),
            lay.ota_pill,
        )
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

    if let Some(ota_rc) = ota_rc_opt {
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

    // 10. Gear Settings Popover Overlay (Main / Language / Advanced)
    if ui.popover != PopoverView::Closed {
        let scrim = if palette.is_dark {
            crate::theme::Rgba::rgba(0, 0, 0, 0.36)
        } else {
            crate::theme::Rgba::rgba(15, 22, 34, 0.16)
        };
        c.fill_rounded_solid(
            RectF::new(0.0, lay.titlebar.h, lay.win_w, lay.win_h - lay.titlebar.h),
            0.0,
            scrim,
        );
        render_gear_popover(&c, f, snap, ts, lang, ui.popover, ui.hover, palette, s);
    }
}

fn render_inline_banner(
    c: &Canvas<'_>,
    f: &D2DFactories,
    snap: &UiSnapshot,
    lay: &MainLayout,
    ban_rc: RectF,
    hover: HoverTarget,
    palette: &ThemePalette,
    s: &crate::strings::Strings,
) {
    let styles = f.styles();
    let (bg, border, txt_col) = match snap.banner_kind.as_str() {
        "Error" => (palette.err_bg, palette.err_border, palette.err_text),
        "LicenseKeyInfo" | "Info" => (palette.info_bg, palette.info_border, palette.ink),
        _ => (palette.warn_bg, palette.warn_border, palette.ink),
    };
    c.fill_rounded_solid(ban_rc, 10.0, bg);
    c.stroke_rounded(ban_rc, 10.0, border, 1.0);

    let text_right = lay
        .banner_primary_btn
        .or(lay.banner_secondary_btn)
        .map(|r| r.x - 8.0)
        .unwrap_or(ban_rc.right() - 12.0);
    let txt_fmt = if snap.banner_kind == "LicenseKeyInfo" {
        &styles.mono_reg_ui
    } else {
        &styles.sans_reg_ui
    };
    c.draw_text_left(
        f,
        &snap.banner_text,
        txt_fmt,
        RectF::new(ban_rc.x + 12.0, ban_rc.y, (text_right - (ban_rc.x + 12.0)).max(60.0), ban_rc.h),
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

fn render_gear_popover(
    c: &Canvas<'_>,
    f: &D2DFactories,
    snap: &UiSnapshot,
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
    let card = popover_card_rect(ts);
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
            let p = compute_popover_main_layout(ts);

            // Appearance
            c.draw_text_left(
                f,
                s.pop_appearance,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (12.0 * sc).round(), iw, (18.0 * sc).round()),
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

            // Text Size (Compact / Normal / Large)
            c.draw_text_left(
                f,
                s.pop_text_size,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (70.0 * sc).round(), iw, (18.0 * sc).round()),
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

            // Language Row -> opens `< Language` sub-view with Auto + all 6 native languages!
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

            c.draw_divider(ix, ix + iw, card.y + (177.0 * sc).round(), palette.hairline_soft);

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
                c.draw_text_left(
                    f,
                    title,
                    &styles.sans_semi_ui,
                    RectF::new(row_rc.x, row_rc.y + (2.0 * sc).round(), row_rc.w - 42.0 * sc, (18.0 * sc).round()),
                    palette.pop_label,
                );
                c.draw_text_left(
                    f,
                    sub,
                    &styles.sans_reg_sub,
                    RectF::new(row_rc.x, row_rc.y + (20.0 * sc).round(), row_rc.w - 42.0 * sc, (16.0 * sc).round()),
                    palette.pop_sub,
                );
                c.draw_toggle_pill(tog_rc, is_on, palette);
            }

            c.draw_divider(ix, ix + iw, card.y + (323.0 * sc).round(), palette.hairline_soft);

            // Advanced / FPS & Pipeline Row
            if hover == HoverTarget::PopItem(23) {
                c.fill_rounded_solid(p.advanced_row.inset(-5.0, -1.0), 8.0, palette.icon_hover_bg);
            }
            c.draw_text_left(
                f,
                s.pop_advanced_title,
                &styles.sans_semi_ui,
                RectF::new(p.advanced_row.x, p.advanced_row.y + (4.0 * sc).round(), p.advanced_row.w - 22.0, (18.0 * sc).round()),
                palette.pop_label,
            );
            c.draw_text_left(
                f,
                s.pop_advanced_sub,
                &styles.sans_reg_sub,
                RectF::new(p.advanced_row.x, p.advanced_row.y + (22.0 * sc).round(), p.advanced_row.w - 22.0, (16.0 * sc).round()),
                palette.pop_sub,
            );
            c.draw_chevron_right(f, p.advanced_row.right() - 6.0, p.advanced_row.center_y(), palette.ink_2);
        }
        PopoverView::Language => {
            let l = compute_popover_lang_layout(ts);

            if hover == HoverTarget::PopItem(30) {
                c.fill_rounded_solid(l.back_row, 8.0, palette.icon_hover_bg);
            }
            c.draw_chevron_left(f, l.back_row.x + 8.0, l.back_row.center_y(), palette.ink);
            c.draw_text_left(
                f,
                s.pop_language,
                &styles.sans_semi_body,
                RectF::new(l.back_row.x + 20.0, l.back_row.y, l.back_row.w - 24.0, l.back_row.h),
                palette.ink,
            );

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
                if let Some(sub_txt) = sub {
                    c.draw_text_left(
                        f,
                        title,
                        &styles.sans_semi_ui,
                        RectF::new(rc.x + 10.0, rc.y + (3.0 * sc).round(), rc.w - 34.0, (19.0 * sc).round()),
                        text_col,
                    );
                    c.draw_text_left(
                        f,
                        sub_txt,
                        &styles.sans_reg_sub,
                        RectF::new(rc.x + 10.0, rc.y + (22.0 * sc).round(), rc.w - 34.0, (16.0 * sc).round()),
                        palette.pop_sub,
                    );
                } else {
                    c.draw_text_left(
                        f,
                        title,
                        &styles.sans_semi_body,
                        RectF::new(rc.x + 10.0, rc.y, rc.w - 34.0, rc.h),
                        text_col,
                    );
                }
                if *selected {
                    c.draw_check_icon(f, rc.right() - 14.0, rc.center_y(), palette.dot_live);
                }
            }
        }
        PopoverView::Advanced => {
            let a = compute_popover_adv_layout(ts);

            if hover == HoverTarget::PopItem(40) {
                c.fill_rounded_solid(a.back_row, 8.0, palette.icon_hover_bg);
            }
            c.draw_chevron_left(f, a.back_row.x + 8.0, a.back_row.center_y(), palette.ink);
            c.draw_text_left(
                f,
                s.adv_back_title,
                &styles.sans_semi_body,
                RectF::new(a.back_row.x + 20.0, a.back_row.y, a.back_row.w - 24.0, a.back_row.h),
                palette.ink,
            );

            // Target FPS
            c.draw_text_left(
                f,
                s.adv_target_fps,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (46.0 * sc).round(), iw, (18.0 * sc).round()),
                palette.pop_label,
            );
            let fps_sel = match snap.cfg.target_fps_override {
                120 => 1,
                144 => 2,
                154 => 3,
                _ => 0,
            };
            draw_segmented_control(
                c,
                f,
                &a.fps_seg,
                &[s.pop_auto, "120", "144", "154"],
                fps_sel,
                50,
                hover,
                palette,
            );

            // DX11 Pipeline (FIXED: maps "FLIP" properly!)
            c.draw_text_left(
                f,
                s.adv_dx11_pipeline,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (106.0 * sc).round(), iw, (18.0 * sc).round()),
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
                RectF::new(ix, card.y + (166.0 * sc).round(), iw, (18.0 * sc).round()),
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

            // VRR / FreeSync [ On | Ask | Off ]
            c.draw_text_left(
                f,
                s.adv_vrr_label,
                &styles.sans_semi_ui,
                RectF::new(ix, card.y + (226.0 * sc).round(), iw, (18.0 * sc).round()),
                palette.pop_label,
            );
            let vrr_sel = match snap.cfg.auto_vrr.as_str() {
                "YES" | "ON" => 0,
                "NO" | "OFF" => 2,
                _ => 1,
            };
            draw_segmented_control(
                c,
                f,
                &a.vrr_seg,
                &[s.adv_on, s.adv_ask, s.adv_off],
                vrr_sel,
                80,
                hover,
                palette,
            );

            c.draw_divider(ix, ix + iw, card.y + (296.0 * sc).round(), palette.hairline_soft);

            // Classic CMD Terminal Toggle (OFF by default, hidden here in Advanced!)
            if hover == HoverTarget::PopItem(90) {
                c.fill_rounded_solid(
                    a.classic_cmd_row.inset(-5.0, -1.0),
                    8.0,
                    palette.icon_hover_bg,
                );
            }
            c.draw_text_left(
                f,
                s.adv_classic_cmd_title,
                &styles.sans_semi_ui,
                RectF::new(a.classic_cmd_row.x, a.classic_cmd_row.y + (6.0 * sc).round(), a.classic_cmd_row.w - 42.0 * sc, (18.0 * sc).round()),
                palette.pop_label,
            );
            c.draw_text_left(
                f,
                s.adv_classic_cmd_sub,
                &styles.sans_reg_sub,
                RectF::new(a.classic_cmd_row.x, a.classic_cmd_row.y + (25.0 * sc).round(), a.classic_cmd_row.w - 42.0 * sc, (16.0 * sc).round()),
                palette.pop_sub,
            );
            c.draw_toggle_pill(a.classic_cmd_toggle, snap.cfg.classic_console_mode, palette);
        }
        PopoverView::Closed => {}
    }
}

pub fn hit_test_main(x: f32, y: f32, snap: &UiSnapshot, popover: PopoverView) -> HoverTarget {
    let ts = TextSize::from_config(&snap.cfg.text_size);
    let lay = compute_main_layout(layout_flags_for(snap));

    if lay.close_btn.contains(x, y) {
        return HoverTarget::Close;
    }
    if lay.min_btn.contains(x, y) {
        return HoverTarget::Minimize;
    }
    if lay.gear_btn.contains(x, y) {
        return HoverTarget::Gear;
    }

    match popover {
        PopoverView::Main => {
            let p = compute_popover_main_layout(ts);
            if p.card.contains(x, y) {
                for (i, r) in p.theme_seg.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(i as u8);
                    }
                }
                for (i, r) in p.text_size_seg.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(5 + i as u8);
                    }
                }
                if p.lang_row.contains(x, y) {
                    return HoverTarget::PopItem(10);
                }
                if p.tray_left_row.contains(x, y) {
                    return HoverTarget::PopItem(20);
                }
                if p.min_close_row.contains(x, y) {
                    return HoverTarget::PopItem(21);
                }
                if p.startup_row.contains(x, y) {
                    return HoverTarget::PopItem(22);
                }
                if p.advanced_row.contains(x, y) {
                    return HoverTarget::PopItem(23);
                }
                return HoverTarget::None;
            }
            return HoverTarget::None;
        }
        PopoverView::Language => {
            let l = compute_popover_lang_layout(ts);
            if l.card.contains(x, y) {
                if l.back_row.contains(x, y) {
                    return HoverTarget::PopItem(30);
                }
                for (i, r) in l.lang_rows.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(31 + i as u8);
                    }
                }
                return HoverTarget::None;
            }
            return HoverTarget::None;
        }
        PopoverView::Advanced => {
            let a = compute_popover_adv_layout(ts);
            if a.card.contains(x, y) {
                if a.back_row.contains(x, y) {
                    return HoverTarget::PopItem(40);
                }
                for (i, r) in a.fps_seg.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(50 + i as u8);
                    }
                }
                for (i, r) in a.pipeline_seg.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(60 + i as u8);
                    }
                }
                for (i, r) in a.pacer_seg.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(70 + i as u8);
                    }
                }
                for (i, r) in a.vrr_seg.iter().enumerate() {
                    if r.contains(x, y) {
                        return HoverTarget::PopItem(80 + i as u8);
                    }
                }
                if a.classic_cmd_row.contains(x, y) {
                    return HoverTarget::PopItem(90);
                }
                return HoverTarget::None;
            }
            return HoverTarget::None;
        }
        PopoverView::Closed => {}
    }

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
    if lay.lic_pill.contains(x, y) {
        return HoverTarget::LicPill;
    }
    HoverTarget::None
}

// =========================================================================
// Live Win32 Companion Window + Adaptive Tray + Toast Integration
// =========================================================================

#[cfg(feature = "engine-ffi")]
pub mod live {
    use super::*;
    use crate::d2d::{HwndD2DSurface, apply_window_frame_chrome, to_wide_null};
    use crate::layout::main_window_size;
    use crate::ffi::{EngineClient, ModConfigSnap, StartupOptionsJson};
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
        CloseHandle, HANDLE, HWND, LPARAM, LRESULT, POINT, RECT, WPARAM,
    };
    use windows::Win32::Graphics::Gdi::{
        BeginPaint, EndPaint, InvalidateRect, PAINTSTRUCT, ScreenToClient,
    };
    use windows::Win32::System::LibraryLoader::GetModuleHandleW;
    use windows::Win32::UI::HiDpi::{GetDpiForWindow, GetSystemMetricsForDpi};
    use windows::Win32::UI::Input::KeyboardAndMouse::{
        TME_LEAVE, TRACKMOUSEEVENT, TrackMouseEvent, VK_ESCAPE,
    };
    const WM_MOUSELEAVE_MSG: u32 = 0x02A3;
    const WM_DISPLAYCHANGE_MSG: u32 = 0x007E;
    use windows::Win32::UI::Shell::ShellExecuteW;
    use windows::Win32::UI::WindowsAndMessaging::{
        CREATESTRUCTW, ChangeWindowMessageFilterEx, CreateWindowExW, DefWindowProcW, DestroyIcon,
        DestroyWindow, GWLP_USERDATA, GetWindowLongPtrW, GetWindowRect, HICON, HTCAPTION, HTCLIENT,
        ICON_BIG, ICON_SMALL, IDC_ARROW, IDC_HAND, IDC_IBEAM, IMAGE_ICON, IsWindowVisible,
        KillTimer, LR_DEFAULTCOLOR, LR_DEFAULTSIZE, LR_SHARED, LoadCursorW, LoadImageW,
        MSGFLT_ALLOW, PostQuitMessage, RegisterClassExW, RegisterWindowMessageW, SM_CXICON,
        SM_CXSMICON, SM_CYICON, SM_CYSMICON, SPI_GETWORKAREA, SW_HIDE, SW_MINIMIZE, SW_RESTORE,
        SW_SHOW, SW_SHOWNORMAL, SWP_NOACTIVATE, SWP_NOZORDER, SendMessageW, SetCursor,
        SetForegroundWindow, SetTimer, SetWindowLongPtrW, SetWindowPos, ShowWindow,
        SystemParametersInfoW, WM_CHAR, WM_CLOSE, WM_DESTROY, WM_DPICHANGED, WM_ENDSESSION,
        WM_ERASEBKGND, WM_KEYDOWN, WM_KILLFOCUS, WM_LBUTTONUP, WM_MOUSEMOVE, WM_NCCREATE,
        WM_NCHITTEST, WM_NCLBUTTONDBLCLK, WM_PAINT, WM_QUERYENDSESSION, WM_SETCURSOR, WM_SETICON,
        WM_SETTINGCHANGE, WM_TIMER, WNDCLASSEXW, WS_MINIMIZEBOX, WS_POPUP, WS_SYSMENU,
    };
    use windows::core::{Interface, PCWSTR, w};

    const TIMER_CARET_BLINK: usize = 101;
    const TIMER_TRAY_SINGLE_CLICK: usize = 102;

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
        pub applied_chrome_key: (bool, u32, i32, i32),
        pub applied_text_size: TextSize,
        pub tray: Option<TrayController>,
        pub tray_menu: Option<TrayMenuWindow>,
        pub toast: Option<ToastWindow>,
        pub task_bar_created_msg: u32,
        pub wake_existing_msg: u32,
        pub single_instance_mutex: Option<HANDLE>,
        pub last_toast_seq: u64,
        pub last_show_window_seq: u64,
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
            let (win_w, win_h) = main_window_size(ts);
            let w_px = ((win_w * self.dpi as f32) / 96.0).round() as i32;
            let h_px = ((win_h * self.dpi as f32) / 96.0).round() as i32;

            if ts != self.applied_text_size {
                self.applied_text_size = ts;
                let mut cur_rc = RECT::default();
                unsafe {
                    if GetWindowRect(self.hwnd, &mut cur_rc).is_ok() {
                        let cx = (cur_rc.left + cur_rc.right) / 2;
                        let cy = (cur_rc.top + cur_rc.bottom) / 2;
                        let nx = cx - w_px / 2;
                        let ny = cy - h_px / 2;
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
                self.surface
                    .resize(&self.factories, self.hwnd, w_px as u32, h_px as u32, self.dpi);
            }

            let key = (self.palette.is_dark, self.dpi, w_px, h_px);
            if key != self.applied_chrome_key {
                self.applied_chrome_key = key;
                apply_window_frame_chrome(
                    self.hwnd,
                    self.palette.is_dark,
                    self.palette.dwm_border_colorref,
                    w_px,
                    h_px,
                    self.dpi,
                );
            }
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
            self.snap = eng.snapshot();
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
                let _ = ShowWindow(self.hwnd, SW_RESTORE);
                let _ = ShowWindow(self.hwnd, SW_SHOW);
                let _ = SetForegroundWindow(self.hwnd);
                let _ = InvalidateRect(Some(self.hwnd), None, false);
            }
        }

        pub fn hide_to_tray(&mut self) {
            // Release timers, discard D2D GPU swapchain (0 MB VRAM!), and put worker into 0.00% CPU sleep!
            self.ui.popover = PopoverView::Closed;
            self.set_key_input_focus(false);
            unsafe {
                let _ = ShowWindow(self.hwnd, SW_HIDE);
            }
            self.surface.discard();
            if let Some(ref eng) = self.engine {
                eng.set_window_visible(false);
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
            self.snap.cfg = cfg.clone();
            if cfg.language != "AUTO" {
                self.snap.lang = cfg.language.clone();
            }
            self.refresh_palette_and_size();
            self.update_tray_icon_and_tip();
            if let Some(ref eng) = self.engine {
                eng.update_prefs(&cfg);
            }
            self.invalidate_if_visible();
        }

        pub fn handle_click(&mut self, x: f32, y: f32) {
            let target = hit_test_main(x, y, &self.snap, self.ui.popover);

            if self.ui.popover != PopoverView::Closed
                && !matches!(
                    target,
                    HoverTarget::PopItem(_)
                        | HoverTarget::Gear
                        | HoverTarget::Close
                        | HoverTarget::Minimize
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
                HoverTarget::Close => {
                    if self.snap.cfg.minimize_on_close {
                        self.hide_to_tray();
                    } else {
                        self.force_quit = true;
                        unsafe {
                            let _ = DestroyWindow(self.hwnd);
                        }
                    }
                }
                HoverTarget::PrimaryCta => {
                    if let Some(ref eng) = self.engine {
                        if self.snap.is_busy_launching() {
                            eng.cancel_launch();
                        } else if self.snap.auth_state == "UpdateRequired" && self.snap.ota_ready {
                            eng.install_ota();
                        } else if self.snap.is_licensed() || self.snap.is_trial_available() {
                            if !self.snap.is_active() {
                                eng.activate_preferred(false);
                            }
                        } else if self.snap.auth_state == "TrialExpired" {
                            open_url("https://cr1m.net/buy");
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
                    } else {
                        open_url("https://cr1m.net/buy");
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
                    60 => self.update_cfg(|c| c.display_pipeline = "AUTO".to_string()),
                    61 => self.update_cfg(|c| c.display_pipeline = "OS_UPGRADE".to_string()),
                    62 => self.update_cfg(|c| c.display_pipeline = "FLIP".to_string()),
                    70 => self.update_cfg(|c| c.pacer_mode = "AUTO".to_string()),
                    71 => self.update_cfg(|c| c.pacer_mode = "HYBRID".to_string()),
                    72 => self.update_cfg(|c| c.pacer_mode = "SPIN".to_string()),
                    // VRR segmented: [ 0=On("YES") | 1=Ask("ASK") | 2=Off("NO") ]
                    80 => self.update_cfg(|c| c.auto_vrr = "YES".to_string()),
                    81 => self.update_cfg(|c| c.auto_vrr = "ASK".to_string()),
                    82 => self.update_cfg(|c| c.auto_vrr = "NO".to_string()),
                    90 => {
                        let turning_on = !self.snap.cfg.classic_console_mode;
                        self.update_cfg(|c| c.classic_console_mode = !c.classic_console_mode);
                        if turning_on {
                            self.ui.popover = PopoverView::Closed;
                        }
                    }
                    _ => {}
                },
                HoverTarget::None => {}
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
            applied_chrome_key: (false, 0, 0, 0),
            applied_text_size: TextSize::Normal,
            tray: None,
            tray_menu: None,
            toast: None,
            task_bar_created_msg: taskbar_msg,
            wake_existing_msg: wake_msg,
            single_instance_mutex: Some(single_instance_mutex),
            last_toast_seq: 0,
            last_show_window_seq: 0,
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
                WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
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

            // Seed initial snapshot & center window cleanly at user's saved TextSize!
            st.snap = st
                .engine
                .as_ref()
                .map(|e| e.snapshot())
                .unwrap_or_default();
            let ts = st.current_text_size();
            st.applied_text_size = ts;
            let (win_w, win_h) = main_window_size(ts);
            let w_px = ((win_w * st.dpi as f32) / 96.0).round() as i32;
            let h_px = ((win_h * st.dpi as f32) / 96.0).round() as i32;
            let cx = wa.left + ((wa.right - wa.left) - w_px) / 2;
            let cy = wa.top + ((wa.bottom - wa.top) - h_px) / 2;
            let _ = SetWindowPos(hwnd, None, cx, cy, w_px, h_px, SWP_NOZORDER | SWP_NOACTIVATE);
            st.refresh_palette_and_size();
            st.update_tray_icon_and_tip();

            if !opts.start_minimized {
                let _ = ShowWindow(hwnd, SW_SHOW);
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
            WM_NCLBUTTONDBLCLK => LRESULT(0),
            WM_NCHITTEST => {
                let mut pt = POINT {
                    x: (lparam.0 & 0xFFFF) as i16 as i32,
                    y: ((lparam.0 >> 16) & 0xFFFF) as i16 as i32,
                };
                unsafe {
                    let _ = ScreenToClient(hwnd, &mut pt);
                }
                let x = pt.x as f32 * 96.0 / st.dpi as f32;
                let y = pt.y as f32 * 96.0 / st.dpi as f32;
                let lay = compute_main_layout(layout_flags_for(&st.snap));
                if st.ui.popover == PopoverView::Closed
                    && lay.titlebar.contains(x, y)
                    && !lay.gear_btn.contains(x, y)
                    && !lay.min_btn.contains(x, y)
                    && !lay.close_btn.contains(x, y)
                {
                    return LRESULT(HTCAPTION as isize);
                }
                LRESULT(HTCLIENT as isize)
            }
            WM_SETCURSOR => {
                if (lparam.0 & 0xFFFF) as u32 == HTCLIENT {
                    let cursor_id = match st.ui.hover {
                        HoverTarget::None => IDC_ARROW,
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
                let h = hit_test_main(x, y, &st.snap, st.ui.popover);
                if h != st.ui.hover {
                    st.ui.hover = h;
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_MOUSELEAVE_MSG => {
                st.tracking_leave = false;
                if st.ui.hover != HoverTarget::None {
                    st.ui.hover = HoverTarget::None;
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_LBUTTONUP => {
                let x = (lparam.0 & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
                st.handle_click(x, y);
                LRESULT(0)
            }
            WM_KEYDOWN => {
                let vk = wparam.0 as u16;
                if vk == VK_ESCAPE.0 && st.ui.popover != PopoverView::Closed {
                    st.ui.popover = match st.ui.popover {
                        PopoverView::Language | PopoverView::Advanced => PopoverView::Main,
                        _ => PopoverView::Closed,
                    };
                    st.invalidate_if_visible();
                    return LRESULT(0);
                }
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
                LRESULT(0)
            }
            WM_CHAR => {
                if st.ui.key_input.handle_char(wparam.0 as u32) == InputAction::Changed {
                    st.invalidate_if_visible();
                }
                LRESULT(0)
            }
            WM_KILLFOCUS => {
                st.set_key_input_focus(false);
                LRESULT(0)
            }
            WM_TIMER => {
                if wparam.0 == TIMER_CARET_BLINK {
                    if st.ui.key_input.blink_tick() {
                        st.invalidate_if_visible();
                    }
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
                // In NOTIFYICON_VERSION_4, wParam carries exact physical screen anchor coords!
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
                let ev = st
                    .tray
                    .as_mut()
                    .map(|t| t.click_state.on_tray_message(tray_msg, anchor))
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
                let (win_w, win_h) = main_window_size(st.current_text_size());
                let w_px = ((win_w * st.dpi as f32) / 96.0).round() as i32;
                let h_px = ((win_h * st.dpi as f32) / 96.0).round() as i32;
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
                if !st.force_quit && st.snap.cfg.minimize_on_close {
                    st.hide_to_tray();
                    return LRESULT(0);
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
                    PostQuitMessage(0);
                }
                LRESULT(0)
            }
            _ => unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) },
        }
    }
}
