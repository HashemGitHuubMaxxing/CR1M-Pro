use windows::Win32::Graphics::Direct2D::Common::D2D1_COLOR_F;
use windows::Win32::System::Registry::{HKEY_CURRENT_USER, RRF_RT_REG_DWORD, RegGetValueW};
use windows::core::w;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ThemeMode {
    Auto,
    Dark,
    Light,
}

impl ThemeMode {
    pub fn from_config(s: &str) -> Self {
        match s.trim().to_ascii_uppercase().as_str() {
            "DARK" => Self::Dark,
            "LIGHT" => Self::Light,
            _ => Self::Auto,
        }
    }

    pub fn as_config_str(self) -> &'static str {
        match self {
            Self::Auto => "AUTO",
            Self::Dark => "DARK",
            Self::Light => "LIGHT",
        }
    }
}

#[derive(Debug, Clone, Copy)]
pub struct Rgba {
    pub r: f32,
    pub g: f32,
    pub b: f32,
    pub a: f32,
}

impl Rgba {
    pub const fn hex(hex: u32) -> Self {
        Self {
            r: ((hex >> 16) & 0xFF) as f32 / 255.0,
            g: ((hex >> 8) & 0xFF) as f32 / 255.0,
            b: (hex & 0xFF) as f32 / 255.0,
            a: 1.0,
        }
    }

    pub const fn rgba(r: u8, g: u8, b: u8, a: f32) -> Self {
        Self {
            r: r as f32 / 255.0,
            g: g as f32 / 255.0,
            b: b as f32 / 255.0,
            a,
        }
    }

    pub const fn with_alpha(self, a: f32) -> Self {
        Self { a, ..self }
    }

    pub const fn to_d2d(self) -> D2D1_COLOR_F {
        D2D1_COLOR_F {
            r: self.r,
            g: self.g,
            b: self.b,
            a: self.a,
        }
    }

    pub fn relative_luminance(self) -> f32 {
        fn lin(c: f32) -> f32 {
            if c <= 0.03928 {
                c / 12.92
            } else {
                ((c + 0.055) / 1.055).powf(2.4)
            }
        }
        0.2126 * lin(self.r) + 0.7152 * lin(self.g) + 0.0722 * lin(self.b)
    }

    pub fn contrast_ratio(self, other: Self) -> f32 {
        let l1 = self.relative_luminance();
        let l2 = other.relative_luminance();
        let (hi, lo) = if l1 > l2 { (l1, l2) } else { (l2, l1) };
        (hi + 0.05) / (lo + 0.05)
    }

    pub fn blend_over(self, bg: Self) -> Self {
        let a = self.a;
        let inv = 1.0 - a;
        Self {
            r: self.r * a + bg.r * inv,
            g: self.g * a + bg.g * inv,
            b: self.b * a + bg.b * inv,
            a: 1.0,
        }
    }
}

#[derive(Debug, Clone, Copy)]
pub struct ThemePalette {
    pub is_dark: bool,
    pub void_bg: Rgba,
    pub glow_top_left: Rgba,
    pub glow_bottom_right: Rgba,
    pub card_top: Rgba,
    pub card_bottom: Rgba,
    pub card_hover_top: Rgba,
    pub card_hover_bottom: Rgba,
    pub pill_top: Rgba,
    pub pill_bottom: Rgba,
    pub ink: Rgba,
    pub ink_2: Rgba,
    pub ink_3: Rgba,
    pub hairline: Rgba,
    pub hairline_soft: Rgba,
    pub border_strong: Rgba,
    pub spec_rim: Rgba,
    pub cta_top: Rgba,
    pub cta_bottom: Rgba,
    pub cta_hover_top: Rgba,
    pub cta_hover_bottom: Rgba,
    pub cta_ink: Rgba,
    pub cta_glow: Rgba,
    pub logo_halo_inner: Rgba,
    pub logo_halo_mid: Rgba,
    pub dot_ready: Rgba,
    pub dot_live: Rgba,
    pub live_text: Rgba,
    pub live_border: Rgba,
    pub live_tile_border: Rgba,
    pub live_glow: Rgba,
    pub dot_trial: Rgba,
    pub trial_text: Rgba,
    pub info_border: Rgba,
    pub info_bg: Rgba,
    pub warn_border: Rgba,
    pub warn_bg: Rgba,
    pub err_text: Rgba,
    pub err_border: Rgba,
    pub err_bg: Rgba,
    pub footer_bg: Rgba,
    pub icon_hover_bg: Rgba,
    pub close_hover_bg: Rgba,
    pub close_hover_ink: Rgba,
    // Popover tokens
    pub pop_bg: Rgba,
    pub pop_border: Rgba,
    pub pop_glow: Rgba,
    pub pop_label: Rgba,
    pub pop_sub: Rgba,
    pub seg_track: Rgba,
    pub seg_border: Rgba,
    pub seg_sel_bg: Rgba,
    pub seg_sel_ink: Rgba,
    pub seg_idle_ink: Rgba,
    pub toggle_on_bg: Rgba,
    pub toggle_on_knob: Rgba,
    pub toggle_off_bg: Rgba,
    pub toggle_off_border: Rgba,
    pub toggle_off_knob: Rgba,
    // Tray menu & toast tokens
    pub menu_bg: Rgba,
    pub menu_border: Rgba,
    pub menu_primary_bg: Rgba,
    pub menu_hover_bg: Rgba,
    pub toast_bg: Rgba,
    pub toast_border: Rgba,
    // Win11 DWM border COLORREF (0x00BBGGRR)
    pub dwm_border_colorref: u32,
}

impl ThemePalette {
    pub const fn dark() -> Self {
        Self {
            is_dark: true,
            void_bg: Rgba::hex(0x050608),
            glow_top_left: Rgba::rgba(186, 200, 224, 0.13),
            glow_bottom_right: Rgba::rgba(128, 144, 174, 0.10),
            card_top: Rgba::rgba(16, 22, 33, 0.92),
            card_bottom: Rgba::rgba(9, 12, 19, 0.97),
            card_hover_top: Rgba::rgba(24, 31, 45, 0.95),
            card_hover_bottom: Rgba::rgba(13, 18, 28, 0.99),
            pill_top: Rgba::rgba(18, 24, 36, 0.95),
            pill_bottom: Rgba::rgba(10, 14, 21, 0.99),
            ink: Rgba::hex(0xF5F8FC),
            ink_2: Rgba::hex(0xC2CCE0),
            ink_3: Rgba::hex(0x94A3BA),
            hairline: Rgba::rgba(203, 216, 236, 0.16),
            hairline_soft: Rgba::rgba(203, 216, 236, 0.10),
            border_strong: Rgba::rgba(232, 240, 255, 0.34),
            spec_rim: Rgba::rgba(255, 255, 255, 0.13),
            cta_top: Rgba::hex(0xFFFFFF),
            cta_bottom: Rgba::hex(0xE4EAF3),
            cta_hover_top: Rgba::hex(0xFFFFFF),
            cta_hover_bottom: Rgba::hex(0xEEF3FA),
            cta_ink: Rgba::hex(0x050608),
            cta_glow: Rgba::rgba(236, 244, 255, 0.16),
            logo_halo_inner: Rgba::rgba(214, 224, 240, 0.22),
            logo_halo_mid: Rgba::rgba(128, 142, 168, 0.06),
            dot_ready: Rgba::hex(0xB6C2D4),
            dot_live: Rgba::hex(0x34D399),
            live_text: Rgba::hex(0x34D399),
            live_border: Rgba::rgba(52, 211, 153, 0.44),
            live_tile_border: Rgba::rgba(52, 211, 153, 0.50),
            live_glow: Rgba::rgba(52, 211, 153, 0.12),
            dot_trial: Rgba::hex(0xD49A55),
            trial_text: Rgba::hex(0xE5B272),
            info_border: Rgba::rgba(196, 214, 240, 0.24),
            info_bg: Rgba::rgba(19, 26, 38, 0.94),
            warn_border: Rgba::rgba(212, 154, 85, 0.42),
            warn_bg: Rgba::rgba(36, 26, 14, 0.90),
            err_text: Rgba::hex(0xF87171),
            err_border: Rgba::rgba(248, 113, 113, 0.44),
            err_bg: Rgba::rgba(38, 14, 18, 0.92),
            footer_bg: Rgba::rgba(0, 0, 0, 0.20),
            icon_hover_bg: Rgba::rgba(255, 255, 255, 0.10),
            close_hover_bg: Rgba::rgba(220, 62, 72, 0.85),
            close_hover_ink: Rgba::hex(0xFFFFFF),
            pop_bg: Rgba::hex(0x0B0F17),
            pop_border: Rgba::rgba(232, 240, 255, 0.22),
            pop_glow: Rgba::rgba(236, 244, 255, 0.08),
            pop_label: Rgba::hex(0xE6EDF8),
            pop_sub: Rgba::hex(0x94A3BA),
            seg_track: Rgba::hex(0x06080D),
            seg_border: Rgba::rgba(203, 216, 236, 0.12),
            seg_sel_bg: Rgba::rgba(242, 245, 250, 0.16),
            seg_sel_ink: Rgba::hex(0xFFFFFF),
            seg_idle_ink: Rgba::hex(0x9EADC4),
            toggle_on_bg: Rgba::hex(0xF5F8FC),
            toggle_on_knob: Rgba::hex(0x050608),
            toggle_off_bg: Rgba::rgba(255, 255, 255, 0.13),
            toggle_off_border: Rgba::rgba(203, 216, 236, 0.18),
            toggle_off_knob: Rgba::hex(0x9EADC4),
            menu_bg: Rgba::hex(0x0E121B),
            menu_border: Rgba::rgba(232, 240, 255, 0.24),
            menu_primary_bg: Rgba::rgba(242, 245, 250, 0.12),
            menu_hover_bg: Rgba::rgba(242, 245, 250, 0.09),
            toast_bg: Rgba::hex(0x0D111A),
            toast_border: Rgba::rgba(232, 240, 255, 0.22),
            dwm_border_colorref: 0x0034_2820,
        }
    }

    pub const fn light() -> Self {
        Self {
            is_dark: false,
            void_bg: Rgba::hex(0xEFF2F6),
            glow_top_left: Rgba::rgba(145, 160, 186, 0.22),
            glow_bottom_right: Rgba::rgba(92, 108, 134, 0.13),
            card_top: Rgba::rgba(255, 255, 255, 0.96),
            card_bottom: Rgba::rgba(236, 241, 248, 0.98),
            card_hover_top: Rgba::rgba(255, 255, 255, 1.0),
            card_hover_bottom: Rgba::rgba(242, 246, 252, 1.0),
            pill_top: Rgba::rgba(255, 255, 255, 0.98),
            pill_bottom: Rgba::rgba(238, 243, 250, 0.99),
            ink: Rgba::hex(0x090C12),
            ink_2: Rgba::hex(0x2C3647),
            ink_3: Rgba::hex(0x4B576C),
            hairline: Rgba::rgba(15, 22, 34, 0.14),
            hairline_soft: Rgba::rgba(15, 22, 34, 0.09),
            border_strong: Rgba::rgba(15, 22, 34, 0.30),
            spec_rim: Rgba::rgba(255, 255, 255, 0.94),
            cta_top: Rgba::hex(0x161D2B),
            cta_bottom: Rgba::hex(0x090C12),
            cta_hover_top: Rgba::hex(0x212B3F),
            cta_hover_bottom: Rgba::hex(0x101520),
            cta_ink: Rgba::hex(0xFFFFFF),
            cta_glow: Rgba::rgba(15, 23, 38, 0.18),
            logo_halo_inner: Rgba::rgba(255, 255, 255, 0.92),
            logo_halo_mid: Rgba::rgba(164, 178, 202, 0.22),
            dot_ready: Rgba::hex(0x64748B),
            dot_live: Rgba::hex(0x10B981),
            live_text: Rgba::hex(0x096C4A),
            live_border: Rgba::rgba(16, 185, 129, 0.48),
            live_tile_border: Rgba::rgba(16, 185, 129, 0.54),
            live_glow: Rgba::rgba(16, 185, 129, 0.10),
            dot_trial: Rgba::hex(0xC9862A),
            trial_text: Rgba::hex(0x945B12),
            info_border: Rgba::rgba(15, 22, 34, 0.16),
            info_bg: Rgba::hex(0xE8EEF6),
            warn_border: Rgba::rgba(180, 114, 24, 0.36),
            warn_bg: Rgba::hex(0xFFF7E6),
            err_text: Rgba::hex(0xB91C1C),
            err_border: Rgba::rgba(185, 28, 28, 0.34),
            err_bg: Rgba::hex(0xFEF2F2),
            footer_bg: Rgba::rgba(255, 255, 255, 0.56),
            icon_hover_bg: Rgba::rgba(15, 22, 34, 0.08),
            close_hover_bg: Rgba::rgba(220, 52, 62, 0.88),
            close_hover_ink: Rgba::hex(0xFFFFFF),
            pop_bg: Rgba::hex(0xFAFBFD),
            pop_border: Rgba::rgba(15, 22, 34, 0.18),
            pop_glow: Rgba::rgba(255, 255, 255, 0.72),
            pop_label: Rgba::hex(0x090C12),
            pop_sub: Rgba::hex(0x4B576C),
            seg_track: Rgba::hex(0xEAEFF6),
            seg_border: Rgba::rgba(15, 22, 34, 0.11),
            seg_sel_bg: Rgba::hex(0xFFFFFF),
            seg_sel_ink: Rgba::hex(0x090C12),
            seg_idle_ink: Rgba::hex(0x3E4B60),
            toggle_on_bg: Rgba::hex(0x090C12),
            toggle_on_knob: Rgba::hex(0xFFFFFF),
            toggle_off_bg: Rgba::rgba(15, 22, 34, 0.15),
            toggle_off_border: Rgba::rgba(15, 22, 34, 0.20),
            toggle_off_knob: Rgba::hex(0x4B576C),
            menu_bg: Rgba::hex(0xFAFBFD),
            menu_border: Rgba::rgba(15, 22, 34, 0.18),
            menu_primary_bg: Rgba::rgba(15, 22, 34, 0.08),
            menu_hover_bg: Rgba::rgba(15, 22, 34, 0.06),
            toast_bg: Rgba::hex(0xFAFBFD),
            toast_border: Rgba::rgba(15, 22, 34, 0.18),
            dwm_border_colorref: 0x00DC_D4CC,
        }
    }

    pub const fn for_dark(is_dark: bool) -> Self {
        if is_dark {
            Self::dark()
        } else {
            Self::light()
        }
    }
}

fn read_personalize_dword(value_name: windows::core::PCWSTR) -> Option<u32> {
    let mut val: u32 = 0;
    let mut size: u32 = std::mem::size_of::<u32>() as u32;
    let status = unsafe {
        RegGetValueW(
            HKEY_CURRENT_USER,
            w!("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
            value_name,
            RRF_RT_REG_DWORD,
            None,
            Some(&mut val as *mut u32 as *mut core::ffi::c_void),
            Some(&mut size),
        )
    };
    if status.is_ok() { Some(val) } else { None }
}

/// Reads Windows AppsUseLightTheme (0 = Dark, 1 = Light; defaults to Dark).
pub fn detect_system_dark_mode() -> bool {
    read_personalize_dword(w!("AppsUseLightTheme"))
        .map(|v| v == 0)
        .unwrap_or(true)
}

/// Reads Windows SystemUsesLightTheme for the Taskbar/System Tray (0 = Dark taskbar, 1 = Light taskbar).
pub fn detect_system_taskbar_dark_mode() -> bool {
    read_personalize_dword(w!("SystemUsesLightTheme"))
        .map(|v| v == 0)
        .unwrap_or_else(detect_system_dark_mode)
}

pub fn resolve_dark_mode(mode: ThemeMode, system_is_dark: bool) -> bool {
    match mode {
        ThemeMode::Auto => system_is_dark,
        ThemeMode::Dark => true,
        ThemeMode::Light => false,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn theme_mode_resolution() {
        assert!(resolve_dark_mode(ThemeMode::Dark, false));
        assert!(!resolve_dark_mode(ThemeMode::Light, true));
        assert!(resolve_dark_mode(ThemeMode::Auto, true));
        assert!(!resolve_dark_mode(ThemeMode::Auto, false));
        assert_eq!(ThemeMode::from_config("light"), ThemeMode::Light);
        assert_eq!(ThemeMode::from_config("DARK"), ThemeMode::Dark);
        assert_eq!(ThemeMode::from_config("anything"), ThemeMode::Auto);
    }

    #[test]
    fn wcag_contrast_ratios_pass_aa_and_higher() {
        let dark = ThemePalette::dark();
        assert!(dark.ink.contrast_ratio(dark.void_bg) >= 15.0);
        assert!(dark.ink_2.contrast_ratio(dark.void_bg) >= 11.0);
        assert!(dark.ink_3.contrast_ratio(dark.void_bg) >= 7.0);
        assert!(dark.cta_ink.contrast_ratio(dark.cta_bottom) >= 12.0);
        assert!(dark.pop_label.contrast_ratio(dark.pop_bg) >= 14.0);
        assert!(dark.live_text.contrast_ratio(dark.void_bg) >= 8.0);

        let light = ThemePalette::light();
        assert!(light.ink.contrast_ratio(light.void_bg) >= 14.0);
        assert!(light.ink_2.contrast_ratio(light.void_bg) >= 9.0);
        assert!(light.ink_3.contrast_ratio(light.void_bg) >= 6.0);
        assert!(light.cta_ink.contrast_ratio(light.cta_top) >= 14.0);
        assert!(light.pop_label.contrast_ratio(light.pop_bg) >= 14.0);
        assert!(light.live_text.contrast_ratio(light.void_bg) >= 5.0);
        assert!(light.err_text.contrast_ratio(light.void_bg) >= 5.0);
    }
}
