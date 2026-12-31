use crate::d2d::to_wide_null;
use crate::resources::{
    IDI_CR1M_TRAY_DARK_ACTIVE, IDI_CR1M_TRAY_DARK_IDLE, IDI_CR1M_TRAY_LIGHT_ACTIVE,
    IDI_CR1M_TRAY_LIGHT_IDLE,
};
use std::mem::size_of;
use windows::Win32::Foundation::{HWND, POINT};
use windows::Win32::System::LibraryLoader::GetModuleHandleW;
use windows::Win32::UI::HiDpi::GetSystemMetricsForDpi;
use windows::Win32::UI::Shell::{
    NIF_ICON, NIF_MESSAGE, NIF_SHOWTIP, NIF_TIP, NIM_ADD, NIM_DELETE, NIM_MODIFY, NIM_SETVERSION,
    NOTIFYICON_VERSION_4, NOTIFYICONDATAW, NOTIFYICONIDENTIFIER, Shell_NotifyIconGetRect,
    Shell_NotifyIconW,
};
use windows::Win32::UI::WindowsAndMessaging::{
    DestroyIcon, GetCursorPos, HICON, IMAGE_ICON, LR_DEFAULTCOLOR, LoadImageW, SM_CXSMICON,
    SM_CYSMICON, WM_CONTEXTMENU, WM_LBUTTONDBLCLK, WM_LBUTTONUP,
};
use windows::core::PCWSTR;

pub const TRAY_ICON_UID: u32 = 0xC101;
pub const TRAY_CLICK_DISAMBIG_MS: u32 = 280;
const NIN_KEYSELECT_MSG: u32 = 0x0401;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TrayEvent {
    None,
    ArmSingleClickTimer,
    SingleLeftClick,
    DoubleLeftClick,
    ShowContextMenu { anchor_x: i32, anchor_y: i32 },
}

/// Deterministic state machine separating single left-click (1-click preferred launch)
/// from double left-click (open main window) cleanly without double-firing.
#[derive(Debug, Default, Clone)]
pub struct TrayClickState {
    pending_single: bool,
    suppress_next_lbutton_up: bool,
}

impl TrayClickState {
    pub fn on_tray_message(&mut self, msg: u32, anchor: (i32, i32)) -> TrayEvent {
        self.on_tray_message_for_mode(msg, anchor, false)
    }

    pub fn on_tray_message_for_mode(
        &mut self,
        msg: u32,
        anchor: (i32, i32),
        instant_single_open: bool,
    ) -> TrayEvent {
        match msg {
            WM_LBUTTONUP => {
                if self.suppress_next_lbutton_up {
                    self.suppress_next_lbutton_up = false;
                    return TrayEvent::None;
                }
                if instant_single_open {
                    self.pending_single = false;
                    return TrayEvent::SingleLeftClick;
                }
                self.pending_single = true;
                TrayEvent::ArmSingleClickTimer
            }
            WM_LBUTTONDBLCLK => {
                self.pending_single = false;
                self.suppress_next_lbutton_up = true;
                TrayEvent::DoubleLeftClick
            }
            NIN_KEYSELECT_MSG => {
                self.pending_single = false;
                TrayEvent::SingleLeftClick
            }
            WM_CONTEXTMENU => {
                self.pending_single = false;
                TrayEvent::ShowContextMenu {
                    anchor_x: anchor.0,
                    anchor_y: anchor.1,
                }
            }
            _ => TrayEvent::None,
        }
    }

    pub fn on_single_click_timer(&mut self) -> TrayEvent {
        if self.pending_single {
            self.pending_single = false;
            TrayEvent::SingleLeftClick
        } else {
            TrayEvent::None
        }
    }
}

pub struct TrayController {
    hwnd: HWND,
    callback_msg: u32,
    icon_dark_idle: HICON,
    icon_dark_active: HICON,
    icon_light_idle: HICON,
    icon_light_active: HICON,
    loaded_dpi: u32,
    installed: bool,
    last_active: bool,
    last_taskbar_dark: bool,
    last_tip: String,
    pub click_state: TrayClickState,
}

impl TrayController {
    pub fn new(hwnd: HWND, callback_msg: u32, dpi: u32) -> Self {
        let mut tc = Self {
            hwnd,
            callback_msg,
            icon_dark_idle: HICON::default(),
            icon_dark_active: HICON::default(),
            icon_light_idle: HICON::default(),
            icon_light_active: HICON::default(),
            loaded_dpi: 0,
            installed: false,
            last_active: false,
            last_taskbar_dark: true,
            last_tip: String::new(),
            click_state: TrayClickState::default(),
        };
        tc.load_icons_for_dpi(dpi.max(96));
        tc
    }

    fn destroy_icons(&mut self) {
        for h in [
            &mut self.icon_dark_idle,
            &mut self.icon_dark_active,
            &mut self.icon_light_idle,
            &mut self.icon_light_active,
        ] {
            if !h.is_invalid() {
                unsafe {
                    let _ = DestroyIcon(*h);
                }
                *h = HICON::default();
            }
        }
    }

    pub fn load_icons_for_dpi(&mut self, dpi: u32) {
        let dpi = dpi.max(96);
        if self.loaded_dpi == dpi && !self.icon_dark_idle.is_invalid() {
            return;
        }
        self.destroy_icons();
        let cx = unsafe { GetSystemMetricsForDpi(SM_CXSMICON, dpi) }.max(16);
        let cy = unsafe { GetSystemMetricsForDpi(SM_CYSMICON, dpi) }.max(16);
        self.icon_dark_idle = load_tray_icon_sized(IDI_CR1M_TRAY_DARK_IDLE, cx, cy);
        self.icon_dark_active = load_tray_icon_sized(IDI_CR1M_TRAY_DARK_ACTIVE, cx, cy);
        self.icon_light_idle = load_tray_icon_sized(IDI_CR1M_TRAY_LIGHT_IDLE, cx, cy);
        self.icon_light_active = load_tray_icon_sized(IDI_CR1M_TRAY_LIGHT_ACTIVE, cx, cy);
        self.loaded_dpi = dpi;
    }

    pub fn reload_for_dpi(&mut self, dpi: u32) {
        let prev = self.loaded_dpi;
        self.load_icons_for_dpi(dpi);
        if self.installed && self.loaded_dpi != prev {
            let nid = self.build_nid(self.last_active, self.last_taskbar_dark, &self.last_tip);
            unsafe {
                let _ = Shell_NotifyIconW(NIM_MODIFY, &nid);
            }
        }
    }

    pub fn add(&mut self, active: bool, taskbar_is_dark: bool, tooltip: &str) -> bool {
        let mut nid = self.build_nid(active, taskbar_is_dark, tooltip);
        let ok = unsafe { Shell_NotifyIconW(NIM_ADD, &nid).as_bool() };
        if ok {
            nid.Anonymous.uVersion = NOTIFYICON_VERSION_4;
            unsafe {
                let _ = Shell_NotifyIconW(NIM_SETVERSION, &nid);
            }
            self.installed = true;
            self.last_active = active;
            self.last_taskbar_dark = taskbar_is_dark;
            self.last_tip = tooltip.to_string();
        }
        ok
    }

    /// Called on `WM_TASKBARCREATED` (Explorer restart) to restore tray icon AND v4 version.
    pub fn recreate(&mut self, taskbar_is_dark: bool) {
        let active = self.last_active;
        let tip = if self.last_tip.is_empty() {
            "CR1M Pro".to_string()
        } else {
            self.last_tip.clone()
        };
        self.installed = false;
        let _ = self.add(active, taskbar_is_dark, &tip);
    }

    pub fn update(&mut self, active: bool, taskbar_is_dark: bool, tooltip: &str) {
        if !self.installed {
            let _ = self.add(active, taskbar_is_dark, tooltip);
            return;
        }
        if self.last_active == active
            && self.last_taskbar_dark == taskbar_is_dark
            && self.last_tip == tooltip
        {
            return;
        }
        let nid = self.build_nid(active, taskbar_is_dark, tooltip);
        if unsafe { Shell_NotifyIconW(NIM_MODIFY, &nid).as_bool() } {
            self.last_active = active;
            self.last_taskbar_dark = taskbar_is_dark;
            self.last_tip = tooltip.to_string();
        }
    }

    pub fn remove(&mut self) {
        if !self.installed {
            return;
        }
        let mut nid = NOTIFYICONDATAW::default();
        nid.cbSize = size_of::<NOTIFYICONDATAW>() as u32;
        nid.hWnd = self.hwnd;
        nid.uID = TRAY_ICON_UID;
        unsafe {
            let _ = Shell_NotifyIconW(NIM_DELETE, &nid);
        }
        self.installed = false;
    }

    /// Resolves tray anchor in physical screen pixels via `Shell_NotifyIconGetRect`,
    /// gracefully falling back to `GetCursorPos` when inside the Windows 11 overflow flyout.
    pub fn get_anchor_point(&self) -> (i32, i32) {
        let ident = NOTIFYICONIDENTIFIER {
            cbSize: size_of::<NOTIFYICONIDENTIFIER>() as u32,
            hWnd: self.hwnd,
            uID: TRAY_ICON_UID,
            guidItem: Default::default(),
        };
        if let Ok(rc) = unsafe { Shell_NotifyIconGetRect(&ident) } {
            if (rc.right > rc.left) && (rc.bottom > rc.top) {
                return ((rc.left + rc.right) / 2, rc.top);
            }
        }
        let mut pt = POINT::default();
        unsafe {
            let _ = GetCursorPos(&mut pt);
        }
        (pt.x, pt.y)
    }

    fn current_icon(&self, active: bool, taskbar_is_dark: bool) -> HICON {
        match (taskbar_is_dark, active) {
            (true, false) => self.icon_dark_idle,
            (true, true) => {
                if !self.icon_dark_active.is_invalid() {
                    self.icon_dark_active
                } else {
                    self.icon_dark_idle
                }
            }
            (false, false) => {
                if !self.icon_light_idle.is_invalid() {
                    self.icon_light_idle
                } else {
                    self.icon_dark_idle
                }
            }
            (false, true) => {
                if !self.icon_light_active.is_invalid() {
                    self.icon_light_active
                } else {
                    self.icon_dark_active
                }
            }
        }
    }

    fn build_nid(&self, active: bool, taskbar_is_dark: bool, tooltip: &str) -> NOTIFYICONDATAW {
        let mut nid = NOTIFYICONDATAW::default();
        nid.cbSize = size_of::<NOTIFYICONDATAW>() as u32;
        nid.hWnd = self.hwnd;
        nid.uID = TRAY_ICON_UID;
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        nid.uCallbackMessage = self.callback_msg;
        nid.hIcon = self.current_icon(active, taskbar_is_dark);
        let wide = to_wide_null(tooltip);
        let max_copy = (nid.szTip.len() - 1).min(wide.len().saturating_sub(1));
        nid.szTip[..max_copy].copy_from_slice(&wide[..max_copy]);
        nid.szTip[max_copy] = 0;
        nid
    }
}

impl Drop for TrayController {
    fn drop(&mut self) {
        self.remove();
        self.destroy_icons();
    }
}

fn load_tray_icon_sized(res_id: u16, cx: i32, cy: i32) -> HICON {
    unsafe {
        let Ok(hmod) = GetModuleHandleW(None) else {
            return HICON::default();
        };
        match LoadImageW(
            Some(hmod.into()),
            PCWSTR(res_id as usize as *const u16),
            IMAGE_ICON,
            cx,
            cy,
            LR_DEFAULTCOLOR,
        ) {
            Ok(h) => HICON(h.0),
            Err(_) => HICON::default(),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tray_click_disambiguates_single_vs_double_click() {
        let mut st = TrayClickState::default();
        assert_eq!(
            st.on_tray_message(WM_LBUTTONUP, (100, 100)),
            TrayEvent::ArmSingleClickTimer
        );
        assert_eq!(st.on_single_click_timer(), TrayEvent::SingleLeftClick);
        assert_eq!(st.on_single_click_timer(), TrayEvent::None);

        assert_eq!(
            st.on_tray_message(WM_LBUTTONUP, (100, 100)),
            TrayEvent::ArmSingleClickTimer
        );
        assert_eq!(
            st.on_tray_message(WM_LBUTTONDBLCLK, (100, 100)),
            TrayEvent::DoubleLeftClick
        );
        assert_eq!(st.on_single_click_timer(), TrayEvent::None);
        assert_eq!(st.on_tray_message(WM_LBUTTONUP, (100, 100)), TrayEvent::None);

        assert_eq!(
            st.on_tray_message(WM_CONTEXTMENU, (500, 900)),
            TrayEvent::ShowContextMenu {
                anchor_x: 500,
                anchor_y: 900
            }
        );

        assert_eq!(
            st.on_tray_message_for_mode(WM_LBUTTONUP, (100, 100), true),
            TrayEvent::SingleLeftClick
        );
    }
}
