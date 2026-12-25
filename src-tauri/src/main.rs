#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod cache;
mod clouds;
mod curtain;
mod engine;
mod geocoder;
mod startup;
mod weather;

use std::time::{Duration, Instant};

use tauri::menu::{Menu, MenuItem};
use tauri::tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent};
use tauri::window::Color;
use tauri::image::Image;
use tauri::{AppHandle, Emitter, Manager, State, Webview, WebviewWindow, WebviewWindowBuilder, WindowEvent};
use tauri_plugin_notification::NotificationExt;
use webview2_com::Microsoft::Web::WebView2::Win32::{
    ICoreWebView2_19, ICoreWebView2_3, COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW,
    COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL, COREWEBVIEW2_PROCESS_FAILED_KIND,
    COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED, COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED,
};
use webview2_com::{ProcessFailedEventHandler, TrySuspendCompletedHandler};
use windows::Win32::UI::WindowsAndMessaging::{GetSystemMetrics, SM_CXSMICON};
use windows_core::Interface;

use cache::{Extras, Motion, Theme};
use curtain::Curtain;
use engine::{Engine, Outcome, Snapshot, Trigger};
use weather::{Alert, Location, Thresholds};

/// How often the background loop checks whether a poll is due. Each check only
/// compares wall-clock times, so sleep never queues up missed polls: after
/// waking, the next check makes one request at most.
const TICK: Duration = Duration::from_secs(30);

/// A crash sooner than this after starting is not answered with a restart.
const CRASH_GUARD: Duration = Duration::from_secs(20);

/// How long the window may stay out of sight while its page wakes or loads.
const WAKE_PATIENCE: Duration = Duration::from_millis(250);
const LOAD_PATIENCE: Duration = Duration::from_millis(1200);

#[tauri::command]
fn get_snapshot(engine: State<'_, Engine>) -> Snapshot {
    engine.snapshot()
}

#[derive(serde::Serialize)]
struct Refreshed {
    fetched: bool,
    snapshot: Snapshot,
}

#[tauri::command]
async fn refresh(app: AppHandle, engine: State<'_, Engine>) -> Result<Refreshed, ()> {
    let outcome = engine.refresh(Trigger::Manual).await;
    let fetched = outcome.fetched;
    publish(&app, outcome);
    Ok(Refreshed { fetched, snapshot: engine.snapshot() })
}

#[tauri::command]
async fn set_location(
    app: AppHandle,
    engine: State<'_, Engine>,
    location: Location,
    fallbacks: Vec<Location>,
) -> Result<Snapshot, String> {
    let outcome = engine.set_location(location, fallbacks).await?;
    publish(&app, outcome);
    Ok(engine.snapshot())
}

#[tauri::command]
async fn find_places(engine: State<'_, Engine>, words: String) -> Result<Vec<geocoder::Place>, String> {
    geocoder::find(engine.http(), &words).await
}

#[tauri::command]
async fn cloud_hours(engine: State<'_, Engine>, latitude: f64, longitude: f64) -> Result<Vec<clouds::Hour>, String> {
    clouds::fetch(engine.http(), latitude, longitude).await
}

#[tauri::command]
fn painted(curtain: State<'_, Curtain>) {
    curtain.painted();
}

#[tauri::command]
async fn set_api_key(app: AppHandle, engine: State<'_, Engine>, key: String) -> Result<Snapshot, String> {
    let outcome = engine.set_api_key(&key).await?;
    publish(&app, outcome);
    Ok(engine.snapshot())
}

#[tauri::command]
fn set_cycle_themes(engine: State<'_, Engine>, cycle: bool) {
    engine.set_cycle_themes(cycle);
}

#[tauri::command]
fn set_extras(engine: State<'_, Engine>, extras: Extras) {
    engine.set_extras(extras);
}

#[tauri::command]
fn starts_with_windows() -> bool {
    startup::is_enabled()
}

#[tauri::command]
fn set_starts_with_windows(enabled: bool) -> Result<(), String> {
    startup::set_enabled(enabled)
}

#[tauri::command]
fn set_name(engine: State<'_, Engine>, name: String) -> Snapshot {
    engine.set_name(&name);
    engine.snapshot()
}

#[tauri::command]
fn set_motion(engine: State<'_, Engine>, motion: Motion) {
    engine.set_motion(motion);
}

/// The only pages the app can open in the browser. The page picks one by name,
/// so it can't be used to open anything else.
#[derive(serde::Deserialize)]
#[serde(rename_all = "snake_case")]
enum Link {
    Dashboard,
    MapCredits,
    CloudCredits,
    Website,
}

#[tauri::command]
fn open_link(link: Link) {
    let url = match link {
        Link::Dashboard => "https://www.weatherunion.com/dashboard/",
        Link::MapCredits => "https://www.openstreetmap.org/copyright",
        Link::CloudCredits => "https://open-meteo.com/",
        Link::Website => "https://subdio.gt.tc/",
    };
    if let Err(e) = std::process::Command::new("explorer.exe").arg(url).spawn() {
        eprintln!("could not open the browser: {e}");
    }
}

#[tauri::command]
fn set_theme(window: WebviewWindow, engine: State<'_, Engine>, theme: Theme) {
    engine.set_theme(theme);
    let _ = window.set_background_color(Some(background(theme)));
    if let Some(tray) = window.app_handle().tray_by_id("tray") {
        let _ = tray.set_icon(Some(tray_icon(theme)));
    }
}

#[tauri::command]
fn set_alerts(engine: State<'_, Engine>, notifications: bool, thresholds: Thresholds) -> Result<Snapshot, String> {
    engine.set_alerts(notifications, thresholds)?;
    Ok(engine.snapshot())
}

#[tauri::command]
fn set_demo(app: AppHandle, engine: State<'_, Engine>, scene: Option<String>) -> Snapshot {
    for alert in engine.set_demo(scene.as_deref()) {
        toast(&app, &alert, "Demo: ");
    }
    engine.snapshot()
}

#[tauri::command]
fn minimize_window(window: WebviewWindow) {
    let _ = window.minimize();
}

#[tauri::command]
fn hide_window(window: WebviewWindow) {
    send_to_tray(window.app_handle());
}

fn send_to_tray(app: &AppHandle) {
    if let Some(window) = app.get_webview_window("main") {
        curtain::close(&window, |window| {
            let _ = window.hide();
            let _ = window.emit("stowed", ());
            set_hidden(window.app_handle(), true);
        });
    }
}

fn toast(app: &AppHandle, alert: &Alert, prefix: &str) {
    let result =
        app.notification().builder().title(format!("{prefix}{}", alert.title)).body(alert.detail.clone()).show();
    if let Err(e) = result {
        eprintln!("could not show a notification: {e}");
    }
}

/// Shows toasts and tells the window about new data.
fn publish(app: &AppHandle, outcome: Outcome) {
    for alert in &outcome.toasts {
        toast(app, alert, "");
    }
    // A hidden page is suspended. It gets the current state when it is shown.
    if outcome.fetched && !app.state::<Engine>().is_hidden() {
        let _ = app.emit("weather", app.state::<Engine>().snapshot());
    }
}

fn spawn_refresh(app: &AppHandle, trigger: Trigger) {
    let app = app.clone();
    tauri::async_runtime::spawn(async move {
        let outcome = app.state::<Engine>().refresh(trigger).await;
        publish(&app, outcome);
    });
}

/// Minimizing or hiding a window leaves WebView2 rendering: the page still
/// reports itself visible and keeps using CPU. So the web view is hidden along
/// with the window, which stops the renderer, and the page is told as well.
fn set_hidden(app: &AppHandle, hidden: bool) {
    if !app.state::<Engine>().set_hidden(hidden) {
        return;
    }
    if hidden {
        let _ = app.emit("visible", false);
    }
    if let Some(window) = app.get_webview_window("main") {
        rest_webview(window.as_ref(), hidden);
    }
    if !hidden {
        let _ = app.emit("visible", true);
        let _ = app.emit("weather", app.state::<Engine>().snapshot());
        spawn_refresh(app, Trigger::Opened);
    }
}

/// Suspends the hidden page and hands its memory back to Windows, or wakes it.
/// Waking takes a few milliseconds, against most of a second for a new web view.
fn rest_webview(webview: &Webview, rest: bool) {
    let _ = if rest { webview.hide() } else { webview.show() };
    let _ = webview.with_webview(move |webview| unsafe {
        let Ok(core) = webview.controller().CoreWebView2() else { return };
        if let Ok(core) = core.cast::<ICoreWebView2_19>() {
            let level = if rest {
                COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW
            } else {
                COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL
            };
            let _ = core.SetMemoryUsageTargetLevel(level);
        }
        if let (true, Ok(core)) = (rest, core.cast::<ICoreWebView2_3>()) {
            let _ = core.TrySuspend(&TrySuspendCompletedHandler::create(Box::new(|_, _| Ok(()))));
        }
    });
}

fn show_window(app: &AppHandle) {
    let Some(window) = app.get_webview_window("main") else { return };
    let present = || {
        let _ = window.unminimize();
        let _ = window.show();
        let _ = window.set_focus();
        set_hidden(app, false);
    };
    if app.state::<Curtain>().is_closing() {
        curtain::reopen(&window);
        let _ = window.set_focus();
    } else if window.is_visible().unwrap_or(false) {
        // Behind other windows, or minimized, which Windows animates itself.
        present();
    } else {
        curtain::open(&window, WAKE_PATIENCE, present);
    }
}

fn create_window(app: &AppHandle, visible: bool) -> tauri::Result<()> {
    let config = &app.config().app.windows[0];
    let engine = app.state::<Engine>();
    // Handing the page its data up front lets the first frame show the weather.
    let snapshot = serde_json::to_string(&engine.snapshot())?;
    WebviewWindowBuilder::from_config(app, config)?
        .background_color(background(engine.theme()))
        .initialization_script(format!("window.SNAPSHOT = {snapshot};"))
        .visible(false)
        .build()?;
    if let Some(window) = app.get_webview_window("main") {
        restart_after_crash(window.as_ref());
        if visible {
            curtain::open(&window, LOAD_PATIENCE, || {
                let _ = window.show();
                let _ = window.set_focus();
            });
        }
    }
    Ok(())
}

/// Without its browser or page process the window would stay blank, so the app
/// starts again.
fn restart_after_crash(webview: &Webview) {
    let app = webview.app_handle().clone();
    let started = Instant::now();
    let _ = webview.with_webview(move |webview| unsafe {
        let Ok(core) = webview.controller().CoreWebView2() else { return };
        let handler = ProcessFailedEventHandler::create(Box::new(move |_, args| {
            let mut kind = COREWEBVIEW2_PROCESS_FAILED_KIND::default();
            if let Some(args) = args {
                args.ProcessFailedKind(&mut kind)?;
            }
            let fatal = [
                COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED,
                COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED,
            ]
            .contains(&kind);
            // A crash right after starting would only repeat itself.
            if fatal && started.elapsed() > CRASH_GUARD {
                app.request_restart();
            }
            Ok(())
        }));
        let _ = core.add_ProcessFailed(&handler, &mut 0);
    });
}

/// The native background matches the page, so nothing flashes.
fn background(theme: Theme) -> Color {
    let (r, g, b) = theme.background();
    Color(r, g, b, 255)
}

/// The icon by the clock in the colours of the theme, and in the size Windows
/// shows there, so that it stays sharp.
fn tray_icon(theme: Theme) -> Image<'static> {
    macro_rules! sized {
        ($small:literal, $medium:literal, $large:literal, $huge:literal) => {
            match unsafe { GetSystemMetrics(SM_CXSMICON) } {
                ..=17 => tauri::include_image!($small),
                ..=21 => tauri::include_image!($medium),
                ..=26 => tauri::include_image!($large),
                _ => tauri::include_image!($huge),
            }
        };
    }
    match theme {
        Theme::Black => sized!("icons/tray-16.png", "icons/tray-20.png", "icons/tray-24.png", "icons/32x32.png"),
        Theme::White => sized!("icons/white-16.png", "icons/white-20.png", "icons/white-24.png", "icons/white-32.png"),
        Theme::Monsoon => sized!("icons/monsoon-16.png", "icons/monsoon-20.png", "icons/monsoon-24.png", "icons/monsoon-32.png"),
        Theme::Indigo => sized!("icons/indigo-16.png", "icons/indigo-20.png", "icons/indigo-24.png", "icons/indigo-32.png"),
        Theme::Marigold => sized!("icons/marigold-16.png", "icons/marigold-20.png", "icons/marigold-24.png", "icons/marigold-32.png"),
        Theme::Lotus => sized!("icons/lotus-16.png", "icons/lotus-20.png", "icons/lotus-24.png", "icons/lotus-32.png"),
    }
}

fn build_tray(app: &tauri::App) -> tauri::Result<()> {
    let open = MenuItem::with_id(app, "open", "Open", true, None::<&str>)?;
    let quit = MenuItem::with_id(app, "quit", "Quit", true, None::<&str>)?;
    let menu = Menu::with_items(app, &[&open, &quit])?;
    TrayIconBuilder::with_id("tray")
        .icon(tray_icon(app.state::<Engine>().theme()))
        .tooltip("Subdio")
        .menu(&menu)
        .show_menu_on_left_click(false)
        .on_menu_event(|app, event| match event.id.as_ref() {
            "open" => show_window(app),
            "quit" => app.exit(0),
            _ => {}
        })
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click { button: MouseButton::Left, button_state: MouseButtonState::Up, .. } = event {
                show_window(tray.app_handle());
            }
        })
        .build(app)?;
    Ok(())
}

fn main() {
    tauri::Builder::default()
        // Must come first: a second copy would poll, and spend quota, twice.
        .plugin(tauri_plugin_single_instance::init(|app, _, _| show_window(app)))
        .plugin(tauri_plugin_notification::init())
        .setup(|app| {
            app.manage(Engine::new(app.path().app_data_dir()?, weather::BASE_URL));
            app.manage(Curtain::default());
            build_tray(app)?;
            // At sign-in the page is loaded out of sight, then put to rest.
            let quiet = std::env::args().any(|a| a == startup::TRAY_FLAG);
            app.state::<Engine>().set_hidden(quiet);
            create_window(app.handle(), !quiet)?;
            if quiet {
                let handle = app.handle().clone();
                tauri::async_runtime::spawn(async move {
                    tokio::time::sleep(Duration::from_secs(5)).await;
                    if handle.state::<Engine>().is_hidden() {
                        if let Some(window) = handle.get_webview_window("main") {
                            rest_webview(window.as_ref(), true);
                        }
                    }
                });
            }

            let handle = app.handle().clone();
            tauri::async_runtime::spawn(async move {
                let mut trigger = Trigger::Opened;
                loop {
                    let outcome = handle.state::<Engine>().refresh(trigger).await;
                    publish(&handle, outcome);
                    trigger = Trigger::Poll;
                    tokio::time::sleep(TICK).await;
                }
            });
            Ok(())
        })
        .on_window_event(|window, event| match event {
            WindowEvent::CloseRequested { api, .. } => {
                api.prevent_close();
                send_to_tray(window.app_handle());
            }
            WindowEvent::Resized(_) => {
                let minimized = window.is_minimized().unwrap_or(false);
                let visible = window.is_visible().unwrap_or(true);
                set_hidden(window.app_handle(), minimized || !visible);
            }
            _ => {}
        })
        .invoke_handler(tauri::generate_handler![
            get_snapshot,
            refresh,
            set_location,
            find_places,
            cloud_hours,
            painted,
            set_api_key,
            set_name,
            set_theme,
            set_motion,
            set_cycle_themes,
            set_extras,
            starts_with_windows,
            set_starts_with_windows,
            open_link,
            set_alerts,
            set_demo,
            minimize_window,
            hide_window
        ])
        .run(tauri::generate_context!())
        .expect("could not start Subdio");
}
