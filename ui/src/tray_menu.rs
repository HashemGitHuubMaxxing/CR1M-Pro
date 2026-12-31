use crate::d2d::{
    Canvas, D2DFactories, HwndD2DSurface, apply_window_frame_chrome, monitor_dpi,
};
use crate::ffi::UiSnapshot;
use crate::layout::{
    RectF, ScreenRect, TextSize, compute_tray_menu_placement, tray_menu_row_height,
    tray_menu_width,
};
use crate::strings::{UiLang, store_pretty, strings};
use crate::theme::ThemePalette;
use std::rc::Rc;
use windows::Win32::Foundation::{HWND, LPARAM, LRESULT, POINT, WPARAM};
use windows::Win32::Graphics::Direct2D::ID2D1RenderTarget;
use windows::Win32::Graphics::Gdi::{
    BeginPaint, EndPaint, GetMonitorInfoW, InvalidateRect, MONITOR_DEFAULTTONEAREST,
    MONITORINFO, MonitorFromPoint, PAINTSTRUCT,
};
use windows::Win32::System::LibraryLoader::GetModuleHandleW;
use windows::Win32::UI::Input::KeyboardAndMouse::{
    TME_LEAVE, TRACKMOUSEEVENT, TrackMouseEvent, VK_DOWN, VK_ESCAPE, VK_RETURN, VK_UP,
};
const WM_MOUSELEAVE_MSG: u32 = 0x02A3;
use windows::Win32::UI::WindowsAndMessaging::{
    CREATESTRUCTW, CreateWindowExW, DefWindowProcW, DestroyWindow, GWLP_USERDATA, GetWindowLongPtrW,
    HTCLIENT, HWND_TOPMOST, IDC_ARROW, IDC_HAND, LoadCursorW, PostMessageW, RegisterClassExW,
    SW_HIDE, SW_SHOW, SWP_NOACTIVATE, SetCursor, SetForegroundWindow, SetWindowLongPtrW,
    SetWindowPos, ShowWindow, WM_ACTIVATE, WM_DPICHANGED, WM_ERASEBKGND, WM_KEYDOWN, WM_KILLFOCUS,
    WM_LBUTTONDOWN, WM_LBUTTONUP, WM_MOUSEMOVE, WM_NCCREATE, WM_NULL, WM_PAINT, WM_SETCURSOR,
    WNDCLASSEXW, WS_EX_TOOLWINDOW, WS_EX_TOPMOST, WS_POPUP,
};
use windows::core::{Interface, w};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum TrayMenuAction {
    ActivatePreferred,
    LaunchClient(String),
    OpenWindow,
    RelaunchClean,
    CheckUpdates,
    InstallUpdate,
    Quit,
}

#[derive(Debug, Clone)]
pub enum TrayMenuRow {
    Item {
        label: String,
        tag: String,
        primary: bool,
        live_dot: bool,
        dimmed: bool,
        action: TrayMenuAction,
    },
    Separator,
}

pub fn build_tray_menu_rows(snap: &UiSnapshot) -> Vec<TrayMenuRow> {
    let s = strings(UiLang::from_str(&snap.lang));
    let mut rows = Vec::new();

    if snap.is_active() && !snap.active_client.is_empty() {
        rows.push(TrayMenuRow::Item {
            label: s.game_optimized.to_string(),
            tag: format!("{} FPS", snap.target_fps),
            primary: true,
            live_dot: true,
            dimmed: false,
            action: TrayMenuAction::OpenWindow,
        });
    } else if let Some(pref) = snap.effective_preferred_store() {
        rows.push(TrayMenuRow::Item {
            label: format!("{} {}", s.tm_launch_prefix, store_pretty(pref)),
            tag: s.tm_preferred_tag.to_string(),
            primary: true,
            live_dot: false,
            dimmed: false,
            action: TrayMenuAction::ActivatePreferred,
        });
    } else {
        rows.push(TrayMenuRow::Item {
            label: s.launch_blitz.to_string(),
            tag: String::new(),
            primary: true,
            live_dot: false,
            dimmed: false,
            action: TrayMenuAction::OpenWindow,
        });
    }

    let skip_store = if snap.is_active() {
        snap.active_client.as_str()
    } else {
        snap.effective_preferred_store().unwrap_or("")
    };
    let mut added_other = false;
    for store in ["MSSTORE", "STEAM", "WGC"] {
        if store != skip_store && snap.clients.is_installed(store) {
            if !added_other {
                rows.push(TrayMenuRow::Separator);
                added_other = true;
            }
            let arch = if store == "MSSTORE" { "x64" } else { "x86" };
            rows.push(TrayMenuRow::Item {
                label: format!("{} {}", s.tm_launch_prefix, store_pretty(store)),
                tag: arch.to_string(),
                primary: false,
                live_dot: snap.clients.pid_for(store) != 0,
                dimmed: false,
                action: TrayMenuAction::LaunchClient(store.to_string()),
            });
        }
    }

    rows.push(TrayMenuRow::Separator);
    rows.push(TrayMenuRow::Item {
        label: s.tm_open_window.to_string(),
        tag: String::new(),
        primary: false,
        live_dot: false,
        dimmed: false,
        action: TrayMenuAction::OpenWindow,
    });

    if snap.is_active() {
        rows.push(TrayMenuRow::Item {
            label: s.tm_relaunch_clean.to_string(),
            tag: String::new(),
            primary: false,
            live_dot: false,
            dimmed: false,
            action: TrayMenuAction::RelaunchClean,
        });
    }

    if snap.ota_ready {
        rows.push(TrayMenuRow::Item {
            label: format!("{} v{}", s.tm_install_update, snap.ota_version),
            tag: "NEW".to_string(),
            primary: false,
            live_dot: false,
            dimmed: false,
            action: TrayMenuAction::InstallUpdate,
        });
    } else {
        rows.push(TrayMenuRow::Item {
            label: s.tm_check_updates.to_string(),
            tag: String::new(),
            primary: false,
            live_dot: false,
            dimmed: false,
            action: TrayMenuAction::CheckUpdates,
        });
    }

    rows.push(TrayMenuRow::Separator);
    rows.push(TrayMenuRow::Item {
        label: if snap.is_active() {
            s.tm_quit_active.to_string()
        } else {
            s.tm_quit.to_string()
        },
        tag: String::new(),
        primary: false,
        live_dot: false,
        dimmed: true,
        action: TrayMenuAction::Quit,
    });

    rows
}

pub fn compute_tray_menu_rects(rows: &[TrayMenuRow], ts: TextSize) -> (f32, f32, Vec<Option<RectF>>) {
    let w = tray_menu_width(ts);
    let row_h = tray_menu_row_height(ts);
    let mut y = 7.0f32;
    let mut rects = Vec::with_capacity(rows.len());
    for r in rows {
        match r {
            TrayMenuRow::Item { .. } => {
                rects.push(Some(RectF::new(7.0, y, w - 14.0, row_h)));
                y += row_h + 2.0;
            }
            TrayMenuRow::Separator => {
                rects.push(None);
                y += 10.0;
            }
        }
    }
    (w, y + 5.0, rects)
}

/// Shared pure Direct2D renderer for BOTH the live popup window AND `visual_capture.rs`.
pub fn render_tray_menu(
    rt: &ID2D1RenderTarget,
    cached_brush: Option<&windows::Win32::Graphics::Direct2D::ID2D1SolidColorBrush>,
    f: &D2DFactories,
    rows: &[TrayMenuRow],
    hovered_idx: Option<usize>,
    palette: &ThemePalette,
    text_size: TextSize,
    lang: UiLang,
) {
    f.ensure_styles(text_size, lang.is_rtl());
    let styles = f.styles();
    let is_rtl = lang.is_rtl();
    let c = Canvas::new(rt, cached_brush);

    let (w, h, rects) = compute_tray_menu_rects(rows, text_size);
    let bounds = RectF::new(0.0, 0.0, w, h);

    unsafe { rt.Clear(Some(&palette.menu_bg.to_d2d())) };
    c.fill_rounded_solid(bounds, 12.0, palette.menu_bg);
    c.draw_top_specular_rim(bounds, palette.spec_rim);
    c.stroke_rounded(bounds, 12.0, palette.menu_border, 1.0);

    let row_h = tray_menu_row_height(text_size);
    let mut sep_y = 7.0f32;
    for (i, row) in rows.iter().enumerate() {
        match row {
            TrayMenuRow::Separator => {
                c.draw_divider(12.0, w - 12.0, sep_y + 4.5, palette.hairline_soft);
                sep_y += 10.0;
            }
            TrayMenuRow::Item {
                label,
                tag,
                primary,
                live_dot,
                dimmed,
                ..
            } => {
                if let Some(rc) = rects[i] {
                    let is_hov = hovered_idx == Some(i);
                    if *primary {
                        let bg = if is_hov {
                            palette.menu_primary_bg.with_alpha(
                                (palette.menu_primary_bg.a + 0.07).min(0.28),
                            )
                        } else {
                            palette.menu_primary_bg
                        };
                        c.fill_rounded_solid(rc, 8.0, bg);
                    } else if is_hov {
                        c.fill_rounded_solid(rc, 8.0, palette.menu_hover_bg);
                    }

                    let tag_w = if tag.is_empty() { 0.0 } else { 66.0 * text_size.ui_scale() };
                    let label_col = if *primary {
                        palette.ink
                    } else if *dimmed {
                        palette.ink_2
                    } else {
                        palette.pop_label
                    };
                    let fmt = if *primary {
                        &styles.sans_semi_body
                    } else {
                        &styles.sans_reg_menu
                    };

                    if is_rtl {
                        let mut text_right = rc.right() - 12.0;
                        if *live_dot {
                            c.draw_glow_dot(text_right - 4.0, rc.center_y(), 3.6, palette.dot_live);
                            text_right -= 14.0;
                        }
                        let left_edge = rc.x + 12.0 + tag_w;
                        let label_rc = RectF::new(left_edge, rc.y, (text_right - left_edge).max(40.0), rc.h);
                        c.draw_text_left(f, label, fmt, label_rc, label_col);

                        if !tag.is_empty() {
                            let tag_rc = RectF::new(rc.x + 12.0, rc.y, tag_w - 4.0, rc.h);
                            let tag_col = if *live_dot { palette.live_text } else { palette.ink_3 };
                            c.draw_text_left(f, tag, &styles.mono_reg_tag, tag_rc, tag_col);
                        }
                    } else {
                        let mut text_x = rc.x + 12.0;
                        if *live_dot {
                            c.draw_glow_dot(text_x + 3.5, rc.center_y(), 3.6, palette.dot_live);
                            text_x += 14.0;
                        }
                        let label_rc = RectF::new(
                            text_x,
                            rc.y,
                            (rc.right() - 12.0 - tag_w - text_x).max(40.0),
                            rc.h,
                        );
                        c.draw_text_left(f, label, fmt, label_rc, label_col);

                        if !tag.is_empty() {
                            let tag_rc = RectF::new(rc.right() - 12.0 - tag_w, rc.y, tag_w, rc.h);
                            let tag_col = if *live_dot { palette.live_text } else { palette.ink_3 };
                            c.draw_text_right(f, tag, &styles.mono_reg_tag, tag_rc, tag_col);
                        }
                    }
                }
                sep_y += row_h + 2.0;
            }
        }
    }
}

pub const WM_CR1M_TRAY_MENU_ACTION: u32 = 0x8000 + 42;

struct MenuState {
    notify_hwnd: HWND,
    factories: Rc<D2DFactories>,
    surface: HwndD2DSurface,
    palette: ThemePalette,
    text_size: TextSize,
    lang: UiLang,
    rows: Vec<TrayMenuRow>,
    rects: Vec<Option<RectF>>,
    hovered: Option<usize>,
    pressed: Option<usize>,
    pending_action: Option<TrayMenuAction>,
    dpi: u32,
    tracking_leave: bool,
}

pub struct TrayMenuWindow {
    hwnd: HWND,
    state: *mut MenuState,
}

impl TrayMenuWindow {
    pub fn create(notify_hwnd: HWND, factories: Rc<D2DFactories>) -> Option<Self> {
        let hinst = unsafe { GetModuleHandleW(None).ok()? };
        let cls = w!("CR1M_Pro_TrayMenu_v1");
        let wc = WNDCLASSEXW {
            cbSize: std::mem::size_of::<WNDCLASSEXW>() as u32,
            lpfnWndProc: Some(tray_menu_wnd_proc),
            hInstance: hinst.into(),
            hCursor: unsafe { LoadCursorW(None, IDC_ARROW).unwrap_or_default() },
            lpszClassName: cls,
            ..Default::default()
        };
        unsafe {
            let _ = RegisterClassExW(&wc);
        }

        let state = Box::into_raw(Box::new(MenuState {
            notify_hwnd,
            factories,
            surface: HwndD2DSurface::new(),
            palette: ThemePalette::dark(),
            text_size: TextSize::Normal,
            lang: UiLang::En,
            rows: Vec::new(),
            rects: Vec::new(),
            hovered: None,
            pressed: None,
            pending_action: None,
            dpi: 96,
            tracking_leave: false,
        }));

        // CRITICAL FIX: hWndParent MUST be `None` (unowned top-level popup with WS_EX_TOOLWINDOW)!
        // Owning the tray menu to `main_hwnd` forces Windows to raise/restore the full-sized app
        // to the foreground Z-order whenever the user right-clicks the system tray icon!
        let hwnd = unsafe {
            CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                cls,
                w!("CR1M Tray Menu"),
                WS_POPUP,
                0,
                0,
                264,
                220,
                None,
                None,
                Some(hinst.into()),
                Some(state as *const core::ffi::c_void),
            )
            .ok()?
        };
        Some(Self { hwnd, state })
    }

    pub fn show_at(
        &mut self,
        anchor_x: i32,
        anchor_y: i32,
        snap: &UiSnapshot,
        palette: ThemePalette,
    ) {
        let ts = TextSize::from_config(&snap.cfg.text_size);
        let lang = UiLang::from_str(&snap.lang);
        let rows = build_tray_menu_rows(snap);
        let (w_dip, h_dip, rects) = compute_tray_menu_rects(&rows, ts);

        // Detect exact DPI of the TARGET monitor where the tray click occurred!
        let hmon = unsafe { MonitorFromPoint(POINT { x: anchor_x, y: anchor_y }, MONITOR_DEFAULTTONEAREST) };
        let dpi = monitor_dpi(hmon);
        let w_px = ((w_dip * dpi as f32) / 96.0).round() as i32;
        let h_px = ((h_dip * dpi as f32) / 96.0).round() as i32;

        let mut mi = MONITORINFO {
            cbSize: std::mem::size_of::<MONITORINFO>() as u32,
            ..Default::default()
        };
        let wa = if unsafe { GetMonitorInfoW(hmon, &mut mi).as_bool() } {
            ScreenRect {
                left: mi.rcWork.left,
                top: mi.rcWork.top,
                right: mi.rcWork.right,
                bottom: mi.rcWork.bottom,
            }
        } else {
            ScreenRect {
                left: 0,
                top: 0,
                right: 1920,
                bottom: 1040,
            }
        };

        let margin = ((8.0 * dpi as f32) / 96.0).round() as i32;
        let (x, y) = compute_tray_menu_placement(anchor_x, anchor_y, w_px, h_px, wa, margin);

        unsafe {
            let st = &mut *self.state;
            st.rows = rows;
            st.rects = rects;
            st.palette = palette;
            st.text_size = ts;
            st.lang = lang;
            st.hovered = None;
            st.pressed = None;
            st.pending_action = None;
            st.dpi = dpi;

            // Move & resize HWND FIRST so Direct2D swapchain matches physical pixels 1:1 (zero blur!)
            let _ = SetWindowPos(
                self.hwnd,
                Some(HWND_TOPMOST),
                x,
                y,
                w_px,
                h_px,
                SWP_NOACTIVATE,
            );
            apply_window_frame_chrome(
                self.hwnd,
                palette.is_dark,
                palette.dwm_border_colorref,
                w_px,
                h_px,
                dpi,
            );
            st.surface.resize(&st.factories, self.hwnd, w_px as u32, h_px as u32, dpi);

            // Show FIRST, then focus self (unowned!) so clicking outside dismisses cleanly via WM_ACTIVATE
            let _ = ShowWindow(self.hwnd, SW_SHOW);
            let _ = SetForegroundWindow(self.hwnd);
            let _ = InvalidateRect(Some(self.hwnd), None, false);
        }
    }

    pub fn take_action(&mut self) -> Option<TrayMenuAction> {
        unsafe { (*self.state).pending_action.take() }
    }

    pub fn hide(&self) {
        unsafe {
            let _ = ShowWindow(self.hwnd, SW_HIDE);
            (*self.state).surface.discard();
        }
    }
}

impl Drop for TrayMenuWindow {
    fn drop(&mut self) {
        unsafe {
            let _ = DestroyWindow(self.hwnd);
            if !self.state.is_null() {
                drop(Box::from_raw(self.state));
                self.state = std::ptr::null_mut();
            }
        }
    }
}

fn step_selectable(rows: &[TrayMenuRow], cur: Option<usize>, delta: isize) -> Option<usize> {
    if rows.is_empty() {
        return None;
    }
    let len = rows.len() as isize;
    let mut idx = cur.map(|c| c as isize).unwrap_or(if delta > 0 { -1 } else { len });
    for _ in 0..rows.len() {
        idx = (idx + delta).rem_euclid(len);
        if matches!(rows[idx as usize], TrayMenuRow::Item { .. }) {
            return Some(idx as usize);
        }
    }
    None
}

unsafe extern "system" fn tray_menu_wnd_proc(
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
    let ptr = unsafe { GetWindowLongPtrW(hwnd, GWLP_USERDATA) as *mut MenuState };
    if ptr.is_null() {
        return unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) };
    }
    let st = unsafe { &mut *ptr };

    match msg {
        WM_ERASEBKGND => LRESULT(1),
        WM_PAINT => {
            let mut ps = PAINTSTRUCT::default();
            unsafe {
                let _ = BeginPaint(hwnd, &mut ps);
                if st.surface.ensure(&st.factories, hwnd, st.dpi).is_ok() {
                    if let Some(ref rt_hwnd) = st.surface.rt {
                        if let Ok(rt) = rt_hwnd.cast::<ID2D1RenderTarget>() {
                            rt.BeginDraw();
                            render_tray_menu(
                                &rt,
                                st.surface.brush.as_ref(),
                                &st.factories,
                                &st.rows,
                                st.hovered,
                                &st.palette,
                                st.text_size,
                                st.lang,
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
        WM_DPICHANGED => {
            st.dpi = ((wparam.0 & 0xFFFF) as u32).max(96);
            st.surface.discard();
            unsafe {
                let _ = InvalidateRect(Some(hwnd), None, false);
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
            let mut hit = None;
            for (i, r) in st.rects.iter().enumerate() {
                if let Some(rc) = r {
                    if rc.contains(x, y) {
                        hit = Some(i);
                        break;
                    }
                }
            }
            if hit != st.hovered {
                st.hovered = hit;
                unsafe {
                    let _ = InvalidateRect(Some(hwnd), None, false);
                }
            }
            LRESULT(0)
        }
        WM_MOUSELEAVE_MSG => {
            st.tracking_leave = false;
            if st.hovered.is_some() {
                st.hovered = None;
                unsafe {
                    let _ = InvalidateRect(Some(hwnd), None, false);
                }
            }
            LRESULT(0)
        }
        WM_SETCURSOR => {
            if (lparam.0 & 0xFFFF) as u32 == HTCLIENT {
                let cursor_id = if st.hovered.is_some() {
                    IDC_HAND
                } else {
                    IDC_ARROW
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
        WM_LBUTTONDOWN => {
            let x = (lparam.0 & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
            let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
            st.pressed = None;
            for (i, r) in st.rects.iter().enumerate() {
                if let Some(rc) = r {
                    if rc.contains(x, y) {
                        st.pressed = Some(i);
                        break;
                    }
                }
            }
            LRESULT(0)
        }
        WM_LBUTTONUP => {
            let pressed = st.pressed.take();
            let x = (lparam.0 & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
            let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as f32 * 96.0 / st.dpi as f32;
            for (i, r) in st.rects.iter().enumerate() {
                if let Some(rc) = r {
                    if rc.contains(x, y) {
                        if pressed == Some(i) {
                            if let TrayMenuRow::Item { action, .. } = &st.rows[i] {
                                st.pending_action = Some(action.clone());
                                unsafe {
                                    let _ = ShowWindow(hwnd, SW_HIDE);
                                    st.surface.discard();
                                    let _ = PostMessageW(
                                        Some(st.notify_hwnd),
                                        WM_CR1M_TRAY_MENU_ACTION,
                                        WPARAM(0),
                                        LPARAM(0),
                                    );
                                    let _ = PostMessageW(Some(st.notify_hwnd), WM_NULL, WPARAM(0), LPARAM(0));
                                }
                                return LRESULT(0);
                            }
                        }
                        break;
                    }
                }
            }
            LRESULT(0)
        }
        WM_KEYDOWN => {
            let vk = wparam.0 as u16;
            if vk == VK_ESCAPE.0 {
                unsafe {
                    let _ = ShowWindow(hwnd, SW_HIDE);
                    st.surface.discard();
                    let _ = PostMessageW(Some(st.notify_hwnd), WM_NULL, WPARAM(0), LPARAM(0));
                }
                return LRESULT(0);
            }
            if vk == VK_DOWN.0 {
                st.hovered = step_selectable(&st.rows, st.hovered, 1);
                unsafe {
                    let _ = InvalidateRect(Some(hwnd), None, false);
                }
                return LRESULT(0);
            }
            if vk == VK_UP.0 {
                st.hovered = step_selectable(&st.rows, st.hovered, -1);
                unsafe {
                    let _ = InvalidateRect(Some(hwnd), None, false);
                }
                return LRESULT(0);
            }
            if vk == VK_RETURN.0 {
                if let Some(idx) = st.hovered {
                    if let Some(TrayMenuRow::Item { action, .. }) = st.rows.get(idx) {
                        st.pending_action = Some(action.clone());
                        unsafe {
                            let _ = ShowWindow(hwnd, SW_HIDE);
                            st.surface.discard();
                            let _ = PostMessageW(
                                Some(st.notify_hwnd),
                                WM_CR1M_TRAY_MENU_ACTION,
                                WPARAM(0),
                                LPARAM(0),
                            );
                            let _ = PostMessageW(Some(st.notify_hwnd), WM_NULL, WPARAM(0), LPARAM(0));
                        }
                    }
                }
                return LRESULT(0);
            }
            LRESULT(0)
        }
        WM_ACTIVATE => {
            if (wparam.0 & 0xFFFF) == 0 {
                st.pressed = None;
                unsafe {
                    let _ = ShowWindow(hwnd, SW_HIDE);
                    st.surface.discard();
                    let _ = PostMessageW(Some(st.notify_hwnd), WM_NULL, WPARAM(0), LPARAM(0));
                }
            }
            LRESULT(0)
        }
        WM_KILLFOCUS => {
            st.pressed = None;
            unsafe {
                let _ = ShowWindow(hwnd, SW_HIDE);
                st.surface.discard();
                let _ = PostMessageW(Some(st.notify_hwnd), WM_NULL, WPARAM(0), LPARAM(0));
            }
            LRESULT(0)
        }
        _ => unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) },
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::ffi::ClientInventorySnap;

    #[test]
    fn menu_rows_include_preferred_and_other_editions() {
        let mut snap = UiSnapshot::default();
        snap.phase = "Ready".to_string();
        snap.auth_state = "Licensed".to_string();
        snap.preferred_client = "MSSTORE".to_string();
        snap.clients = ClientInventorySnap {
            has_ms: true,
            has_steam: true,
            has_wgc: false,
            ..Default::default()
        };
        let rows = build_tray_menu_rows(&snap);
        assert!(rows.len() >= 6);
        let (w, h, rects) = compute_tray_menu_rects(&rows, TextSize::Normal);
        assert!(w >= 260.0 && h > 160.0);
        assert_eq!(rects.len(), rows.len());
    }
}
