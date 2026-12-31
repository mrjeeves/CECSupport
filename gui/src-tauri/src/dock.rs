//! Local Windows main-window adapter. No support, chat or device data crosses
//! this boundary. Geometry and update indicators are owned by the UI thread.
use std::cell::RefCell;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use tauri::{Emitter, Manager};
use webview2_com::Microsoft::Web::WebView2::Win32::ICoreWebView2Controller;
use windows::Win32::Foundation::{HWND, RECT};
use windows_sys::Win32::{
    Foundation::HWND as RawWindow,
    UI::{
        Shell::{DefSubclassProc, RemoveWindowSubclass, SetWindowSubclass},
        WindowsAndMessaging::{
            GetParent, GetPropW, GetWindowLongW, RegisterWindowMessageW, SetWindowLongW,
            SetWindowPos, ShowWindow, GWL_STYLE, HWND_BOTTOM, SIZE_MINIMIZED, SWP_FRAMECHANGED,
            SWP_HIDEWINDOW, SWP_NOACTIVATE, SWP_SHOWWINDOW, SW_SHOWNOACTIVATE, WINDOWPOS,
            WM_NCDESTROY, WM_SIZE, WM_WINDOWPOSCHANGED, WS_CLIPSIBLINGS,
        },
    },
};

const PRODUCT_ID: u32 = 4;
// Layout flags and physical header/footer sizes are published atomically.
static MODE: AtomicU32 = AtomicU32::new(0);
thread_local! {
    static HOST: RefCell<Option<Host>> = const { RefCell::new(None) };
}

#[link(name = "user32")]
extern "system" {
    fn GetDpiForWindow(root: RawWindow) -> u32;
}

extern "system" {
    fn CecDockHeaderHeightAtDpi(width: i32, height: i32, dpi: u32) -> i32;
    fn CecDockFooterHeightAtDpi(dpi: u32) -> i32;
    fn CecDockAttach(root: RawWindow, id: u32) -> i32;
    fn CecMarketplaceAttach(root: RawWindow) -> i32;
    fn CecDockArea(root: RawWindow, rect: *mut RECT) -> i32;
    fn CecDockUpdate(root: RawWindow, stage: u32);
    fn CecDockResuming(root: RawWindow) -> i32;
    fn CecDockReady(root: RawWindow);
}

#[derive(Clone)]
struct Host {
    root: RawWindow,
    view: ICoreWebView2Controller,
    main: tauri::WebviewWindow,
}

pub fn mode() -> (&'static str, u32, bool, u32) {
    let value = MODE.load(Ordering::Relaxed);
    let layout = match value & 3 {
        1 => "standalone",
        2 => "grouped",
        _ => "none",
    };
    (layout, (value >> 8) & 4095, value & 4 != 0, value >> 20)
}

impl Host {
    // Wry resizes its container to the whole client on WM_SIZE. Apply the
    // SDK rectangle afterwards, in physical pixels, including on a tab swap.
    unsafe fn fit(&self) {
        let mut r = RECT::default();
        if CecDockArea(self.root, &mut r) == 0 || r.right <= r.left || r.bottom <= r.top {
            return;
        }
        let mut container = HWND::default();
        if self.view.ParentWindow(&mut container).is_err() {
            return;
        }
        let bounds = if container.0 == self.root {
            r
        } else {
            if GetParent(container.0) != self.root {
                return;
            }
            let width = r.right - r.left;
            let height = r.bottom - r.top;
            place_content(container.0, r);
            RECT {
                left: 0,
                top: 0,
                right: width,
                bottom: height,
            }
        };
        if self.view.SetBounds(bounds).is_err() {
            return;
        }
        let header = CecDockHeaderHeightAtDpi(
            r.right - r.left,
            r.bottom - r.top,
            GetDpiForWindow(self.root),
        )
        .max(0) as u32;
        let footer = CecDockFooterHeightAtDpi(GetDpiForWindow(self.root)).clamp(0, 4095) as u32;
        // The open drawer also owns the left inset when alone. In either
        // case keep automatic window fitting off until it releases that space.
        let placement = if r.left > 0 {
            6
        } else if r.top > 0 {
            2
        } else {
            1
        };
        let next = (footer << 20) | (header.min(4095) << 8) | placement;
        if MODE.swap(next, Ordering::Relaxed) != next {
            let _ = self.main.emit_to("main", "cec-layout", mode());
        }
    }
}

// The standalone grip is a native sibling over the left of the WebView.
// Wry creates its full-client child with WS_CLIPCHILDREN only. Keep this
// child behind the native controls and exclude their pixels from its paint.
unsafe fn place_content(container: RawWindow, area: RECT) {
    let style = GetWindowLongW(container, GWL_STYLE) as u32;
    let mut flags = SWP_NOACTIVATE;
    if style & WS_CLIPSIBLINGS == 0 {
        SetWindowLongW(container, GWL_STYLE, (style | WS_CLIPSIBLINGS) as i32);
        flags |= SWP_FRAMECHANGED;
    }
    SetWindowPos(
        container,
        HWND_BOTTOM,
        area.left,
        area.top,
        area.right - area.left,
        area.bottom - area.top,
        flags,
    );
}

unsafe extern "system" fn subclass(
    hwnd: RawWindow,
    msg: u32,
    wp: usize,
    lp: isize,
    id: usize,
    layout: usize,
) -> isize {
    if msg == WM_NCDESTROY {
        RemoveWindowSubclass(hwnd, Some(subclass), id);
        HOST.with(|slot| slot.take());
        MODE.store(0, Ordering::Relaxed);
    }
    let result = DefSubclassProc(hwnd, msg, wp, lp);
    if msg as usize == layout || (msg == WM_SIZE && wp != SIZE_MINIMIZED as usize) {
        // Do not hold a borrow across Windows/COM calls, which may reenter.
        if let Some(host) = HOST.with(|slot| slot.borrow().clone()) {
            if host.root == hwnd {
                host.fit();
            }
        }
    }
    // Direct Win32 parking can bypass Tao resize events on same-size tab swaps.
    if msg == WM_WINDOWPOSCHANGED
        && lp != 0
        && (*(lp as *const WINDOWPOS)).flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW) != 0
    {
        if let Some(host) = HOST.with(|slot| slot.borrow().clone()) {
            if host.root == hwnd {
                crate::webview_memory::sync(host.main.app_handle());
            }
        }
    }
    result
}

// UI thread only. Tao can still believe a parked main window is visible.
// A native show lets the dock take its own tab before the ordinary focus request.
pub fn reveal_parked() {
    if let Some(host) = HOST.with(|slot| slot.borrow().clone()) {
        unsafe {
            if CecDockResuming(host.root) == 0
                && !GetPropW(host.root, windows_sys::w!("CEC.Workspace.1.Parked")).is_null()
            {
                ShowWindow(host.root, SW_SHOWNOACTIVATE);
            }
        }
    }
}

pub fn attach(app: &tauri::AppHandle) {
    let Some(main) = app.get_webview_window("main") else {
        return;
    };
    let window = main.clone();
    // SAFETY: Tauri dispatches with_webview on the window's owning UI thread.
    // Keep the controller on that same thread until the host is destroyed.
    if let Err(error) = window.with_webview(move |webview| unsafe {
        let Ok(root) = main.hwnd() else { return };
        let layout = RegisterWindowMessageW(windows_sys::w!("CEC.Workspace.1.Layout"));
        if layout == 0 || CecDockAttach(root.0, PRODUCT_ID) == 0 {
            tracing::warn!("Critical Support docking unavailable");
            return;
        }
        if SetWindowSubclass(root.0, Some(subclass), PRODUCT_ID as usize, layout as usize) == 0 {
            tracing::warn!("Could not attach Critical Support layout");
            return;
        }
        let host = Host {
            root: root.0,
            view: webview.controller(),
            main,
        };
        HOST.with(|slot| slot.replace(Some(host.clone())));
        if CecMarketplaceAttach(root.0) == 0 {
            tracing::warn!("Critical Support Applications drawer unavailable");
        }
        host.fit();
    }) {
        tracing::warn!("Critical Support window unavailable: {error}");
    }
}

// Consult the UI-thread reservation before any startup visibility change.
pub fn resuming() -> bool {
    HOST.with(|slot| slot.borrow().clone())
        .is_some_and(|host| unsafe { CecDockResuming(host.root) != 0 })
}

pub fn ready(app: &tauri::AppHandle) {
    let _ = app.run_on_main_thread(|| {
        if let Some(host) = HOST.with(|slot| slot.borrow().clone()) {
            // SAFETY: only the local main window can have a reserved slot.
            unsafe {
                host.fit();
                if CecDockResuming(host.root) != 0 {
                    CecDockReady(host.root);
                }
            }
        }
    });
}

// Applying without relaunch removes the staged marker. Keep the indicator
// until this process restarts, including after a later status refresh.
static APPLIED: AtomicBool = AtomicBool::new(false);
pub fn applied(app: &tauri::AppHandle) {
    APPLIED.store(true, Ordering::Relaxed);
    update_status(app, true);
}
pub fn update_status(app: &tauri::AppHandle, staged: bool) {
    stage(
        app,
        if staged || APPLIED.load(Ordering::Relaxed) {
            2
        } else {
            0
        },
    );
}
pub fn restarting(app: &tauri::AppHandle, swapped: bool) {
    if swapped || APPLIED.load(Ordering::Relaxed) {
        stage(app, 4);
    }
}
fn stage(app: &tauri::AppHandle, value: u32) {
    let _ = app.run_on_main_thread(move || {
        if let Some(host) = HOST.with(|slot| slot.borrow().clone()) {
            // SAFETY: a display state only, never an install request.
            unsafe { CecDockUpdate(host.root, value) };
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ptr::null_mut;
    use windows_sys::Win32::{
        Foundation::POINT,
        UI::WindowsAndMessaging::{
            ChildWindowFromPoint, CreateWindowExW, DestroyWindow, HWND_TOP, WS_CHILD,
            WS_CLIPCHILDREN, WS_POPUP, WS_VISIBLE,
        },
    };

    #[test]
    fn grip_stays_above_content_after_resize_and_undock() {
        // A hidden top-level window lets us check Win32 hit testing without
        // starting WebView2 or requiring the optional workspace DLL on CI.
        unsafe {
            let window = |parent, style, x, y, width, height| {
                let hwnd = CreateWindowExW(
                    0,
                    windows_sys::w!("STATIC"),
                    null_mut(),
                    style,
                    x,
                    y,
                    width,
                    height,
                    parent,
                    null_mut(),
                    null_mut(),
                    null_mut(),
                );
                assert!(!hwnd.is_null());
                hwnd
            };
            let root = window(null_mut(), WS_POPUP, 0, 0, 320, 240);
            let grip = window(root, WS_CHILD | WS_VISIBLE, 8, 4, 58, 40);
            let web = window(
                root,
                WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                0,
                0,
                320,
                240,
            );
            let hit = |x, y| ChildWindowFromPoint(root, POINT { x, y });
            let full = RECT {
                left: 0,
                top: 0,
                right: 320,
                bottom: 240,
            };
            for top in [0, 48, 0] {
                SetWindowPos(web, HWND_TOP, 0, 0, 320, 240, SWP_NOACTIVATE);
                assert_eq!(hit(20, 20), web);
                place_content(web, RECT { top, ..full });
                let style = GetWindowLongW(web, GWL_STYLE) as u32;
                assert_ne!(style & WS_CLIPCHILDREN, 0);
                assert_ne!(style & WS_CLIPSIBLINGS, 0);
                assert_eq!(hit(20, 20), grip);
                assert_eq!(hit(100, 20), if top == 0 { web } else { root });
                assert_eq!(hit(100, 80), web);
            }
            DestroyWindow(root);
        }
    }
}
