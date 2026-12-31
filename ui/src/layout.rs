use windows::Win32::Graphics::Direct2D::Common::D2D_RECT_F;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum TextSize {
    Compact,
    #[default]
    Normal,
    Large,
}

impl TextSize {
    pub fn from_config(s: &str) -> Self {
        match s.trim().to_ascii_uppercase().as_str() {
            "COMPACT" => Self::Compact,
            "LARGE" => Self::Large,
            _ => Self::Normal,
        }
    }

    pub fn as_config_str(self) -> &'static str {
        match self {
            Self::Compact => "COMPACT",
            Self::Normal => "NORMAL",
            Self::Large => "LARGE",
        }
    }

    pub const fn font_scale(self) -> f32 {
        match self {
            Self::Compact => 0.90,
            Self::Normal => 1.00,
            Self::Large => 1.13,
        }
    }

    pub const fn ui_scale(self) -> f32 {
        match self {
            Self::Compact => 0.96,
            Self::Normal => 1.00,
            Self::Large => 1.09,
        }
    }
}

pub const BASE_MAIN_W: f32 = 424.0;
pub const BASE_MAIN_H: f32 = 520.0;
pub const BASE_POPOVER_W: f32 = 278.0;
pub const BASE_POPOVER_H: f32 = 436.0;
pub const BASE_TRAY_MENU_W: f32 = 264.0;
pub const BASE_TOAST_W: f32 = 316.0;
pub const BASE_TOAST_H: f32 = 72.0;

pub fn main_window_size(ts: TextSize) -> (f32, f32) {
    let s = ts.ui_scale();
    ((BASE_MAIN_W * s).round(), (BASE_MAIN_H * s).round())
}

pub fn popover_size(ts: TextSize) -> (f32, f32) {
    let s = ts.ui_scale();
    ((BASE_POPOVER_W * s).round(), (BASE_POPOVER_H * s).round())
}

pub fn tray_menu_width(ts: TextSize) -> f32 {
    (BASE_TRAY_MENU_W * ts.ui_scale()).round()
}

pub fn tray_menu_row_height(ts: TextSize) -> f32 {
    (34.0 * ts.ui_scale()).round()
}

pub fn toast_size(ts: TextSize) -> (f32, f32) {
    let s = ts.ui_scale();
    ((BASE_TOAST_W * s).round(), (BASE_TOAST_H * s).round())
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RectF {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

impl RectF {
    pub const fn new(x: f32, y: f32, w: f32, h: f32) -> Self {
        Self { x, y, w, h }
    }

    pub const fn right(self) -> f32 {
        self.x + self.w
    }

    pub const fn bottom(self) -> f32 {
        self.y + self.h
    }

    pub const fn center_x(self) -> f32 {
        self.x + self.w * 0.5
    }

    pub const fn center_y(self) -> f32 {
        self.y + self.h * 0.5
    }

    pub fn contains(self, px: f32, py: f32) -> bool {
        px >= self.x && px <= self.right() && py >= self.y && py <= self.bottom()
    }

    pub const fn inset(self, dx: f32, dy: f32) -> Self {
        Self {
            x: self.x + dx,
            y: self.y + dy,
            w: self.w - 2.0 * dx,
            h: self.h - 2.0 * dy,
        }
    }

    pub const fn to_d2d(self) -> D2D_RECT_F {
        D2D_RECT_F {
            left: self.x,
            top: self.y,
            right: self.x + self.w,
            bottom: self.y + self.h,
        }
    }

    pub const fn to_d2d_hairline(self) -> D2D_RECT_F {
        D2D_RECT_F {
            left: self.x + 0.5,
            top: self.y + 0.5,
            right: self.x + self.w - 0.5,
            bottom: self.y + self.h - 0.5,
        }
    }
}

#[derive(Debug, Clone, Copy)]
pub struct ClientTileRects {
    pub store: &'static str,
    pub tile: RectF,
    pub star_hit: RectF,
}

#[derive(Debug, Clone, Copy)]
pub struct MainLayout {
    pub win_w: f32,
    pub win_h: f32,
    pub titlebar: RectF,
    pub gear_btn: RectF,
    pub min_btn: RectF,
    pub max_btn: RectF,
    pub close_btn: RectF,
    pub logo_box: RectF,
    pub status_pill: Option<RectF>,
    pub primary_cta: RectF,
    pub relaunch_btn: Option<RectF>,
    pub key_strip: Option<RectF>,
    pub key_input: Option<RectF>,
    pub key_unlock_btn: Option<RectF>,
    pub key_error_line: Option<RectF>,
    pub banner: Option<RectF>,
    pub banner_primary_btn: Option<RectF>,
    pub banner_secondary_btn: Option<RectF>,
    pub section_head: RectF,
    pub tiles: [ClientTileRects; 3],
    pub footer: RectF,
    pub lic_pill: RectF,
    pub policies_link: RectF,
    pub ota_pill: Option<RectF>,
}

#[derive(Debug, Clone, Copy)]
pub struct LayoutFlags {
    pub text_size: TextSize,
    pub show_status_pill: bool,
    pub show_relaunch_btn: bool,
    pub show_key_strip: bool,
    pub show_key_error: bool,
    pub show_banner: bool,
    pub banner_has_primary: bool,
    pub banner_has_secondary: bool,
    pub show_ota_pill: bool,
    pub is_rtl: bool,
}

pub fn compute_titlebar_controls(
    win_w: f32,
    ts: TextSize,
) -> (RectF, RectF, RectF, RectF, RectF) {
    let s = ts.ui_scale();
    let tb_h = (48.0 * s).round();
    let titlebar = RectF::new(0.0, 0.0, win_w, tb_h);
    let btn_sz = (32.0 * s).round();
    let gap = (4.0 * s).round();
    let btn_y = ((tb_h - btn_sz) * 0.5).round();
    let close_btn = RectF::new(win_w - (14.0 * s).round() - btn_sz, btn_y, btn_sz, btn_sz);
    let max_btn = RectF::new(close_btn.x - gap - btn_sz, btn_y, btn_sz, btn_sz);
    let min_btn = RectF::new(max_btn.x - gap - btn_sz, btn_y, btn_sz, btn_sz);
    let gear_btn = RectF::new(min_btn.x - gap - btn_sz, btn_y, btn_sz, btn_sz);
    (titlebar, gear_btn, min_btn, max_btn, close_btn)
}

pub fn compute_main_layout(raw_win_w: f32, raw_win_h: f32, flags: LayoutFlags) -> MainLayout {
    let s = flags.text_size.ui_scale();
    let (min_w, min_h) = main_window_size(flags.text_size);
    let win_w = raw_win_w.max(min_w).round();
    let win_h = raw_win_h.max(min_h).round();
    let extra_h = (win_h - min_h).max(0.0);

    // Integrated Titlebar: Gear / Minimize / Maximize / Close
    let (titlebar, gear_btn, min_btn, max_btn, close_btn) =
        compute_titlebar_controls(win_w, flags.text_size);
    let tb_h = titlebar.h;

    // Fluid centered content column (scales smoothly when user widens/maximizes window)
    let pad_x = (22.0 * s).round();
    let content_w = (win_w - 2.0 * pad_x).min((680.0 * s).round());
    let content_x = ((win_w - content_w) * 0.5).round();

    // Fixed quiet bottom zones (footer + clients section)
    let footer_h = (48.0 * s).round();
    let footer = RectF::new(0.0, win_h - footer_h, win_w, footer_h);
    let tile_h = (92.0 * s).round();
    let tiles_bottom_gap = ((16.0 * s) + (extra_h * 0.14).min(36.0 * s)).round();
    let tiles_y = footer.y - tiles_bottom_gap - tile_h;
    let head_h = (20.0 * s).round();
    let section_head = RectF::new(
        content_x + (2.0 * s).round(),
        tiles_y - head_h - (8.0 * s).round(),
        content_w - (4.0 * s).round(),
        head_h,
    );

    let tile_gap = (10.0 * s).round();
    let tile_w = ((content_w - 2.0 * tile_gap) / 3.0).floor();
    let stores = ["MSSTORE", "STEAM", "WGC"];
    let mut tiles = [ClientTileRects {
        store: "MSSTORE",
        tile: RectF::new(0.0, 0.0, 0.0, 0.0),
        star_hit: RectF::new(0.0, 0.0, 0.0, 0.0),
    }; 3];
    let star_hit_sz = (30.0 * s).round();
    for i in 0..3 {
        let tx = content_x + i as f32 * (tile_w + tile_gap);
        let tile = RectF::new(tx, tiles_y, tile_w, tile_h);
        let star_hit = if flags.is_rtl {
            RectF::new(tile.x, tile.y, star_hit_sz, star_hit_sz)
        } else {
            RectF::new(tile.right() - star_hit_sz, tile.y, star_hit_sz, star_hit_sz)
        };
        tiles[i] = ClientTileRects {
            store: stores[i],
            tile,
            star_hit,
        };
    }

    // Dynamic Hero + Optional Status Pill + Key Strip + Banner vertical geometry
    let compact_mode = flags.show_key_strip || flags.show_banner;
    let extra_tight = flags.show_key_strip && (flags.show_key_error || flags.show_banner);

    let logo_h = if extra_tight {
        (56.0 * s).round()
    } else if compact_mode {
        (68.0 * s).round()
    } else if !flags.show_status_pill {
        (82.0 * s).round()
    } else {
        (74.0 * s).round()
    };
    let logo_w = (logo_h * (720.0 / 304.0)).round();
    let top_slack = (extra_h * 0.28).min(96.0 * s).round();
    let logo_y = if extra_tight {
        tb_h + (2.0 * s).round() + top_slack
    } else if compact_mode {
        tb_h + (8.0 * s).round() + top_slack
    } else if !flags.show_status_pill {
        tb_h + (26.0 * s).round() + top_slack
    } else {
        tb_h + (14.0 * s).round() + top_slack
    };
    let logo_box = RectF::new(((win_w - logo_w) * 0.5).round(), logo_y, logo_w, logo_h);

    let mut cursor_y = logo_box.bottom();

    let status_pill = if flags.show_status_pill {
        let pill_gap = if extra_tight {
            (8.0 * s).round()
        } else if compact_mode {
            (10.0 * s).round()
        } else {
            (14.0 * s).round()
        };
        let pill_h = (32.0 * s).round();
        let pill = RectF::new(
            content_x + (24.0 * s).round(),
            cursor_y + pill_gap,
            (content_w - (48.0 * s).round()).max(160.0 * s),
            pill_h,
        );
        cursor_y = pill.bottom();
        Some(pill)
    } else {
        None
    };

    let cta_gap = if extra_tight {
        (10.0 * s).round()
    } else if compact_mode {
        (14.0 * s).round()
    } else if !flags.show_status_pill {
        (26.0 * s).round()
    } else {
        (16.0 * s).round()
    };
    let cta_y = cursor_y + cta_gap;
    let cta_h = if extra_tight {
        (48.0 * s).round()
    } else {
        (56.0 * s).round()
    };
    let cta_inset = (2.0 * s).round();
    let cta_x = content_x + cta_inset;
    let cta_w = content_w - 2.0 * cta_inset;
    let (primary_cta, relaunch_btn) = if flags.show_relaunch_btn {
        let btn_w = cta_h;
        let gap = (10.0 * s).round();
        let main_w = cta_w - btn_w - gap;
        (
            RectF::new(cta_x, cta_y, main_w, cta_h),
            Some(RectF::new(cta_x + main_w + gap, cta_y, btn_w, cta_h)),
        )
    } else {
        (RectF::new(cta_x, cta_y, cta_w, cta_h), None)
    };
    cursor_y = primary_cta.bottom();

    let (key_strip, key_input, key_unlock_btn) = if flags.show_key_strip {
        let strip_gap = if extra_tight {
            (8.0 * s).round()
        } else {
            (12.0 * s).round()
        };
        let strip_y = cursor_y + strip_gap;
        let strip_h = if extra_tight {
            (38.0 * s).round()
        } else {
            (42.0 * s).round()
        };
        let strip = RectF::new(content_x, strip_y, content_w, strip_h);
        let unlock_w = (88.0 * s).round();
        let unlock = RectF::new(
            strip.right() - (5.0 * s).round() - unlock_w,
            strip.y + (5.0 * s).round(),
            unlock_w,
            strip_h - (10.0 * s).round(),
        );
        let input = RectF::new(
            strip.x + (12.0 * s).round(),
            strip.y + (4.0 * s).round(),
            unlock.x - (strip.x + (12.0 * s).round()) - (6.0 * s).round(),
            strip_h - (8.0 * s).round(),
        );
        cursor_y = strip.bottom();
        (Some(strip), Some(input), Some(unlock))
    } else {
        (None, None, None)
    };

    let key_error_line = if flags.show_key_strip && flags.show_key_error {
        let r = RectF::new(
            content_x + (4.0 * s).round(),
            cursor_y + (4.0 * s).round(),
            content_w - (8.0 * s).round(),
            (18.0 * s).round(),
        );
        cursor_y = r.bottom();
        Some(r)
    } else {
        None
    };

    let (banner, banner_primary_btn, banner_secondary_btn) = if flags.show_banner {
        let max_bottom = section_head.y - (8.0 * s).round();
        let ban_gap = if extra_tight {
            (6.0 * s).round()
        } else {
            (10.0 * s).round()
        };
        let ban_y = cursor_y + ban_gap;
        let ban_h = (max_bottom - ban_y).clamp((30.0 * s).round(), (38.0 * s).round());
        let ban = RectF::new(content_x, ban_y, content_w, ban_h);
        let sec_w = if flags.banner_has_secondary {
            (68.0 * s).round()
        } else {
            (26.0 * s).round()
        };
        let (pri_btn, sec_btn) = if flags.is_rtl {
            let sb = RectF::new(
                ban.x + (6.0 * s).round(),
                ban.y + (5.0 * s).round(),
                sec_w,
                ban_h - (10.0 * s).round(),
            );
            let pb = if flags.banner_has_primary {
                let pri_w = (76.0 * s).round();
                Some(RectF::new(
                    sb.right() + (6.0 * s).round(),
                    ban.y + (5.0 * s).round(),
                    pri_w,
                    ban_h - (10.0 * s).round(),
                ))
            } else {
                None
            };
            (pb, sb)
        } else {
            let sb = RectF::new(
                ban.right() - (6.0 * s).round() - sec_w,
                ban.y + (5.0 * s).round(),
                sec_w,
                ban_h - (10.0 * s).round(),
            );
            let pb = if flags.banner_has_primary {
                let pri_w = (76.0 * s).round();
                Some(RectF::new(
                    sb.x - (6.0 * s).round() - pri_w,
                    ban.y + (5.0 * s).round(),
                    pri_w,
                    ban_h - (10.0 * s).round(),
                ))
            } else {
                None
            };
            (pb, sb)
        };
        (Some(ban), pri_btn, Some(sec_btn))
    } else {
        (None, None, None)
    };

    // Quiet Footer: License Pill + Policies & Support Link + Optional OTA Pill
    let lic_w = (126.0 * s).round();
    let lic_h = (26.0 * s).round();
    let lic_y = footer.y + ((footer_h - lic_h) * 0.5).round();
    let margin_x = (22.0 * s).round();
    let pol_w = (124.0 * s).round();
    let ota_w = (80.0 * s).round();
    let pill_gap = (8.0 * s).round();

    let (lic_pill, policies_link, ota_pill) = if flags.is_rtl {
        let lic = RectF::new(win_w - margin_x - lic_w, lic_y, lic_w, lic_h);
        let ota = if flags.show_ota_pill {
            Some(RectF::new(margin_x, lic_y, ota_w, lic_h))
        } else {
            None
        };
        let pol_x = if let Some(o) = ota {
            o.right() + pill_gap
        } else {
            margin_x
        };
        let pol = RectF::new(pol_x, lic_y, pol_w, lic_h);
        (lic, pol, ota)
    } else {
        let lic = RectF::new(margin_x, lic_y, lic_w, lic_h);
        let ota = if flags.show_ota_pill {
            Some(RectF::new(win_w - margin_x - ota_w, lic_y, ota_w, lic_h))
        } else {
            None
        };
        let pol_right = if let Some(o) = ota {
            o.x - pill_gap
        } else {
            win_w - margin_x
        };
        let pol = RectF::new(pol_right - pol_w, lic_y, pol_w, lic_h);
        (lic, pol, ota)
    };

    MainLayout {
        win_w,
        win_h,
        titlebar,
        gear_btn,
        min_btn,
        max_btn,
        close_btn,
        logo_box,
        status_pill,
        primary_cta,
        relaunch_btn,
        key_strip,
        key_input,
        key_unlock_btn,
        key_error_line,
        banner,
        banner_primary_btn,
        banner_secondary_btn,
        section_head,
        tiles,
        footer,
        lic_pill,
        policies_link,
        ota_pill,
    }
}

#[derive(Debug, Clone, Copy)]
pub struct SupportPoliciesLayout {
    pub win_w: f32,
    pub win_h: f32,
    pub titlebar: RectF,
    pub gear_btn: RectF,
    pub min_btn: RectF,
    pub max_btn: RectF,
    pub close_btn: RectF,
    pub back_btn: RectF,
    pub header_title: RectF,
    pub support_card: RectF,
    pub support_divider_y: f32,
    pub email_rect: RectF,
    pub copy_email_btn: RectF,
    pub email_btn: RectF,
    pub quick_links: [RectF; 4], // cr1m.net, Recover Key, GitHub, Ko-fi
    pub tabs: [RectF; 4],
    pub scroll_viewport: RectF,
    pub scrollbar_track: RectF,
    pub content_rect: RectF,
    pub doc_footer_url: RectF,
    pub open_full_page_btn: RectF,
}

pub fn compute_support_policies_layout(
    raw_win_w: f32,
    raw_win_h: f32,
    ts: TextSize,
    is_rtl: bool,
) -> SupportPoliciesLayout {
    let s = ts.ui_scale();
    let (min_w, min_h) = main_window_size(ts);
    let win_w = raw_win_w.max(min_w).round();
    let win_h = raw_win_h.max(min_h).round();

    let (titlebar, gear_btn, min_btn, max_btn, close_btn) = compute_titlebar_controls(win_w, ts);

    let pad_x = (20.0 * s).round();
    let content_w = (win_w - 2.0 * pad_x).min((860.0 * s).round());
    let content_x = ((win_w - content_w) * 0.5).round();

    // Header row: Back button + Title
    let hdr_y = titlebar.bottom() + (2.0 * s).round();
    let hdr_h = (32.0 * s).round();
    let back_w = (74.0 * s).round();
    let (back_btn, header_title) = if is_rtl {
        let back = RectF::new(content_x + content_w - back_w, hdr_y, back_w, hdr_h);
        let title = RectF::new(content_x, hdr_y, content_w - back_w - (10.0 * s).round(), hdr_h);
        (back, title)
    } else {
        let back = RectF::new(content_x, hdr_y, back_w, hdr_h);
        let title = RectF::new(
            back.right() + (10.0 * s).round(),
            hdr_y,
            content_w - back_w - (10.0 * s).round(),
            hdr_h,
        );
        (back, title)
    };

    // Unified Support & Quick Links Card:
    // Row 1: Direct Support email + Copy Email + Email buttons
    // Divider
    // Row 2: 4 Quick Link pills (cr1m.net, Recover Key, GitHub, Ko-fi)
    let card_y = hdr_y + hdr_h + (10.0 * s).round();
    let wide_card = content_w >= (540.0 * s);
    let pad_in = (12.0 * s).round();
    let top_row_h = if wide_card {
        (44.0 * s).round()
    } else {
        (40.0 * s).round()
    };
    let bot_row_h = (38.0 * s).round();
    let card_h = top_row_h + bot_row_h;
    let support_card = RectF::new(content_x, card_y, content_w, card_h);
    let support_divider_y = support_card.y + top_row_h;

    let btn_h = (26.0 * s).round();
    let btn_gap = (6.0 * s).round();
    let top_by = support_card.y + ((top_row_h - btn_h) * 0.5).round();
    let w_copy = if wide_card { (94.0 * s).round() } else { (84.0 * s).round() };
    let w_mail = if wide_card { (74.0 * s).round() } else { (64.0 * s).round() };

    let (email_rect, copy_email_btn, email_btn) = if is_rtl {
        let b_mail = RectF::new(support_card.x + pad_in, top_by, w_mail, btn_h);
        let b_copy = RectF::new(b_mail.right() + btn_gap, top_by, w_copy, btn_h);
        let em_x = b_copy.right() + (10.0 * s).round();
        let em = RectF::new(
            em_x,
            support_card.y + (4.0 * s).round(),
            (support_card.right() - pad_in - em_x).max(90.0 * s),
            top_row_h - (8.0 * s).round(),
        );
        (em, b_copy, b_mail)
    } else {
        let b_mail = RectF::new(support_card.right() - pad_in - w_mail, top_by, w_mail, btn_h);
        let b_copy = RectF::new(b_mail.x - btn_gap - w_copy, top_by, w_copy, btn_h);
        let em_x = support_card.x + pad_in;
        let em = RectF::new(
            em_x,
            support_card.y + (4.0 * s).round(),
            (b_copy.x - em_x - (10.0 * s).round()).max(90.0 * s),
            top_row_h - (8.0 * s).round(),
        );
        (em, b_copy, b_mail)
    };

    // Row 2: 4 equal quick link pills (mirrored right-to-left in Arabic RTL)
    let ql_h = (24.0 * s).round();
    let ql_y = support_divider_y + ((bot_row_h - ql_h) * 0.5).round();
    let ql_gap = (6.0 * s).round();
    let ql_usable = support_card.w - 2.0 * pad_in - 3.0 * ql_gap;
    let ql_w = (ql_usable / 4.0).floor();
    let mut raw_ql = [RectF::new(0.0, 0.0, 0.0, 0.0); 4];
    for (i, slot) in raw_ql.iter_mut().enumerate() {
        let x = support_card.x + pad_in + i as f32 * (ql_w + ql_gap);
        let w = if i == 3 {
            support_card.right() - pad_in - x
        } else {
            ql_w
        };
        *slot = RectF::new(x, ql_y, w, ql_h);
    }
    let quick_links = if is_rtl {
        [raw_ql[3], raw_ql[2], raw_ql[1], raw_ql[0]]
    } else {
        raw_ql
    };

    // 4 Policy Tabs (mirrored right-to-left for Arabic RTL)
    let tabs_y = support_card.bottom() + (10.0 * s).round();
    let tabs_h = (32.0 * s).round();
    let tabs_container = RectF::new(content_x, tabs_y, content_w, tabs_h);
    let raw_tabs = split_seg_4(tabs_container);
    let tabs = if is_rtl {
        [raw_tabs[3], raw_tabs[2], raw_tabs[1], raw_tabs[0]]
    } else {
        raw_tabs
    };

    // Bottom Action Bar: Canonical URL + "Open Full Page on cr1m.net" button
    let foot_h = (30.0 * s).round();
    let foot_bottom_margin = (12.0 * s).round();
    let foot_y = win_h - foot_bottom_margin - foot_h;
    let open_w = if wide_card {
        (206.0 * s).round()
    } else {
        (146.0 * s).round()
    };
    let (doc_footer_url, open_full_page_btn) = if is_rtl {
        let btn = RectF::new(content_x, foot_y, open_w, foot_h);
        let url = RectF::new(
            btn.right() + (10.0 * s).round(),
            foot_y,
            (content_x + content_w - (btn.right() + (10.0 * s).round())).max(80.0 * s),
            foot_h,
        );
        (url, btn)
    } else {
        let btn = RectF::new(content_x + content_w - open_w, foot_y, open_w, foot_h);
        let url = RectF::new(
            content_x,
            foot_y,
            (btn.x - content_x - (10.0 * s).round()).max(80.0 * s),
            foot_h,
        );
        (url, btn)
    };

    // Scrollable Document Viewport + Thin Scrollbar
    let vp_y = tabs_container.bottom() + (10.0 * s).round();
    let vp_gap_bottom = (10.0 * s).round();
    let vp_h = (foot_y - vp_gap_bottom - vp_y).max(120.0 * s);
    let scroll_viewport = RectF::new(content_x, vp_y, content_w, vp_h);

    let sb_w = (6.0 * s).round();
    let sb_inset = (8.0 * s).round();
    let (scrollbar_track, content_rect) = if is_rtl {
        let sb = RectF::new(
            scroll_viewport.x + sb_inset,
            scroll_viewport.y + sb_inset,
            sb_w,
            scroll_viewport.h - 2.0 * sb_inset,
        );
        let cr = RectF::new(
            sb.right() + (10.0 * s).round(),
            scroll_viewport.y + (10.0 * s).round(),
            scroll_viewport.w - sb_w - (28.0 * s).round(),
            scroll_viewport.h - (20.0 * s).round(),
        );
        (sb, cr)
    } else {
        let sb = RectF::new(
            scroll_viewport.right() - sb_inset - sb_w,
            scroll_viewport.y + sb_inset,
            sb_w,
            scroll_viewport.h - 2.0 * sb_inset,
        );
        let cr = RectF::new(
            scroll_viewport.x + (14.0 * s).round(),
            scroll_viewport.y + (10.0 * s).round(),
            sb.x - (scroll_viewport.x + (24.0 * s).round()),
            scroll_viewport.h - (20.0 * s).round(),
        );
        (sb, cr)
    };

    SupportPoliciesLayout {
        win_w,
        win_h,
        titlebar,
        gear_btn,
        min_btn,
        max_btn,
        close_btn,
        back_btn,
        header_title,
        support_card,
        support_divider_y,
        email_rect,
        copy_email_btn,
        email_btn,
        quick_links,
        tabs,
        scroll_viewport,
        scrollbar_track,
        content_rect,
        doc_footer_url,
        open_full_page_btn,
    }
}

#[derive(Debug, Clone, Copy)]
pub struct PopoverMainLayout {
    pub card: RectF,
    pub theme_seg: [RectF; 3],     // Auto, Dark, Light
    pub text_size_seg: [RectF; 3], // Compact, Normal, Large
    pub lang_row: RectF,
    pub tray_left_row: RectF,
    pub tray_left_toggle: RectF,
    pub min_close_row: RectF,
    pub min_close_toggle: RectF,
    pub startup_row: RectF,
    pub startup_toggle: RectF,
    pub advanced_row: RectF,
    pub support_row: RectF,
}

#[derive(Debug, Clone, Copy)]
pub struct PopoverLangLayout {
    pub card: RectF,
    pub back_row: RectF,
    pub lang_rows: [RectF; 7], // Auto, EN, RU, FR, TR, AR, PL
}

#[derive(Debug, Clone, Copy)]
pub struct PopoverAdvLayout {
    pub card: RectF,
    pub back_row: RectF,
    pub fps_seg: [RectF; 5],      // Auto, 120, 144, 154, 225
    pub pipeline_seg: [RectF; 3], // Auto, OS Flip, DX11
    pub pacer_seg: [RectF; 3],    // Auto, Hybrid, Spin
    pub vrr_enable_btn: RectF,    // Left action pill when Windows VRR / GPU VRR is Off
    pub vrr_gpu_btn: RectF,       // Right action pill (or full-width pill when VRR is On)
    pub vrr_gpu_full_btn: RectF,  // Full-width GPU Panel open pill when VRR is already On
    pub classic_cmd_row: RectF,
    pub classic_cmd_toggle: RectF,
}

pub fn popover_card_rect(win_w: f32, win_h: f32, ts: TextSize) -> RectF {
    let s = ts.ui_scale();
    let (min_w, min_h) = main_window_size(ts);
    let eff_w = win_w.max(min_w);
    let eff_h = win_h.max(min_h);
    let (pw, ph) = popover_size(ts);
    let x = (eff_w - (14.0 * s).round() - pw).max((10.0 * s).round());
    let y = (46.0 * s).round().min((eff_h - ph - 8.0).max(40.0 * s));
    RectF::new(x, y, pw, ph)
}

fn split_seg_3(container: RectF) -> [RectF; 3] {
    let inner = container.inset(3.0, 3.0);
    let gap = 3.0;
    let w = (inner.w - 2.0 * gap) / 3.0;
    [
        RectF::new(inner.x, inner.y, w, inner.h),
        RectF::new(inner.x + w + gap, inner.y, w, inner.h),
        RectF::new(inner.x + 2.0 * (w + gap), inner.y, w, inner.h),
    ]
}

fn split_seg_4(container: RectF) -> [RectF; 4] {
    let inner = container.inset(3.0, 3.0);
    let gap = 2.5;
    let w = (inner.w - 3.0 * gap) / 4.0;
    [
        RectF::new(inner.x, inner.y, w, inner.h),
        RectF::new(inner.x + (w + gap), inner.y, w, inner.h),
        RectF::new(inner.x + 2.0 * (w + gap), inner.y, w, inner.h),
        RectF::new(inner.x + 3.0 * (w + gap), inner.y, w, inner.h),
    ]
}

fn split_seg_5(container: RectF) -> [RectF; 5] {
    let inner = container.inset(3.0, 3.0);
    let gap = 2.0;
    let w = (inner.w - 4.0 * gap) / 5.0;
    [
        RectF::new(inner.x, inner.y, w, inner.h),
        RectF::new(inner.x + (w + gap), inner.y, w, inner.h),
        RectF::new(inner.x + 2.0 * (w + gap), inner.y, w, inner.h),
        RectF::new(inner.x + 3.0 * (w + gap), inner.y, w, inner.h),
        RectF::new(inner.x + 4.0 * (w + gap), inner.y, w, inner.h),
    ]
}

pub fn compute_popover_main_layout(win_w: f32, win_h: f32, ts: TextSize) -> PopoverMainLayout {
    let s = ts.ui_scale();
    let card = popover_card_rect(win_w, win_h, ts);
    let ix = card.x + (14.0 * s).round();
    let iw = card.w - (28.0 * s).round();

    let seg_h = (30.0 * s).round();
    let theme_track = RectF::new(ix, card.y + (30.0 * s).round(), iw, seg_h);
    let text_track = RectF::new(ix, card.y + (86.0 * s).round(), iw, seg_h);

    let lang_row = RectF::new(ix, card.y + (128.0 * s).round(), iw, (34.0 * s).round());

    let tog_w = (34.0 * s).round();
    let tog_h = (20.0 * s).round();
    let row_h = (36.0 * s).round();
    let make_row = |y: f32| -> (RectF, RectF) {
        let row = RectF::new(ix, y, iw, row_h);
        let tog = RectF::new(
            row.right() - tog_w,
            row.y + ((row_h - tog_h) * 0.5).round(),
            tog_w,
            tog_h,
        );
        (row, tog)
    };

    let (tray_left_row, tray_left_toggle) = make_row(card.y + (176.0 * s).round());
    let (min_close_row, min_close_toggle) = make_row(card.y + (220.0 * s).round());
    let (startup_row, startup_toggle) = make_row(card.y + (264.0 * s).round());
    let advanced_row = RectF::new(ix, card.y + (316.0 * s).round(), iw, (42.0 * s).round());
    let support_row = RectF::new(ix, card.y + (370.0 * s).round(), iw, (46.0 * s).round());

    PopoverMainLayout {
        card,
        theme_seg: split_seg_3(theme_track),
        text_size_seg: split_seg_3(text_track),
        lang_row,
        tray_left_row,
        tray_left_toggle,
        min_close_row,
        min_close_toggle,
        startup_row,
        startup_toggle,
        advanced_row,
        support_row,
    }
}

pub fn compute_popover_lang_layout(win_w: f32, win_h: f32, ts: TextSize) -> PopoverLangLayout {
    let s = ts.ui_scale();
    let card = popover_card_rect(win_w, win_h, ts);
    let ix = card.x + (14.0 * s).round();
    let iw = card.w - (28.0 * s).round();

    let back_row = RectF::new(ix - 4.0, card.y + (12.0 * s).round(), iw + 8.0, (28.0 * s).round());
    let mut lang_rows = [RectF::new(0.0, 0.0, 0.0, 0.0); 7];
    let start_y = card.y + (50.0 * s).round();
    let row_h = (48.0 * s).round();
    let gap = (5.0 * s).round();
    for (i, slot) in lang_rows.iter_mut().enumerate() {
        *slot = RectF::new(ix, start_y + i as f32 * (row_h + gap), iw, row_h);
    }

    PopoverLangLayout {
        card,
        back_row,
        lang_rows,
    }
}

pub fn compute_popover_adv_layout(win_w: f32, win_h: f32, ts: TextSize) -> PopoverAdvLayout {
    let s = ts.ui_scale();
    let card = popover_card_rect(win_w, win_h, ts);
    let ix = card.x + (14.0 * s).round();
    let iw = card.w - (28.0 * s).round();

    let back_row = RectF::new(ix - 4.0, card.y + (12.0 * s).round(), iw + 8.0, (28.0 * s).round());
    let seg_h = (28.0 * s).round();
    let fps_track = RectF::new(ix, card.y + (68.0 * s).round(), iw, seg_h);

    let pipe_track = RectF::new(ix, card.y + (146.0 * s).round(), iw, seg_h);
    let pacer_track = RectF::new(ix, card.y + (206.0 * s).round(), iw, seg_h);

    // Windows VRR & GPU Quick Actions Row (clean vertical rhythm across 436px card)
    let vrr_btn_y = card.y + (286.0 * s).round();
    let vrr_btn_h = (32.0 * s).round();
    let btn_gap = (8.0 * s).round();
    let half_w = ((iw - btn_gap) * 0.5).floor();
    let vrr_enable_btn = RectF::new(ix, vrr_btn_y, half_w, vrr_btn_h);
    let vrr_gpu_btn = RectF::new(ix + half_w + btn_gap, vrr_btn_y, iw - half_w - btn_gap, vrr_btn_h);
    let vrr_gpu_full_btn = RectF::new(ix, vrr_btn_y, iw, vrr_btn_h);

    let tog_w = (34.0 * s).round();
    let tog_h = (20.0 * s).round();
    let classic_cmd_row = RectF::new(ix, card.y + (356.0 * s).round(), iw, (52.0 * s).round());
    let classic_cmd_toggle = RectF::new(
        classic_cmd_row.right() - tog_w,
        classic_cmd_row.y + ((classic_cmd_row.h - tog_h) * 0.5).round(),
        tog_w,
        tog_h,
    );

    PopoverAdvLayout {
        card,
        back_row,
        fps_seg: split_seg_5(fps_track),
        pipeline_seg: split_seg_3(pipe_track),
        pacer_seg: split_seg_3(pacer_track),
        vrr_enable_btn,
        vrr_gpu_btn,
        vrr_gpu_full_btn,
        classic_cmd_row,
        classic_cmd_toggle,
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ScreenRect {
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
}

pub fn compute_tray_menu_placement(
    anchor_x: i32,
    anchor_y: i32,
    menu_w_px: i32,
    menu_h_px: i32,
    work_area: ScreenRect,
    margin_px: i32,
) -> (i32, i32) {
    let mut x = anchor_x - menu_w_px + 24;
    let mut y = anchor_y - menu_h_px - margin_px;

    if y < work_area.top + margin_px {
        y = anchor_y + margin_px;
    }
    if x + menu_w_px > work_area.right - margin_px {
        x = work_area.right - margin_px - menu_w_px;
    }
    if x < work_area.left + margin_px {
        x = work_area.left + margin_px;
    }
    if y + menu_h_px > work_area.bottom - margin_px {
        y = work_area.bottom - margin_px - menu_h_px;
    }
    (x, y)
}

pub fn compute_corner_toast_placement(
    toast_w_px: i32,
    toast_h_px: i32,
    work_area: ScreenRect,
    margin_px: i32,
) -> (i32, i32) {
    let x = (work_area.right - margin_px - toast_w_px).max(work_area.left + margin_px);
    let y = (work_area.bottom - margin_px - toast_h_px).max(work_area.top + margin_px);
    (x, y)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn main_layout_zero_vertical_overlap_all_scales_and_sizes() {
        for ts in [TextSize::Compact, TextSize::Normal, TextSize::Large] {
            let (min_w, min_h) = main_window_size(ts);
            for (win_w, win_h) in [(min_w, min_h), (640.0, 620.0), (1280.0, 800.0)] {
                let cases = [
                    LayoutFlags {
                        text_size: ts,
                        show_status_pill: false,
                        show_relaunch_btn: false,
                        show_key_strip: false,
                        show_key_error: false,
                        show_banner: false,
                        banner_has_primary: false,
                        banner_has_secondary: false,
                        show_ota_pill: false,
                        is_rtl: false,
                    },
                    LayoutFlags {
                        text_size: ts,
                        show_status_pill: false,
                        show_relaunch_btn: true,
                        show_key_strip: false,
                        show_key_error: false,
                        show_banner: true,
                        banner_has_primary: true,
                        banner_has_secondary: true,
                        show_ota_pill: true,
                        is_rtl: false,
                    },
                    LayoutFlags {
                        text_size: ts,
                        show_status_pill: true,
                        show_relaunch_btn: false,
                        show_key_strip: true,
                        show_key_error: true,
                        show_banner: true,
                        banner_has_primary: true,
                        banner_has_secondary: true,
                        show_ota_pill: true,
                        is_rtl: true,
                    },
                ];

                for flags in cases {
                    let l = compute_main_layout(win_w, win_h, flags);
                    assert!(l.gear_btn.right() < l.min_btn.x);
                    assert!(l.min_btn.right() < l.max_btn.x);
                    assert!(l.max_btn.right() < l.close_btn.x);
                    assert!(l.logo_box.y >= l.titlebar.bottom());
                    if let Some(sp) = l.status_pill {
                        assert!(sp.y >= l.logo_box.bottom() + 6.0);
                        assert!(l.primary_cta.y >= sp.bottom() + 8.0);
                    } else {
                        assert!(l.primary_cta.y >= l.logo_box.bottom() + 8.0);
                    }
                    if let Some(ks) = l.key_strip {
                        assert!(ks.y >= l.primary_cta.bottom() + 6.0);
                        assert!(ks.bottom() <= l.section_head.y - 4.0);
                    }
                    if let Some(ke) = l.key_error_line {
                        assert!(ke.y >= l.key_strip.unwrap().bottom() + 2.0);
                        assert!(ke.bottom() <= l.section_head.y - 4.0);
                    }
                    if let Some(b) = l.banner {
                        assert!(b.bottom() <= l.section_head.y - 4.0);
                        if let (Some(pb), Some(sb)) = (l.banner_primary_btn, l.banner_secondary_btn) {
                            if flags.is_rtl {
                                assert!(sb.right() < pb.x);
                                assert!(sb.x >= b.x);
                            } else {
                                assert!(pb.right() < sb.x);
                                assert!(sb.right() <= b.right());
                            }
                        }
                    }
                    for item in &l.tiles {
                        if flags.is_rtl {
                            assert!((item.star_hit.x - item.tile.x).abs() < 0.5);
                        } else {
                            assert!((item.star_hit.right() - item.tile.right()).abs() < 0.5);
                        }
                    }
                    assert!(l.tiles[0].tile.bottom() <= l.footer.y - 10.0);
                    assert!(l.lic_pill.x >= 0.0 && l.lic_pill.right() <= l.win_w);
                    assert!(l.policies_link.x >= 0.0 && l.policies_link.right() <= l.win_w);
                    if flags.is_rtl {
                        assert!(l.policies_link.right() + 4.0 <= l.lic_pill.x);
                        if let Some(ota) = l.ota_pill {
                            assert!(ota.right() + 4.0 <= l.policies_link.x);
                        }
                    } else {
                        assert!(l.lic_pill.right() + 4.0 <= l.policies_link.x);
                        if let Some(ota) = l.ota_pill {
                            assert!(l.policies_link.right() + 4.0 <= ota.x);
                        }
                    }
                }
            }
        }
    }

    #[test]
    fn support_policies_layout_fits_all_scales_and_sizes() {
        for ts in [TextSize::Compact, TextSize::Normal, TextSize::Large] {
            let (min_w, min_h) = main_window_size(ts);
            for (win_w, win_h) in [(min_w, min_h), (640.0, 620.0), (1280.0, 800.0)] {
                for is_rtl in [false, true] {
                    let sp = compute_support_policies_layout(win_w, win_h, ts, is_rtl);
                    assert!(sp.back_btn.y >= sp.titlebar.bottom());
                    assert!(sp.support_card.y >= sp.back_btn.bottom() + 4.0);
                    assert!(sp.copy_email_btn.y >= sp.support_card.y);
                    assert!(sp.copy_email_btn.bottom() <= sp.support_divider_y);
                    assert!(sp.email_btn.bottom() <= sp.support_divider_y);
                    if is_rtl {
                        assert!(sp.email_btn.right() < sp.copy_email_btn.x);
                        assert!(sp.copy_email_btn.right() < sp.email_rect.x);
                    } else {
                        assert!(sp.email_rect.right() < sp.copy_email_btn.x);
                        assert!(sp.copy_email_btn.right() < sp.email_btn.x);
                    }
                    for ql in &sp.quick_links {
                        assert!(ql.y >= sp.support_divider_y);
                        assert!(ql.bottom() <= sp.support_card.bottom());
                        assert!(ql.x >= sp.support_card.x);
                        assert!(ql.right() <= sp.support_card.right());
                    }
                    assert!(sp.tabs[0].y >= sp.support_card.bottom() + 4.0);
                    assert!(sp.scroll_viewport.y >= sp.tabs[0].bottom() + 4.0);
                    assert!(sp.open_full_page_btn.y >= sp.scroll_viewport.bottom() + 4.0);
                    assert!(sp.open_full_page_btn.bottom() <= sp.win_h);
                    assert!(sp.content_rect.w > 240.0);
                    if is_rtl {
                        assert!(sp.open_full_page_btn.right() < sp.doc_footer_url.x);
                    } else {
                        assert!(sp.doc_footer_url.right() < sp.open_full_page_btn.x);
                    }
                }
            }
        }
    }

    #[test]
    fn all_popovers_fit_inside_main_window_across_scales() {
        for ts in [TextSize::Compact, TextSize::Normal, TextSize::Large] {
            let (win_w, win_h) = main_window_size(ts);
            let m = compute_popover_main_layout(win_w, win_h, ts);
            assert!(m.card.x >= 0.0 && m.card.right() <= win_w);
            assert!(m.card.bottom() <= win_h);
            assert!(m.support_row.bottom() <= m.card.bottom());

            let lg = compute_popover_lang_layout(win_w, win_h, ts);
            assert!(lg.lang_rows[6].bottom() <= lg.card.bottom());

            let a = compute_popover_adv_layout(win_w, win_h, ts);
            assert!(a.fps_seg[4].right() <= a.card.right());
            assert!(a.pipeline_seg[0].y >= a.fps_seg[0].bottom());
            assert!(a.vrr_enable_btn.y >= a.pacer_seg[0].bottom());
            assert!(a.vrr_gpu_btn.right() <= a.card.right());
            assert!(a.classic_cmd_row.y >= a.vrr_gpu_full_btn.bottom());
            assert!(a.classic_cmd_row.bottom() <= a.card.bottom());
        }
    }

    #[test]
    fn tray_menu_clamps_on_multi_monitor_work_area() {
        let wa = ScreenRect {
            left: -1920,
            top: 0,
            right: 0,
            bottom: 1040,
        };
        let (x, y) = compute_tray_menu_placement(-40, 1050, 264, 280, wa, 12);
        assert!(x >= wa.left + 12 && x + 264 <= wa.right - 12);
        assert!(y >= wa.top + 12 && y + 280 <= wa.bottom - 12);

        let top_wa = ScreenRect {
            left: 0,
            top: 48,
            right: 1920,
            bottom: 1080,
        };
        let (_, ty) = compute_tray_menu_placement(1850, 24, 264, 280, top_wa, 12);
        assert!(ty >= 24);
    }
}
