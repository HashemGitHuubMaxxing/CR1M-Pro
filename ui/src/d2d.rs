use crate::layout::{RectF, TextSize};
use crate::resources::{
    IDR_CR1M_LOGO_DARK, IDR_CR1M_LOGO_LIGHT, IDR_CR1M_TOAST_DARK, IDR_CR1M_TOAST_LIGHT,
};
use crate::theme::Rgba;
use std::cell::RefCell;
use std::mem::size_of;
use std::sync::OnceLock;
use windows_numerics::{Matrix3x2, Vector2};
use windows::Win32::Foundation::{COLORREF, D2DERR_RECREATE_TARGET, HWND};
use windows::Win32::Graphics::Direct2D::Common::{
    D2D_RECT_F, D2D_SIZE_U, D2D1_ALPHA_MODE_IGNORE, D2D1_ALPHA_MODE_PREMULTIPLIED,
    D2D1_GRADIENT_STOP, D2D1_PIXEL_FORMAT,
};
use windows::Win32::Graphics::Direct2D::{
    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1_CAP_STYLE_ROUND, D2D1_DASH_STYLE_SOLID,
    D2D1_DEBUG_LEVEL_NONE, D2D1_DRAW_TEXT_OPTIONS_CLIP, D2D1_ELLIPSE, D2D1_EXTEND_MODE_CLAMP,
    D2D1_FACTORY_OPTIONS, D2D1_FACTORY_TYPE_SINGLE_THREADED, D2D1_FEATURE_LEVEL_DEFAULT,
    D2D1_GAMMA_2_2, D2D1_HWND_RENDER_TARGET_PROPERTIES, D2D1_LINE_JOIN_ROUND,
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES, D2D1_PRESENT_OPTIONS_NONE,
    D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES, D2D1_RENDER_TARGET_PROPERTIES,
    D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_ROUNDED_RECT,
    D2D1_STROKE_STYLE_PROPERTIES, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE, D2D1CreateFactory,
    ID2D1Bitmap, ID2D1Factory, ID2D1Factory1, ID2D1HwndRenderTarget, ID2D1PathGeometry,
    ID2D1RenderTarget, ID2D1SolidColorBrush, ID2D1StrokeStyle,
};
use windows::Win32::Graphics::DirectWrite::{
    DWRITE_FACTORY_TYPE_SHARED, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL,
    DWRITE_FONT_WEIGHT, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_WEIGHT_NORMAL,
    DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
    DWRITE_PARAGRAPH_ALIGNMENT_NEAR, DWRITE_PIXEL_GEOMETRY_RGB,
    DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
    DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_TEXT_ALIGNMENT, DWRITE_TEXT_ALIGNMENT_CENTER,
    DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_TRIMMING,
    DWRITE_TRIMMING_GRANULARITY_CHARACTER, DWRITE_WORD_WRAPPING_NO_WRAP,
    DWRITE_WORD_WRAPPING_WRAP, DWriteCreateFactory,
    IDWriteFactory, IDWriteFontCollection, IDWriteRenderingParams, IDWriteTextFormat,
    IDWriteTextLayout,
};
use windows::Win32::Graphics::Dwm::{
    DWM_WINDOW_CORNER_PREFERENCE, DWMWA_BORDER_COLOR, DWMWA_USE_IMMERSIVE_DARK_MODE,
    DWMWA_WINDOW_CORNER_PREFERENCE, DWMWCP_DONOTROUND, DWMWCP_ROUND, DwmSetWindowAttribute,
};
use windows::Win32::Graphics::Dxgi::Common::DXGI_FORMAT_B8G8R8A8_UNORM;
use windows::Win32::Graphics::Gdi::{
    CreateRoundRectRgn, DeleteObject, HMONITOR, MONITOR_DEFAULTTONEAREST, MonitorFromWindow,
    SetWindowRgn,
};
use windows::Win32::Graphics::Imaging::{
    CLSID_WICImagingFactory, GUID_WICPixelFormat32bppPBGRA, IWICBitmap, IWICImagingFactory,
    WICBitmapCacheOnDemand, WICBitmapDitherTypeNone, WICBitmapPaletteTypeMedianCut,
    WICDecodeMetadataCacheOnDemand,
};
use windows::Win32::System::Com::{CLSCTX_INPROC_SERVER, CoCreateInstance};
use windows::Win32::System::LibraryLoader::{
    FindResourceW, GetModuleHandleW, LoadResource, LockResource, SizeofResource,
};
use windows::Win32::System::Registry::{HKEY_LOCAL_MACHINE, RRF_RT_REG_SZ, RegGetValueW};
use windows::Win32::UI::HiDpi::{GetDpiForMonitor, MDT_EFFECTIVE_DPI};
use windows::Win32::UI::WindowsAndMessaging::GetClientRect;
use windows::core::{BOOL, Interface, PCWSTR, Result, w};

#[inline]
pub fn pt2(x: f32, y: f32) -> Vector2 {
    Vector2::new(x, y)
}

pub fn to_wide_null(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(std::iter::once(0)).collect()
}

pub fn is_windows_11_or_newer() -> bool {
    static CACHED: OnceLock<bool> = OnceLock::new();
    *CACHED.get_or_init(|| {
        let mut buf = [0u16; 32];
        let mut bytes = (buf.len() * 2) as u32;
        let st = unsafe {
            RegGetValueW(
                HKEY_LOCAL_MACHINE,
                w!("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"),
                w!("CurrentBuildNumber"),
                RRF_RT_REG_SZ,
                None,
                Some(buf.as_mut_ptr() as *mut core::ffi::c_void),
                Some(&mut bytes),
            )
        };
        if st.is_ok() {
            let len = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
            let s = String::from_utf16_lossy(&buf[..len]);
            if let Ok(build) = s.trim().parse::<u32>() {
                return build >= 22000;
            }
        }
        false
    })
}

pub fn monitor_dpi(hmon: HMONITOR) -> u32 {
    let mut dx = 96u32;
    let mut dy = 96u32;
    if unsafe { GetDpiForMonitor(hmon, MDT_EFFECTIVE_DPI, &mut dx, &mut dy) }.is_ok() && dx >= 96 {
        dx
    } else {
        96
    }
}

/// Applies Win11 native rounded corners (`DWMWCP_ROUND` or `DWMWCP_DONOTROUND` when maximized),
/// border tint, and dark mode chrome, or falls back cleanly to `SetWindowRgn` on Windows 10.
pub fn apply_window_frame_chrome(
    hwnd: HWND,
    is_dark: bool,
    dwm_border_colorref: u32,
    width_px: i32,
    height_px: i32,
    dpi: u32,
) {
    apply_window_frame_chrome_ex(hwnd, is_dark, dwm_border_colorref, width_px, height_px, dpi, false);
}

pub fn apply_window_frame_chrome_ex(
    hwnd: HWND,
    is_dark: bool,
    dwm_border_colorref: u32,
    width_px: i32,
    height_px: i32,
    dpi: u32,
    is_maximized: bool,
) {
    let dark_val: i32 = if is_dark { 1 } else { 0 };
    unsafe {
        let _ = DwmSetWindowAttribute(
            hwnd,
            DWMWA_USE_IMMERSIVE_DARK_MODE,
            &dark_val as *const i32 as *const core::ffi::c_void,
            size_of::<i32>() as u32,
        );
    }
    if is_windows_11_or_newer() {
        let pref: DWM_WINDOW_CORNER_PREFERENCE = if is_maximized {
            DWMWCP_DONOTROUND
        } else {
            DWMWCP_ROUND
        };
        let border = COLORREF(dwm_border_colorref);
        unsafe {
            let _ = DwmSetWindowAttribute(
                hwnd,
                DWMWA_WINDOW_CORNER_PREFERENCE,
                &pref as *const DWM_WINDOW_CORNER_PREFERENCE as *const core::ffi::c_void,
                size_of::<DWM_WINDOW_CORNER_PREFERENCE>() as u32,
            );
            let _ = DwmSetWindowAttribute(
                hwnd,
                DWMWA_BORDER_COLOR,
                &border as *const COLORREF as *const core::ffi::c_void,
                size_of::<COLORREF>() as u32,
            );
        }
    } else if is_maximized {
        unsafe {
            let _ = SetWindowRgn(hwnd, None, true);
        }
    } else if width_px > 0 && height_px > 0 {
        let r = ((12.0 * dpi as f32) / 96.0).round() as i32;
        unsafe {
            let rgn = CreateRoundRectRgn(0, 0, width_px + 1, height_px + 1, r * 2, r * 2);
            if !rgn.is_invalid() && SetWindowRgn(hwnd, Some(rgn), true) == 0 {
                let _ = DeleteObject(rgn.into());
            }
        }
    }
}

pub struct TextStyles {
    pub text_size: TextSize,
    pub is_rtl: bool,
    pub display_bold_cta: IDWriteTextFormat,
    pub sans_bold_title: IDWriteTextFormat,
    pub sans_semi_body: IDWriteTextFormat,
    pub sans_reg_menu: IDWriteTextFormat,
    pub sans_semi_ui: IDWriteTextFormat,
    pub sans_reg_ui: IDWriteTextFormat,
    pub sans_reg_sub: IDWriteTextFormat,
    pub mono_reg_ui: IDWriteTextFormat,
    pub mono_reg_tag: IDWriteTextFormat,
    pub sans_bold_doc_h: IDWriteTextFormat,
    pub sans_semi_doc_sub: IDWriteTextFormat,
    pub sans_reg_doc_body: IDWriteTextFormat,
}

pub struct CachedGeometries {
    pub play: Option<ID2D1PathGeometry>,
    pub star_filled: Option<ID2D1PathGeometry>,
    pub star_hollow: Option<ID2D1PathGeometry>,
    pub relaunch_arc: Option<ID2D1PathGeometry>,
}

pub struct D2DFactories {
    pub d2d: ID2D1Factory1,
    pub dwrite: IDWriteFactory,
    pub wic: IWICImagingFactory,
    pub stroke_round: ID2D1StrokeStyle,
    pub geos: CachedGeometries,
    pub font_display: String,
    pub font_sans: String,
    pub font_mono: String,
    styles_cache: RefCell<TextStyles>,
}

impl D2DFactories {
    pub fn new() -> Result<Self> {
        let d2d: ID2D1Factory1 = unsafe {
            D2D1CreateFactory(
                D2D1_FACTORY_TYPE_SINGLE_THREADED,
                Some(&D2D1_FACTORY_OPTIONS {
                    debugLevel: D2D1_DEBUG_LEVEL_NONE,
                }),
            )?
        };
        let dwrite: IDWriteFactory = unsafe { DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED)? };
        let wic: IWICImagingFactory =
            unsafe { CoCreateInstance(&CLSID_WICImagingFactory, None, CLSCTX_INPROC_SERVER)? };

        let mut font_col: Option<IDWriteFontCollection> = None;
        unsafe {
            let _ = dwrite.GetSystemFontCollection(&mut font_col, false);
        }

        let pick_font = |preferred: &str, fallback: &str| -> String {
            if let Some(ref col) = font_col {
                let wname = to_wide_null(preferred);
                let mut idx = 0u32;
                let mut exists = BOOL(0);
                if unsafe { col.FindFamilyName(PCWSTR(wname.as_ptr()), &mut idx, &mut exists) }
                    .is_ok()
                    && exists.as_bool()
                {
                    return preferred.to_string();
                }
            }
            fallback.to_string()
        };

        let font_display = pick_font("Segoe UI Variable Display", "Segoe UI");
        let font_sans = pick_font("Segoe UI Variable Text", "Segoe UI");
        let font_mono = pick_font("Cascadia Mono", "Consolas");

        let stroke_round = unsafe {
            ID2D1Factory::CreateStrokeStyle(
                &d2d,
                &D2D1_STROKE_STYLE_PROPERTIES {
                    startCap: D2D1_CAP_STYLE_ROUND,
                    endCap: D2D1_CAP_STYLE_ROUND,
                    dashCap: D2D1_CAP_STYLE_ROUND,
                    lineJoin: D2D1_LINE_JOIN_ROUND,
                    miterLimit: 10.0,
                    dashStyle: D2D1_DASH_STYLE_SOLID,
                    dashOffset: 0.0,
                },
                None,
            )?
        };

        let geos = build_cached_geometries(&d2d);
        let initial_styles = build_text_styles(
            &dwrite,
            &font_display,
            &font_sans,
            &font_mono,
            TextSize::Normal,
            false,
        )?;

        Ok(Self {
            d2d,
            dwrite,
            wic,
            stroke_round,
            geos,
            font_display,
            font_sans,
            font_mono,
            styles_cache: RefCell::new(initial_styles),
        })
    }

    /// Ensures cached DirectWrite text formats match the active `TextSize` and RTL direction.
    /// Zero allocations on frames where scale & direction are unchanged.
    pub fn ensure_styles(&self, text_size: TextSize, is_rtl: bool) {
        let needs_rebuild = {
            let cur = self.styles_cache.borrow();
            cur.text_size != text_size || cur.is_rtl != is_rtl
        };
        if needs_rebuild {
            if let Ok(fresh) = build_text_styles(
                &self.dwrite,
                &self.font_display,
                &self.font_sans,
                &self.font_mono,
                text_size,
                is_rtl,
            ) {
                *self.styles_cache.borrow_mut() = fresh;
            }
        }
    }

    pub fn styles(&self) -> std::cell::Ref<'_, TextStyles> {
        self.styles_cache.borrow()
    }

    /// Creates crisp ClearType + Natural Symmetric rendering parameters tuned for the monitor.
    pub fn create_crisp_rendering_params(&self, hmon: Option<HMONITOR>) -> Option<IDWriteRenderingParams> {
        unsafe {
            let base = hmon
                .and_then(|m| self.dwrite.CreateMonitorRenderingParams(m).ok())
                .or_else(|| self.dwrite.CreateRenderingParams().ok())?;
            let gamma = base.GetGamma().clamp(1.6, 2.2);
            let geom = base.GetPixelGeometry();
            let pixel_geom = if geom.0 == 0 {
                DWRITE_PIXEL_GEOMETRY_RGB
            } else {
                geom
            };
            // Enhanced contrast = 1.0 + ClearType = 1.0 + Natural Symmetric yields razor-sharp Win11 text!
            self.dwrite
                .CreateCustomRenderingParams(
                    gamma,
                    1.0,
                    1.0,
                    pixel_geom,
                    DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
                )
                .ok()
        }
    }

    pub fn load_png_bytes(
        &self,
        rt: &ID2D1RenderTarget,
        png_bytes: &[u8],
    ) -> Result<ID2D1Bitmap> {
        unsafe {
            let stream = self.wic.CreateStream()?;
            stream.InitializeFromMemory(png_bytes)?;
            let decoder = self.wic.CreateDecoderFromStream(
                &stream,
                std::ptr::null(),
                WICDecodeMetadataCacheOnDemand,
            )?;
            let frame = decoder.GetFrame(0)?;
            let converter = self.wic.CreateFormatConverter()?;
            converter.Initialize(
                &frame,
                &GUID_WICPixelFormat32bppPBGRA,
                WICBitmapDitherTypeNone,
                None,
                0.0,
                WICBitmapPaletteTypeMedianCut,
            )?;
            rt.CreateBitmapFromWicBitmap(&converter, None)
        }
    }

    pub fn load_png_resource(&self, rt: &ID2D1RenderTarget, res_id: u16) -> Result<ID2D1Bitmap> {
        unsafe {
            let hmod = GetModuleHandleW(None)?;
            let hrsrc = FindResourceW(
                Some(hmod.into()),
                PCWSTR(res_id as usize as *const u16),
                PCWSTR(10usize as *const u16), // RT_RCDATA
            );
            if hrsrc.is_invalid() {
                return Err(windows::core::Error::from_thread());
            }
            let hmem = LoadResource(Some(hmod.into()), hrsrc)?;
            let ptr = LockResource(hmem) as *const u8;
            let len = SizeofResource(Some(hmod.into()), hrsrc) as usize;
            if ptr.is_null() || len == 0 {
                return Err(windows::core::Error::from_thread());
            }
            let slice = std::slice::from_raw_parts(ptr, len);
            self.load_png_bytes(rt, slice)
        }
    }

    pub fn create_wic_target(&self, w_px: u32, h_px: u32, dpi: f32) -> Result<(IWICBitmap, ID2D1RenderTarget)> {
        unsafe {
            let wic_bmp = self.wic.CreateBitmap(
                w_px,
                h_px,
                &GUID_WICPixelFormat32bppPBGRA,
                WICBitmapCacheOnDemand,
            )?;
            let props = D2D1_RENDER_TARGET_PROPERTIES {
                r#type: D2D1_RENDER_TARGET_TYPE_DEFAULT,
                pixelFormat: D2D1_PIXEL_FORMAT {
                    format: DXGI_FORMAT_B8G8R8A8_UNORM,
                    alphaMode: D2D1_ALPHA_MODE_PREMULTIPLIED,
                },
                dpiX: dpi,
                dpiY: dpi,
                usage: D2D1_RENDER_TARGET_USAGE_NONE,
                minLevel: D2D1_FEATURE_LEVEL_DEFAULT,
            };
            let rt = self.d2d.CreateWicBitmapRenderTarget(&wic_bmp, &props)?;
            rt.SetDpi(dpi, dpi);
            if let Some(rp) = self.create_crisp_rendering_params(None) {
                rt.SetTextRenderingParams(&rp);
            }
            Ok((wic_bmp, rt))
        }
    }

    pub fn make_layout(
        &self,
        text: &str,
        fmt: &IDWriteTextFormat,
        max_w: f32,
        max_h: f32,
    ) -> Result<IDWriteTextLayout> {
        let wide: Vec<u16> = text.encode_utf16().collect();
        unsafe { self.dwrite.CreateTextLayout(&wide, fmt, max_w.max(1.0), max_h.max(1.0)) }
    }
}

fn build_text_styles(
    dwrite: &IDWriteFactory,
    font_display: &str,
    font_sans: &str,
    font_mono: &str,
    text_size: TextSize,
    is_rtl: bool,
) -> Result<TextStyles> {
    let sc = text_size.font_scale();
    let dir = if is_rtl {
        DWRITE_READING_DIRECTION_RIGHT_TO_LEFT
    } else {
        DWRITE_READING_DIRECTION_LEFT_TO_RIGHT
    };

    let make_fmt = |family: &str,
                    weight: DWRITE_FONT_WEIGHT,
                    base_size: f32,
                    allow_rtl: bool|
     -> Result<IDWriteTextFormat> {
        let wfam = to_wide_null(family);
        let fmt = unsafe {
            dwrite.CreateTextFormat(
                PCWSTR(wfam.as_ptr()),
                None,
                weight,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                (base_size * sc * 2.0).round() * 0.5,
                w!("en-us"),
            )?
        };
        unsafe {
            let _ = fmt.SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            let _ = fmt.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            let _ = fmt.SetReadingDirection(if allow_rtl {
                dir
            } else {
                DWRITE_READING_DIRECTION_LEFT_TO_RIGHT
            });
            if let Ok(sign) = dwrite.CreateEllipsisTrimmingSign(&fmt) {
                let trim = DWRITE_TRIMMING {
                    granularity: DWRITE_TRIMMING_GRANULARITY_CHARACTER,
                    delimiter: 0,
                    delimiterCount: 0,
                };
                let _ = fmt.SetTrimming(&trim, Some(&sign));
            }
        }
        Ok(fmt)
    };

    let make_wrap_fmt = |family: &str,
                         weight: DWRITE_FONT_WEIGHT,
                         base_size: f32,
                         allow_rtl: bool|
     -> Result<IDWriteTextFormat> {
        let wfam = to_wide_null(family);
        let fmt = unsafe {
            dwrite.CreateTextFormat(
                PCWSTR(wfam.as_ptr()),
                None,
                weight,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                (base_size * sc * 2.0).round() * 0.5,
                w!("en-us"),
            )?
        };
        unsafe {
            let _ = fmt.SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            let _ = fmt.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            let _ = fmt.SetReadingDirection(if allow_rtl {
                dir
            } else {
                DWRITE_READING_DIRECTION_LEFT_TO_RIGHT
            });
        }
        Ok(fmt)
    };

    Ok(TextStyles {
        text_size,
        is_rtl,
        display_bold_cta: make_fmt(font_display, DWRITE_FONT_WEIGHT_BOLD, 16.0, true)?,
        sans_bold_title: make_fmt(font_sans, DWRITE_FONT_WEIGHT_BOLD, 14.5, true)?,
        sans_semi_body: make_fmt(font_sans, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.5, true)?,
        sans_reg_menu: make_fmt(font_sans, DWRITE_FONT_WEIGHT_NORMAL, 13.0, true)?,
        sans_semi_ui: make_fmt(font_sans, DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5, true)?,
        sans_reg_ui: make_fmt(font_sans, DWRITE_FONT_WEIGHT_NORMAL, 12.0, true)?,
        sans_reg_sub: make_fmt(font_sans, DWRITE_FONT_WEIGHT_NORMAL, 11.5, true)?,
        mono_reg_ui: make_fmt(font_mono, DWRITE_FONT_WEIGHT_NORMAL, 12.0, false)?,
        mono_reg_tag: make_fmt(font_mono, DWRITE_FONT_WEIGHT_NORMAL, 11.0, false)?,
        sans_bold_doc_h: make_wrap_fmt(font_sans, DWRITE_FONT_WEIGHT_BOLD, 13.0, true)?,
        sans_semi_doc_sub: make_wrap_fmt(font_sans, DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.0, true)?,
        sans_reg_doc_body: make_wrap_fmt(font_sans, DWRITE_FONT_WEIGHT_NORMAL, 11.8, true)?,
    })
}

fn build_cached_geometries(d2d: &ID2D1Factory1) -> CachedGeometries {
    let play = (|| -> Result<ID2D1PathGeometry> {
        let geo = unsafe { d2d.CreatePathGeometry()? };
        let sink = unsafe { geo.Open()? };
        unsafe {
            sink.BeginFigure(
                pt2(-4.2, -5.8),
                windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_BEGIN_FILLED,
            );
            sink.AddLine(pt2(5.8, 0.0));
            sink.AddLine(pt2(-4.2, 5.8));
            sink.EndFigure(windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_END_CLOSED);
            sink.Close()?;
        }
        Ok(geo.into())
    })()
    .ok();

    let make_star = |filled: bool| -> Option<ID2D1PathGeometry> {
        let outer_r = 6.2f32;
        let inner_r = outer_r * 0.44;
        let geo = unsafe { d2d.CreatePathGeometry().ok()? };
        let sink = unsafe { geo.Open().ok()? };
        unsafe {
            for i in 0..10 {
                let r = if i % 2 == 0 { outer_r } else { inner_r };
                let a = -std::f32::consts::FRAC_PI_2 + (i as f32) * (std::f32::consts::PI / 5.0);
                let pt = pt2(a.cos() * r, a.sin() * r);
                if i == 0 {
                    sink.BeginFigure(
                        pt,
                        if filled {
                            windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_BEGIN_FILLED
                        } else {
                            windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_BEGIN_HOLLOW
                        },
                    );
                } else {
                    sink.AddLine(pt);
                }
            }
            sink.EndFigure(windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_END_CLOSED);
            let _ = sink.Close();
        }
        Some(geo.into())
    };

    let relaunch_arc = (|| -> Result<ID2D1PathGeometry> {
        let geo = unsafe { d2d.CreatePathGeometry()? };
        let sink = unsafe { geo.Open()? };
        let r = 6.8f32;
        let start_ang = 0.35f32;
        let sweep = 4.95f32;
        let steps = 22;
        unsafe {
            let (s0, c0) = start_ang.sin_cos();
            sink.BeginFigure(
                pt2(c0 * r, s0 * r),
                windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_BEGIN_HOLLOW,
            );
            for i in 1..=steps {
                let a = start_ang + sweep * (i as f32 / steps as f32);
                let (s, c) = a.sin_cos();
                sink.AddLine(pt2(c * r, s * r));
            }
            sink.EndFigure(windows::Win32::Graphics::Direct2D::Common::D2D1_FIGURE_END_OPEN);
            sink.Close()?;
        }
        Ok(geo.into())
    })()
    .ok();

    CachedGeometries {
        play,
        star_filled: make_star(true),
        star_hollow: make_star(false),
        relaunch_arc,
    }
}

pub struct UiBitmaps {
    pub logo_dark: Option<ID2D1Bitmap>,
    pub logo_light: Option<ID2D1Bitmap>,
    pub toast_dark: Option<ID2D1Bitmap>,
    pub toast_light: Option<ID2D1Bitmap>,
}

impl UiBitmaps {
    pub fn from_resources(f: &D2DFactories, rt: &ID2D1RenderTarget) -> Self {
        Self {
            logo_dark: f.load_png_resource(rt, IDR_CR1M_LOGO_DARK).ok(),
            logo_light: f.load_png_resource(rt, IDR_CR1M_LOGO_LIGHT).ok(),
            toast_dark: f.load_png_resource(rt, IDR_CR1M_TOAST_DARK).ok(),
            toast_light: f.load_png_resource(rt, IDR_CR1M_TOAST_LIGHT).ok(),
        }
    }

    pub fn from_bytes(
        f: &D2DFactories,
        rt: &ID2D1RenderTarget,
        logo_dark: &[u8],
        logo_light: &[u8],
        toast_dark: &[u8],
        toast_light: &[u8],
    ) -> Self {
        Self {
            logo_dark: f.load_png_bytes(rt, logo_dark).ok(),
            logo_light: f.load_png_bytes(rt, logo_light).ok(),
            toast_dark: f.load_png_bytes(rt, toast_dark).ok(),
            toast_light: f.load_png_bytes(rt, toast_light).ok(),
        }
    }
}

/// Hardware Direct2D HWND surface with OPAQUE ClearType rendering + zero-allocation cached brush.
/// Call `discard()` when window is hidden to free 100% of GPU VRAM while idle in system tray!
pub struct HwndD2DSurface {
    pub rt: Option<ID2D1HwndRenderTarget>,
    pub bitmaps: Option<UiBitmaps>,
    pub brush: Option<ID2D1SolidColorBrush>,
}

impl HwndD2DSurface {
    pub fn new() -> Self {
        Self {
            rt: None,
            bitmaps: None,
            brush: None,
        }
    }

    pub fn discard(&mut self) {
        self.brush = None;
        self.bitmaps = None;
        self.rt = None;
    }

    pub fn ensure(&mut self, f: &D2DFactories, hwnd: HWND, dpi: u32) -> Result<()> {
        if self.rt.is_some() {
            return Ok(());
        }
        let mut rc = windows::Win32::Foundation::RECT::default();
        unsafe {
            let _ = GetClientRect(hwnd, &mut rc);
        }
        let w = (rc.right - rc.left).max(1) as u32;
        let h = (rc.bottom - rc.top).max(1) as u32;
        let dpi_f = dpi as f32;
        // CRITICAL FOR SHARPNESS: D2D1_ALPHA_MODE_IGNORE enables full hardware ClearType subpixel AA!
        let props = D2D1_RENDER_TARGET_PROPERTIES {
            r#type: D2D1_RENDER_TARGET_TYPE_DEFAULT,
            pixelFormat: D2D1_PIXEL_FORMAT {
                format: DXGI_FORMAT_B8G8R8A8_UNORM,
                alphaMode: D2D1_ALPHA_MODE_IGNORE,
            },
            dpiX: dpi_f,
            dpiY: dpi_f,
            usage: D2D1_RENDER_TARGET_USAGE_NONE,
            minLevel: D2D1_FEATURE_LEVEL_DEFAULT,
        };
        let hwnd_props = D2D1_HWND_RENDER_TARGET_PROPERTIES {
            hwnd,
            pixelSize: D2D_SIZE_U {
                width: w,
                height: h,
            },
            presentOptions: D2D1_PRESENT_OPTIONS_NONE,
        };
        let rt = unsafe { f.d2d.CreateHwndRenderTarget(&props, &hwnd_props)? };
        let hmon = unsafe { MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) };
        unsafe {
            rt.SetDpi(dpi_f, dpi_f);
            rt.SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
            if let Some(rp) = f.create_crisp_rendering_params(Some(hmon)) {
                rt.SetTextRenderingParams(&rp);
            }
        }
        let base_rt: ID2D1RenderTarget = rt.cast()?;
        let brush = unsafe { base_rt.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF).to_d2d(), None).ok() };
        let bmps = UiBitmaps::from_resources(f, &base_rt);
        self.rt = Some(rt);
        self.brush = brush;
        self.bitmaps = Some(bmps);
        Ok(())
    }

    pub fn resize(&mut self, f: &D2DFactories, hwnd: HWND, w_px: u32, h_px: u32, dpi: u32) {
        if let Some(ref rt) = self.rt {
            let hmon = unsafe { MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) };
            unsafe {
                let _ = rt.Resize(&D2D_SIZE_U {
                    width: w_px.max(1),
                    height: h_px.max(1),
                });
                rt.SetDpi(dpi as f32, dpi as f32);
                rt.SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
                if let Some(rp) = f.create_crisp_rendering_params(Some(hmon)) {
                    rt.SetTextRenderingParams(&rp);
                }
            }
        }
    }

    pub fn end_draw_check(&mut self, res: Result<()>) {
        if let Err(e) = res {
            if e.code() == D2DERR_RECREATE_TARGET {
                self.discard();
            }
        }
    }
}

// =========================================================================
// Shared Direct2D Drawing Primitives (Zero-Churn Reusable Brush)
// =========================================================================

pub struct Canvas<'a> {
    pub rt: &'a ID2D1RenderTarget,
    brush: Option<ID2D1SolidColorBrush>,
    dpi_scale: f32,
}

impl<'a> Canvas<'a> {
    pub fn new(rt: &'a ID2D1RenderTarget, cached_brush: Option<&ID2D1SolidColorBrush>) -> Self {
        let mut dx = 96.0f32;
        let mut dy = 96.0f32;
        unsafe { rt.GetDpi(&mut dx, &mut dy) };
        let brush = cached_brush.cloned().or_else(|| unsafe {
            rt.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF).to_d2d(), None).ok()
        });
        Self {
            rt,
            brush,
            dpi_scale: (dx / 96.0).max(1.0),
        }
    }

    #[inline]
    pub fn snap(&self, v: f32) -> f32 {
        (v * self.dpi_scale).round() / self.dpi_scale
    }

    #[inline]
    pub fn solid(&self, color: Rgba) -> Option<&ID2D1SolidColorBrush> {
        let b = self.brush.as_ref()?;
        unsafe { b.SetColor(&color.to_d2d()) };
        Some(b)
    }

    pub fn fill_rounded_solid(&self, rect: RectF, radius: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            let rr = D2D1_ROUNDED_RECT {
                rect: rect.to_d2d(),
                radiusX: radius,
                radiusY: radius,
            };
            unsafe { self.rt.FillRoundedRectangle(&rr, b) };
        }
    }

    pub fn stroke_rounded(&self, rect: RectF, radius: f32, color: Rgba, width: f32) {
        if let Some(b) = self.solid(color) {
            let rr = D2D1_ROUNDED_RECT {
                rect: rect.to_d2d_hairline(),
                radiusX: radius,
                radiusY: radius,
            };
            unsafe { self.rt.DrawRoundedRectangle(&rr, b, width, None) };
        }
    }

    pub fn fill_rounded_vgrad(&self, rect: RectF, radius: f32, top: Rgba, bottom: Rgba) {
        let stops = [
            D2D1_GRADIENT_STOP {
                position: 0.0,
                color: top.to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 1.0,
                color: bottom.to_d2d(),
            },
        ];
        unsafe {
            if let Ok(coll) =
                self.rt
                    .CreateGradientStopCollection(&stops, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP)
            {
                let props = D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES {
                    startPoint: pt2(rect.x, rect.y),
                    endPoint: pt2(rect.x, rect.bottom()),
                };
                if let Ok(brush) = self.rt.CreateLinearGradientBrush(&props, None, &coll) {
                    let rr = D2D1_ROUNDED_RECT {
                        rect: rect.to_d2d(),
                        radiusX: radius,
                        radiusY: radius,
                    };
                    self.rt.FillRoundedRectangle(&rr, &brush);
                }
            }
        }
    }

    pub fn draw_top_specular_rim(&self, rect: RectF, color: Rgba) {
        let stops = [
            D2D1_GRADIENT_STOP {
                position: 0.0,
                color: color.with_alpha(0.0).to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 0.12,
                color: color.with_alpha(0.0).to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 0.50,
                color: color.to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 0.88,
                color: color.with_alpha(0.0).to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 1.0,
                color: color.with_alpha(0.0).to_d2d(),
            },
        ];
        unsafe {
            if let Ok(coll) =
                self.rt
                    .CreateGradientStopCollection(&stops, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP)
            {
                let y = rect.y + 0.5;
                let props = D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES {
                    startPoint: pt2(rect.x, y),
                    endPoint: pt2(rect.right(), y),
                };
                if let Ok(brush) = self.rt.CreateLinearGradientBrush(&props, None, &coll) {
                    self.rt
                        .DrawLine(pt2(rect.x + 1.0, y), pt2(rect.right() - 1.0, y), &brush, 1.0, None);
                }
            }
        }
    }

    pub fn fill_radial_glow(
        &self,
        cx: f32,
        cy: f32,
        rx: f32,
        ry: f32,
        inner: Rgba,
        mid: Option<(f32, Rgba)>,
    ) {
        let stops3 = [
            D2D1_GRADIENT_STOP {
                position: 0.0,
                color: inner.to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: mid.map(|(p, _)| p).unwrap_or(1.0),
                color: mid.map(|(_, c)| c).unwrap_or(inner.with_alpha(0.0)).to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 1.0,
                color: inner.with_alpha(0.0).to_d2d(),
            },
        ];
        let slice = if mid.is_some() { &stops3[..3] } else { &stops3[..2] };
        unsafe {
            if let Ok(coll) =
                self.rt
                    .CreateGradientStopCollection(slice, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP)
            {
                let props = D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES {
                    center: pt2(cx, cy),
                    gradientOriginOffset: pt2(0.0, 0.0),
                    radiusX: rx,
                    radiusY: ry,
                };
                if let Ok(brush) = self.rt.CreateRadialGradientBrush(&props, None, &coll) {
                    let ell = D2D1_ELLIPSE {
                        point: pt2(cx, cy),
                        radiusX: rx,
                        radiusY: ry,
                    };
                    self.rt.FillEllipse(&ell, &brush);
                }
            }
        }
    }

    pub fn draw_glow_dot(&self, cx: f32, cy: f32, r: f32, color: Rgba) {
        self.fill_radial_glow(cx, cy, r * 2.8, r * 2.8, color.with_alpha(0.45), None);
        if let Some(b) = self.solid(color) {
            let ell = D2D1_ELLIPSE {
                point: pt2(cx, cy),
                radiusX: r,
                radiusY: r,
            };
            unsafe { self.rt.FillEllipse(&ell, b) };
        }
    }

    pub fn draw_bitmap(&self, bmp: &ID2D1Bitmap, rect: RectF, opacity: f32) {
        let dst = rect.to_d2d();
        unsafe {
            self.rt.DrawBitmap(
                bmp,
                Some(&dst),
                opacity,
                D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                None,
            );
        }
    }

    pub fn draw_text(
        &self,
        f: &D2DFactories,
        text: &str,
        fmt: &IDWriteTextFormat,
        rect: RectF,
        color: Rgba,
        align: DWRITE_TEXT_ALIGNMENT,
    ) {
        if text.is_empty() {
            return;
        }
        if let (Some(brush), Ok(layout)) = (self.solid(color), f.make_layout(text, fmt, rect.w, rect.h))
        {
            let ox = self.snap(rect.x);
            let oy = self.snap(rect.y);
            unsafe {
                let _ = layout.SetTextAlignment(align);
                let _ = layout.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                self.rt
                    .DrawTextLayout(pt2(ox, oy), &layout, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }

    pub fn draw_text_left(
        &self,
        f: &D2DFactories,
        text: &str,
        fmt: &IDWriteTextFormat,
        rect: RectF,
        color: Rgba,
    ) {
        self.draw_text(f, text, fmt, rect, color, DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    pub fn draw_text_center(
        &self,
        f: &D2DFactories,
        text: &str,
        fmt: &IDWriteTextFormat,
        rect: RectF,
        color: Rgba,
    ) {
        self.draw_text(f, text, fmt, rect, color, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    pub fn draw_text_right(
        &self,
        f: &D2DFactories,
        text: &str,
        fmt: &IDWriteTextFormat,
        rect: RectF,
        color: Rgba,
    ) {
        self.draw_text(f, text, fmt, rect, color, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    pub fn draw_text_top_left(
        &self,
        f: &D2DFactories,
        text: &str,
        fmt: &IDWriteTextFormat,
        rect: RectF,
        color: Rgba,
    ) {
        if text.is_empty() {
            return;
        }
        if let (Some(brush), Ok(layout)) = (self.solid(color), f.make_layout(text, fmt, rect.w, rect.h))
        {
            let ox = self.snap(rect.x);
            let oy = self.snap(rect.y);
            unsafe {
                let _ = layout.SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                let _ = layout.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                self.rt
                    .DrawTextLayout(pt2(ox, oy), &layout, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }

    pub fn draw_gear_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        let Some(b) = self.solid(color) else { return };
        unsafe {
            self.rt.DrawEllipse(
                &D2D1_ELLIPSE {
                    point: pt2(cx, cy),
                    radiusX: 4.8,
                    radiusY: 4.8,
                },
                b,
                1.4,
                None,
            );
            self.rt.DrawEllipse(
                &D2D1_ELLIPSE {
                    point: pt2(cx, cy),
                    radiusX: 2.1,
                    radiusY: 2.1,
                },
                b,
                1.25,
                None,
            );
            for i in 0..8 {
                let ang = (i as f32) * std::f32::consts::FRAC_PI_4;
                let (s, c) = ang.sin_cos();
                self.rt.DrawLine(
                    pt2(cx + c * 5.2, cy + s * 5.2),
                    pt2(cx + c * 7.2, cy + s * 7.2),
                    b,
                    1.55,
                    &f.stroke_round,
                );
            }
        }
    }

    pub fn draw_min_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            unsafe {
                self.rt.DrawLine(
                    pt2(cx - 5.2, cy + 0.5),
                    pt2(cx + 5.2, cy + 0.5),
                    b,
                    1.45,
                    &f.stroke_round,
                );
            }
        }
    }

    pub fn draw_maximize_icon(&self, cx: f32, cy: f32, color: Rgba) {
        let rc = RectF::new(cx - 4.8, cy - 4.8, 9.6, 9.6);
        self.stroke_rounded(rc, 1.5, color, 1.35);
    }

    pub fn draw_restore_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        let front = RectF::new(cx - 5.0, cy - 2.6, 7.6, 7.6);
        self.stroke_rounded(front, 1.2, color, 1.3);
        if let Some(b) = self.solid(color) {
            unsafe {
                // Top and right edges of the rear window frame
                self.rt.DrawLine(
                    pt2(cx - 2.4, cy - 5.0),
                    pt2(cx + 5.0, cy - 5.0),
                    b,
                    1.3,
                    &f.stroke_round,
                );
                self.rt.DrawLine(
                    pt2(cx + 5.0, cy - 5.0),
                    pt2(cx + 5.0, cy + 2.4),
                    b,
                    1.3,
                    &f.stroke_round,
                );
            }
        }
    }

    pub fn draw_wrapped_text(
        &self,
        f: &D2DFactories,
        text: &str,
        fmt: &IDWriteTextFormat,
        rect: RectF,
        color: Rgba,
    ) {
        if text.is_empty() || rect.w <= 2.0 {
            return;
        }
        if let (Some(brush), Ok(layout)) =
            (self.solid(color), f.make_layout(text, fmt, rect.w, rect.h.max(10_000.0)))
        {
            let ox = self.snap(rect.x);
            let oy = self.snap(rect.y);
            unsafe {
                let _ = layout.SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                let _ = layout.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                self.rt.DrawTextLayout(
                    pt2(ox, oy),
                    &layout,
                    brush,
                    windows::Win32::Graphics::Direct2D::D2D1_DRAW_TEXT_OPTIONS_NONE,
                );
            }
        }
    }

    pub fn draw_close_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            unsafe {
                self.rt.DrawLine(
                    pt2(cx - 4.8, cy - 4.8),
                    pt2(cx + 4.8, cy + 4.8),
                    b,
                    1.45,
                    &f.stroke_round,
                );
                self.rt.DrawLine(
                    pt2(cx + 4.8, cy - 4.8),
                    pt2(cx - 4.8, cy + 4.8),
                    b,
                    1.45,
                    &f.stroke_round,
                );
            }
        }
    }

    pub fn draw_play_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        let (Some(b), Some(geo)) = (self.solid(color), f.geos.play.as_ref()) else {
            return;
        };
        unsafe {
            self.rt.SetTransform(&Matrix3x2::translation(cx, cy));
            self.rt.FillGeometry(geo, b, None);
            self.rt.SetTransform(&Matrix3x2::identity());
        }
    }

    pub fn draw_check_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            unsafe {
                self.rt.DrawLine(
                    pt2(cx - 5.2, cy + 0.3),
                    pt2(cx - 1.4, cy + 4.2),
                    b,
                    2.1,
                    &f.stroke_round,
                );
                self.rt.DrawLine(
                    pt2(cx - 1.4, cy + 4.2),
                    pt2(cx + 5.5, cy - 3.8),
                    b,
                    2.1,
                    &f.stroke_round,
                );
            }
        }
    }

    pub fn draw_relaunch_icon(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        let (Some(b), Some(geo)) = (self.solid(color), f.geos.relaunch_arc.as_ref()) else {
            return;
        };
        let r = 6.8f32;
        let end_ang = 0.35f32 + 4.95f32;
        let (se, ce) = end_ang.sin_cos();
        let tip_x = cx + ce * r;
        let tip_y = cy + se * r;
        let bx = se;
        let by = -ce;
        let nx = ce;
        let ny = se;
        let wing = 3.8f32;
        let side = 2.7f32;
        unsafe {
            self.rt.SetTransform(&Matrix3x2::translation(cx, cy));
            self.rt.DrawGeometry(geo, b, 1.75, &f.stroke_round);
            self.rt.SetTransform(&Matrix3x2::identity());
            self.rt.DrawLine(
                pt2(tip_x + bx * wing + nx * side, tip_y + by * wing + ny * side),
                pt2(tip_x, tip_y),
                b,
                1.75,
                &f.stroke_round,
            );
            self.rt.DrawLine(
                pt2(tip_x + bx * wing - nx * side, tip_y + by * wing - ny * side),
                pt2(tip_x, tip_y),
                b,
                1.75,
                &f.stroke_round,
            );
        }
    }

    pub fn draw_star_icon(&self, f: &D2DFactories, cx: f32, cy: f32, filled: bool, color: Rgba) {
        let Some(b) = self.solid(color) else { return };
        let geo = if filled {
            f.geos.star_filled.as_ref()
        } else {
            f.geos.star_hollow.as_ref()
        };
        let Some(geo) = geo else { return };
        unsafe {
            self.rt.SetTransform(&Matrix3x2::translation(cx, cy));
            if filled {
                self.rt.FillGeometry(geo, b, None);
            } else {
                self.rt.DrawGeometry(geo, b, 1.2, &f.stroke_round);
            }
            self.rt.SetTransform(&Matrix3x2::identity());
        }
    }

    pub fn draw_divider(&self, x1: f32, x2: f32, y: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            unsafe {
                self.rt.DrawLine(pt2(x1, y + 0.5), pt2(x2, y + 0.5), b, 1.0, None);
            }
        }
    }

    pub fn draw_toggle_pill(&self, rect: RectF, is_on: bool, palette: &crate::theme::ThemePalette) {
        let radius = rect.h * 0.5;
        if is_on {
            self.fill_rounded_solid(rect, radius, palette.toggle_on_bg);
            let knob_r = (rect.h - 6.0) * 0.5;
            let knob_cx = rect.right() - 3.0 - knob_r;
            let knob_cy = rect.center_y();
            if let Some(b) = self.solid(palette.toggle_on_knob) {
                unsafe {
                    self.rt.FillEllipse(
                        &D2D1_ELLIPSE {
                            point: pt2(knob_cx, knob_cy),
                            radiusX: knob_r,
                            radiusY: knob_r,
                        },
                        b,
                    );
                }
            }
        } else {
            self.fill_rounded_solid(rect, radius, palette.toggle_off_bg);
            self.stroke_rounded(rect, radius, palette.toggle_off_border, 1.0);
            let knob_r = (rect.h - 6.0) * 0.5;
            let knob_cx = rect.x + 3.0 + knob_r;
            let knob_cy = rect.center_y();
            if let Some(b) = self.solid(palette.toggle_off_knob) {
                unsafe {
                    self.rt.FillEllipse(
                        &D2D1_ELLIPSE {
                            point: pt2(knob_cx, knob_cy),
                            radiusX: knob_r,
                            radiusY: knob_r,
                        },
                        b,
                    );
                }
            }
        }
    }

    pub fn draw_chevron_right(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            unsafe {
                self.rt.DrawLine(pt2(cx - 2.2, cy - 3.8), pt2(cx + 2.2, cy), b, 1.5, &f.stroke_round);
                self.rt.DrawLine(pt2(cx + 2.2, cy), pt2(cx - 2.2, cy + 3.8), b, 1.5, &f.stroke_round);
            }
        }
    }

    pub fn draw_chevron_left(&self, f: &D2DFactories, cx: f32, cy: f32, color: Rgba) {
        if let Some(b) = self.solid(color) {
            unsafe {
                self.rt.DrawLine(pt2(cx + 2.2, cy - 3.8), pt2(cx - 2.2, cy), b, 1.5, &f.stroke_round);
                self.rt.DrawLine(pt2(cx - 2.2, cy), pt2(cx + 2.2, cy + 3.8), b, 1.5, &f.stroke_round);
            }
        }
    }

    pub fn with_clip<F: FnOnce()>(&self, rect: RectF, func: F) {
        let r: D2D_RECT_F = rect.to_d2d();
        unsafe {
            self.rt.PushAxisAlignedClip(
                &r,
                windows::Win32::Graphics::Direct2D::D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
            );
        }
        func();
        unsafe {
            self.rt.PopAxisAlignedClip();
        }
    }
}

pub fn measure_text_width(f: &D2DFactories, text: &str, fmt: &IDWriteTextFormat) -> f32 {
    if text.is_empty() {
        return 0.0;
    }
    if let Ok(layout) = f.make_layout(text, fmt, 1000.0, 48.0) {
        let mut metrics = Default::default();
        if unsafe { layout.GetMetrics(&mut metrics) }.is_ok() {
            return metrics.widthIncludingTrailingWhitespace;
        }
    }
    0.0
}

pub fn measure_wrapped_text_height(
    f: &D2DFactories,
    text: &str,
    fmt: &IDWriteTextFormat,
    max_w: f32,
) -> f32 {
    if text.is_empty() || max_w <= 2.0 {
        return 0.0;
    }
    if let Ok(layout) = f.make_layout(text, fmt, max_w, 100_000.0) {
        let mut metrics = Default::default();
        if unsafe { layout.GetMetrics(&mut metrics) }.is_ok() {
            return metrics.height.ceil();
        }
    }
    0.0
}
