use crate::d2d::{
    Canvas, D2DFactories, HwndD2DSurface, UiBitmaps, apply_window_frame_chrome, monitor_dpi,
};
use crate::layout::{RectF, ScreenRect, TextSize, compute_corner_toast_placement, toast_size};
use crate::strings::UiLang;
use crate::theme::ThemePalette;
use std::rc::Rc;
use windows::Win32::Foundation::{COLORREF, HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
use windows::Win32::Graphics::Direct2D::ID2D1RenderTarget;
use windows::Win32::Graphics::Gdi::{
    BeginPaint, EndPaint, InvalidateRect, MONITOR_DEFAULTTONEAREST, MonitorFromPoint, PAINTSTRUCT,
};
use windows::Win32::System::LibraryLoader::GetModuleHandleW;
use windows::Win32::UI::WindowsAndMessaging::{
    CREATESTRUCTW, CreateWindowExW, DefWindowProcW, DestroyWindow, GWLP_USERDATA, GetWindowLongPtrW,
    HWND_TOPMOST, IDC_HAND, KillTimer, LWA_ALPHA, LoadCursorW, PostMessageW, RegisterClassExW,
    SPI_GETWORKAREA, SW_HIDE, SW_SHOWNOACTIVATE, SWP_NOACTIVATE, SetLayeredWindowAttributes,
    SetTimer, SetWindowLongPtrW, SetWindowPos, ShowWindow, SystemParametersInfoW, WM_ERASEBKGND,
    WM_LBUTTONUP, WM_NCCREATE, WM_PAINT, WM_TIMER, WNDCLASSEXW, WS_EX_LAYERED, WS_EX_NOACTIVATE,
    WS_EX_TOOLWINDOW, WS_EX_TOPMOST, WS_POPUP,
};
use windows::core::{Interface, w};

pub const WM_CR1M_TOAST_CLICKED: u32 = 0x8000 + 43;
const TIMER_TOAST_HOLD: usize = 1;
const TIMER_TOAST_FADE: usize = 2;

/// Shared pure Direct2D renderer for BOTH the live corner toast AND `visual_capture.rs`.
pub fn render_toast(
    rt: &ID2D1RenderTarget,
    cached_brush: Option<&windows::Win32::Graphics::Direct2D::ID2D1SolidColorBrush>,
    f: &D2DFactories,
    bitmaps: Option<&UiBitmaps>,
    title: &str,
    subtitle: &str,
    palette: &ThemePalette,
    text_size: TextSize,
    lang: UiLang,
) {
    f.ensure_styles(text_size, lang.is_rtl());
    let styles = f.styles();
    let is_rtl = lang.is_rtl();
    let c = Canvas::new(rt, cached_brush);

    let (tw, th) = toast_size(text_size);
    let s = text_size.ui_scale();
    let bounds = RectF::new(0.0, 0.0, tw, th);
    unsafe { rt.Clear(Some(&palette.toast_bg.to_d2d())) };
    c.fill_rounded_solid(bounds, 12.0, palette.toast_bg);
    c.draw_top_specular_rim(bounds, palette.spec_rim);
    c.stroke_rounded(bounds, 12.0, palette.toast_border, 1.0);

    let icon_sz = (36.0 * s).round();
    let pad = (14.0 * s).round();
    let icon_rc = if is_rtl {
        RectF::new(tw - pad - icon_sz, ((th - icon_sz) * 0.5).round(), icon_sz, icon_sz)
    } else {
        RectF::new(pad, ((th - icon_sz) * 0.5).round(), icon_sz, icon_sz)
    };

    if let Some(bmp) = bitmaps.and_then(|b| {
        if palette.is_dark {
            b.toast_dark.as_ref()
        } else {
            b.toast_light.as_ref().or(b.toast_dark.as_ref())
        }
    }) {
        c.draw_bitmap(bmp, icon_rc, 1.0);
    } else {
        c.fill_rounded_solid(icon_rc, 8.0, palette.card_hover_top);
    }

    let (text_x, text_w) = if is_rtl {
        (pad, (icon_rc.x - pad - (10.0 * s).round()).max(60.0))
    } else {
        let tx = icon_rc.right() + (11.0 * s).round();
        (tx, (tw - tx - pad).max(60.0))
    };

    let title_rc = RectF::new(text_x, (14.0 * s).round(), text_w, (20.0 * s).round());
    let sub_rc = RectF::new(text_x, (36.0 * s).round(), text_w, (20.0 * s).round());
    c.draw_text_left(f, title, &styles.sans_semi_body, title_rc, palette.ink);
    c.draw_text_left(f, subtitle, &styles.sans_reg_ui, sub_rc, palette.ink_2);
}

struct ToastState {
    notify_hwnd: HWND,
    factories: Rc<D2DFactories>,
    surface: HwndD2DSurface,
    palette: ThemePalette,
    text_size: TextSize,
    lang: UiLang,
    title: String,
    subtitle: String,
    open_window_on_click: bool,
    alpha: u8,
    dpi: u32,
}

pub struct ToastWindow {
    hwnd: HWND,
    state: *mut ToastState,
}

impl ToastWindow {
    pub fn create(notify_hwnd: HWND, factories: Rc<D2DFactories>) -> Option<Self> {
        let hinst = unsafe { GetModuleHandleW(None).ok()? };
        let cls = w!("CR1M_Pro_CornerToast_v1");
        let wc = WNDCLASSEXW {
            cbSize: std::mem::size_of::<WNDCLASSEXW>() as u32,
            lpfnWndProc: Some(toast_wnd_proc),
            hInstance: hinst.into(),
            hCursor: unsafe { LoadCursorW(None, IDC_HAND).unwrap_or_default() },
            lpszClassName: cls,
            ..Default::default()
        };
        unsafe {
            let _ = RegisterClassExW(&wc);
        }

        let state = Box::into_raw(Box::new(ToastState {
            notify_hwnd,
            factories,
            surface: HwndD2DSurface::new(),
            palette: ThemePalette::dark(),
            text_size: TextSize::Normal,
            lang: UiLang::En,
            title: String::new(),
            subtitle: String::new(),
            open_window_on_click: false,
            alpha: 255,
            dpi: 96,
        }));

        // Unowned top-level notification window so it never touches main window Z-order!
        let hwnd = unsafe {
            CreateWindowExW(
                WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                cls,
                w!("CR1M Notification"),
                WS_POPUP,
                0,
                0,
                316,
                72,
                None,
                None,
                Some(hinst.into()),
                Some(state as *const core::ffi::c_void),
            )
            .ok()?
        };
        Some(Self { hwnd, state })
    }

    pub fn show(
        &mut self,
        title: &str,
        subtitle: &str,
        open_window_on_click: bool,
        palette: ThemePalette,
        text_size: TextSize,
        lang: UiLang,
    ) {
        let mut wa_rc = RECT::default();
        let wa = if unsafe {
            SystemParametersInfoW(
                SPI_GETWORKAREA,
                0,
                Some(&mut wa_rc as *mut RECT as *mut core::ffi::c_void),
                Default::default(),
            )
            .is_ok()
        } {
            ScreenRect {
                left: wa_rc.left,
                top: wa_rc.top,
                right: wa_rc.right,
                bottom: wa_rc.bottom,
            }
        } else {
            ScreenRect {
                left: 0,
                top: 0,
                right: 1920,
                bottom: 1040,
            }
        };

        let hmon = unsafe {
            MonitorFromPoint(
                POINT {
                    x: wa.right - 20,
                    y: wa.bottom - 20,
                },
                MONITOR_DEFAULTTONEAREST,
            )
        };
        let dpi = monitor_dpi(hmon);
        let (tw, th) = toast_size(text_size);
        let w_px = ((tw * dpi as f32) / 96.0).round() as i32;
        let h_px = ((th * dpi as f32) / 96.0).round() as i32;
        let margin = ((16.0 * dpi as f32) / 96.0).round() as i32;
        let (x, y) = compute_corner_toast_placement(w_px, h_px, wa, margin);

        unsafe {
            let st = &mut *self.state;
            st.title = title.to_string();
            st.subtitle = subtitle.to_string();
            st.open_window_on_click = open_window_on_click;
            st.palette = palette;
            st.text_size = text_size;
            st.lang = lang;
            st.alpha = 250;
            st.dpi = dpi;

            let _ = KillTimer(Some(self.hwnd), TIMER_TOAST_HOLD);
            let _ = KillTimer(Some(self.hwnd), TIMER_TOAST_FADE);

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
            let _ = SetLayeredWindowAttributes(self.hwnd, COLORREF(0), st.alpha, LWA_ALPHA);
            let _ = ShowWindow(self.hwnd, SW_SHOWNOACTIVATE);
            let _ = InvalidateRect(Some(self.hwnd), None, false);
            let _ = SetTimer(Some(self.hwnd), TIMER_TOAST_HOLD, 3000, None);
        }
    }

    pub fn hide(&self) {
        unsafe {
            let _ = KillTimer(Some(self.hwnd), TIMER_TOAST_HOLD);
            let _ = KillTimer(Some(self.hwnd), TIMER_TOAST_FADE);
            let _ = ShowWindow(self.hwnd, SW_HIDE);
            (*self.state).surface.discard();
        }
    }
}

impl Drop for ToastWindow {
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

unsafe extern "system" fn toast_wnd_proc(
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
    let ptr = unsafe { GetWindowLongPtrW(hwnd, GWLP_USERDATA) as *mut ToastState };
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
                            render_toast(
                                &rt,
                                st.surface.brush.as_ref(),
                                &st.factories,
                                st.surface.bitmaps.as_ref(),
                                &st.title,
                                &st.subtitle,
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
        WM_TIMER => {
            if wparam.0 == TIMER_TOAST_HOLD {
                unsafe {
                    let _ = KillTimer(Some(hwnd), TIMER_TOAST_HOLD);
                    let _ = SetTimer(Some(hwnd), TIMER_TOAST_FADE, 20, None);
                }
            } else if wparam.0 == TIMER_TOAST_FADE {
                if st.alpha <= 20 {
                    st.alpha = 0;
                    unsafe {
                        let _ = KillTimer(Some(hwnd), TIMER_TOAST_FADE);
                        let _ = ShowWindow(hwnd, SW_HIDE);
                        st.surface.discard();
                    }
                } else {
                    st.alpha -= 20;
                    unsafe {
                        let _ = SetLayeredWindowAttributes(hwnd, COLORREF(0), st.alpha, LWA_ALPHA);
                    }
                }
            }
            LRESULT(0)
        }
        WM_LBUTTONUP => {
            unsafe {
                let _ = KillTimer(Some(hwnd), TIMER_TOAST_HOLD);
                let _ = KillTimer(Some(hwnd), TIMER_TOAST_FADE);
                let _ = ShowWindow(hwnd, SW_HIDE);
                st.surface.discard();
                if st.open_window_on_click {
                    let _ = PostMessageW(
                        Some(st.notify_hwnd),
                        WM_CR1M_TOAST_CLICKED,
                        WPARAM(0),
                        LPARAM(0),
                    );
                }
            }
            LRESULT(0)
        }
        _ => unsafe { DefWindowProcW(hwnd, msg, wparam, lparam) },
    }
}
