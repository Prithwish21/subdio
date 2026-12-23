//! Eases the window in and out.
//!
//! Windows puts a hidden window on screen in one step, before the page inside
//! has drawn anything. Here the window comes up fully transparent, the page is
//! woken behind it, and once the page has a picture the whole window fades in.
//! The compositor does the blending, so the page never redraws for it, and
//! nothing is left running afterwards.

use std::sync::{Condvar, Mutex};
use std::time::{Duration, Instant};

use tauri::{Manager, WebviewWindow};
use windows::core::BOOL;
use windows::Win32::Foundation::{COLORREF, HWND};
use windows::Win32::Graphics::Dwm::{
    DwmFlush, DwmSetWindowAttribute, DWMWA_CLOAK, DWMWA_TRANSITIONS_FORCEDISABLED, DWMWINDOWATTRIBUTE,
};
use windows::Win32::UI::WindowsAndMessaging::{
    GetWindowLongPtrW, SetLayeredWindowAttributes, SetWindowLongPtrW, SystemParametersInfoW, GWL_EXSTYLE, LWA_ALPHA,
    SPI_GETCLIENTAREAANIMATION, SYSTEM_PARAMETERS_INFO_UPDATE_FLAGS, WS_EX_LAYERED,
};

const OPENING: Duration = Duration::from_millis(260);
const CLOSING: Duration = Duration::from_millis(150);

#[derive(Default)]
pub struct Curtain {
    state: Mutex<State>,
    painted: Condvar,
}

#[derive(Default)]
struct State {
    /// Counts up with every open and close. A fade stops when it is outdated.
    turn: u32,
    painted: bool,
    opacity: f32,
    closing: bool,
}

impl Curtain {
    /// The page has drawn its first frame since it was woken.
    pub fn painted(&self) {
        self.state.lock().unwrap().painted = true;
        self.painted.notify_all();
    }

    pub fn is_closing(&self) -> bool {
        self.state.lock().unwrap().closing
    }

    fn next_turn(&self, closing: bool) -> u32 {
        let mut s = self.state.lock().unwrap();
        s.turn += 1;
        s.closing = closing;
        s.turn
    }
}

/// Fades the window in. `present` has to show the window and wake its page. The
/// fade waits for the page to draw, but never longer than `patience`.
/// Call this on the main thread.
pub fn open(window: &WebviewWindow, patience: Duration, present: impl FnOnce()) {
    let Ok(hwnd) = window.hwnd() else { return present() };
    let curtain = window.state::<Curtain>();
    let turn = curtain.next_turn(false);
    {
        let mut s = curtain.state.lock().unwrap();
        s.opacity = 0.0;
        s.painted = false;
    }
    // Showing a window resets its styles, so it can only be made transparent
    // afterwards. Cloaking keeps it off the screen until then.
    set_attribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, true);
    set_attribute(hwnd, DWMWA_CLOAK, true);
    present();
    set_layered(hwnd, true);
    set_opacity(hwnd, 0.0);
    set_attribute(hwnd, DWMWA_CLOAK, false);
    fade(window, turn, 1.0, patience, |_| {});
}

/// Turns a window that is fading out around, from where it is.
pub fn reopen(window: &WebviewWindow) {
    let turn = window.state::<Curtain>().next_turn(false);
    fade(window, turn, 1.0, Duration::ZERO, |_| {});
}

/// Fades the window out, then runs `done` on the main thread, unless the window
/// was opened again in the meantime. Call this on the main thread.
pub fn close(window: &WebviewWindow, done: impl FnOnce(&WebviewWindow) + Send + 'static) {
    let Ok(hwnd) = window.hwnd() else { return done(window) };
    let curtain = window.state::<Curtain>();
    if curtain.is_closing() {
        return;
    }
    let turn = curtain.next_turn(true);
    set_attribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, true);
    set_layered(hwnd, true);
    set_opacity(hwnd, curtain.state.lock().unwrap().opacity);
    fade(window, turn, 0.0, Duration::ZERO, done);
}

fn fade(
    window: &WebviewWindow,
    turn: u32,
    to: f32,
    patience: Duration,
    done: impl FnOnce(&WebviewWindow) + Send + 'static,
) {
    let window = window.clone();
    std::thread::spawn(move || {
        let Ok(hwnd) = window.hwnd() else { return };
        let curtain = window.state::<Curtain>();
        let waiting = curtain.state.lock().unwrap();
        let (s, _) =
            curtain.painted.wait_timeout_while(waiting, patience, |s| !s.painted && s.turn == turn).unwrap();
        let from = s.opacity;
        drop(s);

        let length = match (animations_enabled(), to > from) {
            (false, _) => Duration::ZERO,
            (true, true) => OPENING,
            (true, false) => CLOSING,
        };
        let began = Instant::now();
        loop {
            let progress = progress(began.elapsed(), length);
            {
                let mut s = curtain.state.lock().unwrap();
                if s.turn != turn {
                    return;
                }
                s.opacity = from + (to - from) * ease_out(progress);
                set_opacity(hwnd, s.opacity);
            }
            if progress >= 1.0 {
                break;
            }
            // Returns with the next frame of the display, at any refresh rate.
            if unsafe { DwmFlush() }.is_err() {
                std::thread::sleep(Duration::from_millis(8));
            }
        }

        let handle = window.clone();
        let _ = handle.run_on_main_thread(move || {
            let curtain = window.state::<Curtain>();
            if curtain.state.lock().unwrap().turn != turn {
                return;
            }
            done(&window);
            curtain.state.lock().unwrap().closing = false;
            if let Ok(hwnd) = window.hwnd() {
                set_layered(hwnd, false);
                set_attribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, false);
            }
        });
    });
}

fn progress(elapsed: Duration, length: Duration) -> f32 {
    if length.is_zero() {
        return 1.0;
    }
    (elapsed.as_secs_f32() / length.as_secs_f32()).min(1.0)
}

fn ease_out(t: f32) -> f32 {
    1.0 - (1.0 - t).powi(3)
}

/// Follows "Animation effects" in the Windows accessibility settings.
fn animations_enabled() -> bool {
    let mut enabled = BOOL(1);
    let _ = unsafe {
        SystemParametersInfoW(
            SPI_GETCLIENTAREAANIMATION,
            0,
            Some(&mut enabled as *mut BOOL as *mut _),
            SYSTEM_PARAMETERS_INFO_UPDATE_FLAGS(0),
        )
    };
    enabled.as_bool()
}

fn set_opacity(hwnd: HWND, opacity: f32) {
    let _ = unsafe { SetLayeredWindowAttributes(hwnd, COLORREF(0), (opacity * 255.0).round() as u8, LWA_ALPHA) };
}

/// Only a layered window can be transparent. It costs the compositor a little
/// extra, so the style is taken off again when the fade is over.
fn set_layered(hwnd: HWND, layered: bool) {
    let flag = WS_EX_LAYERED.0 as isize;
    unsafe {
        let style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, if layered { style | flag } else { style & !flag });
    }
}

fn set_attribute(hwnd: HWND, attribute: DWMWINDOWATTRIBUTE, on: bool) {
    let value = BOOL::from(on);
    let _ = unsafe {
        DwmSetWindowAttribute(hwnd, attribute, &value as *const BOOL as *const _, size_of::<BOOL>() as u32)
    };
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_fade_starts_and_ends_exactly() {
        assert_eq!(ease_out(progress(Duration::ZERO, OPENING)), 0.0);
        assert_eq!(ease_out(progress(OPENING, OPENING)), 1.0);
        assert_eq!(ease_out(progress(OPENING * 4, OPENING)), 1.0);
        // With animations turned off in Windows there is nothing to wait for.
        assert_eq!(progress(Duration::ZERO, Duration::ZERO), 1.0);
    }

    #[test]
    fn a_newer_turn_outdates_the_last_one() {
        let curtain = Curtain::default();
        let closing = curtain.next_turn(true);
        assert!(curtain.is_closing());
        let opening = curtain.next_turn(false);
        assert!(!curtain.is_closing());
        assert_ne!(closing, opening);
    }
}
