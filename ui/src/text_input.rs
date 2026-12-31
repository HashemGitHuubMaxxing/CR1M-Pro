use crate::d2d::{Canvas, D2DFactories, pt2};
use crate::layout::RectF;
use crate::theme::ThemePalette;
use windows::Win32::Foundation::{GlobalFree, HANDLE, HGLOBAL, HWND};
use windows::Win32::Graphics::DirectWrite::{
    DWRITE_HIT_TEST_METRICS, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, DWRITE_TEXT_ALIGNMENT_LEADING,
};
use windows::Win32::System::DataExchange::{
    CloseClipboard, EmptyClipboard, GetClipboardData, OpenClipboard, SetClipboardData,
};
use windows::Win32::System::Memory::{GMEM_MOVEABLE, GlobalAlloc, GlobalLock, GlobalUnlock};
use windows::Win32::UI::Input::KeyboardAndMouse::{
    GetKeyState, VK_BACK, VK_CONTROL, VK_DELETE, VK_END, VK_HOME, VK_LEFT, VK_RETURN, VK_RIGHT,
    VK_SHIFT,
};

const CF_UNICODETEXT_FMT: u32 = 13;
const MAX_KEY_CHARS: usize = 36;

#[derive(Debug, Default, Clone)]
pub struct KeyTextInput {
    pub text: String,
    pub caret: usize,
    pub sel_anchor: usize,
    pub focused: bool,
    pub caret_visible: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InputAction {
    None,
    Changed,
    Submit,
}

pub fn sanitize_key_paste(raw: &str) -> String {
    let mut out = String::with_capacity(raw.len().min(MAX_KEY_CHARS));
    for ch in raw.chars() {
        let mapped = match ch {
            '\u{2010}' | '\u{2011}' | '\u{2012}' | '\u{2013}' | '\u{2014}' | '\u{2212}' => '-',
            c if c.is_ascii_alphanumeric() => c.to_ascii_uppercase(),
            '-' => '-',
            _ => continue,
        };
        if out.len() >= MAX_KEY_CHARS {
            break;
        }
        out.push(mapped);
    }
    out
}

impl KeyTextInput {
    pub fn char_count(&self) -> usize {
        self.text.chars().count()
    }

    fn byte_index(&self, char_idx: usize) -> usize {
        self.text
            .char_indices()
            .nth(char_idx)
            .map(|(i, _)| i)
            .unwrap_or(self.text.len())
    }

    pub fn selection_range(&self) -> (usize, usize) {
        if self.caret <= self.sel_anchor {
            (self.caret, self.sel_anchor)
        } else {
            (self.sel_anchor, self.caret)
        }
    }

    pub fn has_selection(&self) -> bool {
        self.caret != self.sel_anchor
    }

    pub fn selected_text(&self) -> &str {
        let (a, b) = self.selection_range();
        let ba = self.byte_index(a);
        let bb = self.byte_index(b);
        &self.text[ba..bb]
    }

    pub fn delete_selection(&mut self) -> bool {
        if !self.has_selection() {
            return false;
        }
        let (a, b) = self.selection_range();
        let ba = self.byte_index(a);
        let bb = self.byte_index(b);
        self.text.replace_range(ba..bb, "");
        self.caret = a;
        self.sel_anchor = a;
        true
    }

    pub fn insert_str(&mut self, raw: &str) -> bool {
        let clean = sanitize_key_paste(raw);
        if clean.is_empty() && !self.has_selection() {
            return false;
        }
        let mut changed = self.delete_selection();
        let avail = MAX_KEY_CHARS.saturating_sub(self.char_count());
        let to_insert: String = clean.chars().take(avail).collect();
        if !to_insert.is_empty() {
            let bi = self.byte_index(self.caret);
            self.text.insert_str(bi, &to_insert);
            self.caret += to_insert.chars().count();
            self.sel_anchor = self.caret;
            changed = true;
        }
        self.caret_visible = true;
        changed
    }

    pub fn select_all(&mut self) {
        self.sel_anchor = 0;
        self.caret = self.char_count();
        self.caret_visible = true;
    }

    pub fn clear(&mut self) {
        self.text.clear();
        self.caret = 0;
        self.sel_anchor = 0;
    }

    pub fn set_focus(&mut self, focus: bool) {
        self.focused = focus;
        self.caret_visible = focus;
        if focus && !self.text.is_empty() {
            self.caret = self.char_count();
            self.sel_anchor = self.caret;
        }
    }

    pub fn blink_tick(&mut self) -> bool {
        if !self.focused {
            return false;
        }
        self.caret_visible = !self.caret_visible;
        true
    }

    pub fn handle_char(&mut self, ch: u32) -> InputAction {
        if !self.focused || ch < 0x20 || ch == 0x7F {
            return InputAction::None;
        }
        if let Some(c) = char::from_u32(ch) {
            let mut s = [0u8; 4];
            let slice = c.encode_utf8(&mut s);
            if self.insert_str(slice) {
                return InputAction::Changed;
            }
        }
        InputAction::None
    }

    pub fn handle_keydown(&mut self, vk: u16, hwnd: HWND) -> InputAction {
        if !self.focused {
            return InputAction::None;
        }
        let ctrl = unsafe { (GetKeyState(VK_CONTROL.0 as i32) as u16 & 0x8000) != 0 };
        let shift = unsafe { (GetKeyState(VK_SHIFT.0 as i32) as u16 & 0x8000) != 0 };

        if ctrl {
            match vk {
                0x56 => {
                    if let Some(clip) = read_clipboard_unicode_text(hwnd) {
                        if self.insert_str(&clip) {
                            return InputAction::Changed;
                        }
                    }
                    return InputAction::None;
                }
                0x41 => {
                    self.select_all();
                    return InputAction::Changed;
                }
                0x43 => {
                    let copy = if self.has_selection() {
                        self.selected_text().to_string()
                    } else {
                        self.text.clone()
                    };
                    if !copy.is_empty() {
                        write_clipboard_unicode_text(hwnd, &copy);
                    }
                    return InputAction::None;
                }
                0x58 => {
                    let cut = if self.has_selection() {
                        self.selected_text().to_string()
                    } else {
                        self.text.clone()
                    };
                    if !cut.is_empty() {
                        write_clipboard_unicode_text(hwnd, &cut);
                        if self.has_selection() {
                            self.delete_selection();
                        } else {
                            self.clear();
                        }
                        return InputAction::Changed;
                    }
                    return InputAction::None;
                }
                _ => return InputAction::None,
            }
        }

        if vk == VK_RETURN.0 {
            return InputAction::Submit;
        }
        if vk == VK_BACK.0 {
            if self.delete_selection() {
                self.caret_visible = true;
                return InputAction::Changed;
            }
            if self.caret > 0 {
                let start = self.byte_index(self.caret - 1);
                let end = self.byte_index(self.caret);
                self.text.replace_range(start..end, "");
                self.caret -= 1;
                self.sel_anchor = self.caret;
                self.caret_visible = true;
                return InputAction::Changed;
            }
            return InputAction::None;
        }
        if vk == VK_DELETE.0 {
            if self.delete_selection() {
                self.caret_visible = true;
                return InputAction::Changed;
            }
            let len = self.char_count();
            if self.caret < len {
                let start = self.byte_index(self.caret);
                let end = self.byte_index(self.caret + 1);
                self.text.replace_range(start..end, "");
                self.caret_visible = true;
                return InputAction::Changed;
            }
            return InputAction::None;
        }
        if vk == VK_LEFT.0 {
            if self.caret > 0 {
                self.caret -= 1;
            }
            if !shift {
                self.sel_anchor = self.caret;
            }
            self.caret_visible = true;
            return InputAction::Changed;
        }
        if vk == VK_RIGHT.0 {
            let len = self.char_count();
            if self.caret < len {
                self.caret += 1;
            }
            if !shift {
                self.sel_anchor = self.caret;
            }
            self.caret_visible = true;
            return InputAction::Changed;
        }
        if vk == VK_HOME.0 {
            self.caret = 0;
            if !shift {
                self.sel_anchor = 0;
            }
            self.caret_visible = true;
            return InputAction::Changed;
        }
        if vk == VK_END.0 {
            self.caret = self.char_count();
            if !shift {
                self.sel_anchor = self.caret;
            }
            self.caret_visible = true;
            return InputAction::Changed;
        }
        InputAction::None
    }

    pub fn render(
        &self,
        c: &Canvas<'_>,
        f: &D2DFactories,
        rect: RectF,
        placeholder: &str,
        palette: &ThemePalette,
    ) {
        let styles = f.styles();
        c.with_clip(rect, || {
            let display_str = if self.text.is_empty() {
                placeholder
            } else {
                self.text.as_str()
            };
            let color = if self.text.is_empty() {
                palette.ink_3
            } else {
                palette.ink
            };
            // Always LTR monospace for license keys (placeholder uses UI font if non-ASCII)
            let fmt = if self.text.is_empty() {
                &styles.sans_reg_ui
            } else {
                &styles.mono_reg_ui
            };
            let Ok(layout) = f.make_layout(display_str, fmt, 2000.0, rect.h) else {
                return;
            };
            unsafe {
                let _ = layout.SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                let _ = layout.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }

            let mut caret_x = 0.0f32;
            let mut scroll_x = 0.0f32;
            if !self.text.is_empty() {
                let mut cx = 0.0f32;
                let mut cy = 0.0f32;
                let mut m = DWRITE_HIT_TEST_METRICS::default();
                if unsafe { layout.HitTestTextPosition(self.caret as u32, false, &mut cx, &mut cy, &mut m) }.is_ok() {
                    caret_x = cx;
                }
                if caret_x > rect.w - 6.0 {
                    scroll_x = caret_x - (rect.w - 6.0);
                }
            }

            if self.focused && self.has_selection() && !self.text.is_empty() {
                let (a, b) = self.selection_range();
                let (mut x1, mut y1, mut m1) = (0.0f32, 0.0f32, DWRITE_HIT_TEST_METRICS::default());
                let (mut x2, mut y2, mut m2) = (0.0f32, 0.0f32, DWRITE_HIT_TEST_METRICS::default());
                unsafe {
                    let _ = layout.HitTestTextPosition(a as u32, false, &mut x1, &mut y1, &mut m1);
                    let _ = layout.HitTestTextPosition(b as u32, false, &mut x2, &mut y2, &mut m2);
                }
                let sel_rect = RectF::new(
                    rect.x + x1 - scroll_x,
                    rect.y + 6.0,
                    (x2 - x1).max(2.0),
                    rect.h - 12.0,
                );
                let sel_col = if palette.is_dark {
                    palette.ink.with_alpha(0.22)
                } else {
                    palette.ink.with_alpha(0.16)
                };
                c.fill_rounded_solid(sel_rect, 3.0, sel_col);
            }

            if let Some(brush) = c.solid(color) {
                let placeholder_pad = if self.text.is_empty() && self.focused {
                    3.0
                } else {
                    0.0
                };
                let ox = c.snap(rect.x + placeholder_pad - scroll_x);
                let oy = c.snap(rect.y);
                unsafe {
                    c.rt.DrawTextLayout(
                        pt2(ox, oy),
                        &layout,
                        brush,
                        windows::Win32::Graphics::Direct2D::D2D1_DRAW_TEXT_OPTIONS_NONE,
                    );
                }
            }

            if self.focused && self.caret_visible {
                let cx = c.snap(rect.x + caret_x - scroll_x) + 0.5;
                if let Some(cb) = c.solid(palette.ink) {
                    unsafe {
                        c.rt.DrawLine(
                            pt2(cx, rect.y + 7.0),
                            pt2(cx, rect.bottom() - 7.0),
                            cb,
                            1.35,
                            None,
                        );
                    }
                }
            }
        });
    }
}

pub fn read_clipboard_unicode_text(hwnd: HWND) -> Option<String> {
    unsafe {
        if OpenClipboard(Some(hwnd)).is_err() {
            return None;
        }
        let result = (|| -> Option<String> {
            let h = GetClipboardData(CF_UNICODETEXT_FMT).ok()?;
            let hglobal = HGLOBAL(h.0);
            let ptr = GlobalLock(hglobal) as *const u16;
            if ptr.is_null() {
                return None;
            }
            let mut len = 0usize;
            while len < 512 && *ptr.add(len) != 0 {
                len += 1;
            }
            let slice = std::slice::from_raw_parts(ptr, len);
            let s = String::from_utf16_lossy(slice);
            let _ = GlobalUnlock(hglobal);
            Some(s)
        })();
        let _ = CloseClipboard();
        result
    }
}

pub fn write_clipboard_unicode_text(hwnd: HWND, text: &str) {
    let wide: Vec<u16> = text.encode_utf16().chain(std::iter::once(0)).collect();
    let bytes = wide.len() * 2;
    unsafe {
        if OpenClipboard(Some(hwnd)).is_err() {
            return;
        }
        if EmptyClipboard().is_ok() {
            if let Ok(hmem) = GlobalAlloc(GMEM_MOVEABLE, bytes) {
                let ptr = GlobalLock(hmem) as *mut u16;
                if !ptr.is_null() {
                    std::ptr::copy_nonoverlapping(wide.as_ptr(), ptr, wide.len());
                    let _ = GlobalUnlock(hmem);
                    if SetClipboardData(CF_UNICODETEXT_FMT, Some(HANDLE(hmem.0))).is_err() {
                        let _ = GlobalFree(Some(hmem));
                    }
                } else {
                    let _ = GlobalFree(Some(hmem));
                }
            }
        }
        let _ = CloseClipboard();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sanitizes_license_paste_with_unicode_dashes_and_spaces() {
        assert_eq!(
            sanitize_key_paste("  cr1m\u{2013}ab12\u{2014}cd34-ef56 \r\n"),
            "CR1M-AB12-CD34-EF56"
        );
    }

    #[test]
    fn ignores_control_chars_and_handles_selection_edit() {
        let mut inp = KeyTextInput::default();
        inp.set_focus(true);
        assert_eq!(inp.handle_char(0x16), InputAction::None);
        assert_eq!(inp.handle_char(0x01), InputAction::None);
        assert_eq!(inp.handle_char('c' as u32), InputAction::Changed);
        assert_eq!(inp.handle_char('r' as u32), InputAction::Changed);
        assert_eq!(inp.text, "CR");
        inp.select_all();
        assert!(inp.insert_str("cr1m-1111-2222-3333"));
        assert_eq!(inp.text, "CR1M-1111-2222-3333");
        assert_eq!(inp.caret, 19);
    }
}
