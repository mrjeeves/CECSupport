use std::sync::Arc;

use allmystuff_node::node_control::NodeClient;
use allmystuff_protocol::app::ToolboxOperation;
use serde_json::{json, Value};
use tauri::{AppHandle, Emitter, Manager, State, Window, WindowEvent};

use crate::{
    performance_monitor as monitor, performance_settings, performance_window, traffic_capture,
    AppState,
};

pub(crate) struct Performance {
    capture: traffic_capture::Control,
}

pub(crate) fn secondary_builder<'a>(
    app: &'a AppHandle,
    label: &str,
    entry: &str,
) -> tauri::WebviewWindowBuilder<'a, tauri::Wry, AppHandle> {
    let frame = app.state::<crate::window_frame::Frame>();
    let builder =
        tauri::WebviewWindowBuilder::new(app, label, tauri::WebviewUrl::App(entry.into()))
            .decorations(frame.decorations());
    #[cfg(target_os = "macos")]
    if frame.custom() {
        // Performance has an integrated toolbar. Toolbox uses the slim AMS bar.
        let inset = if label == monitor::WINDOW_LABEL {
            18.0
        } else {
            13.0
        };
        return builder
            .title_bar_style(tauri::TitleBarStyle::Overlay)
            .hidden_title(true)
            .traffic_light_position(tauri::LogicalPosition::new(12.0, inset));
    }
    builder
}

pub(crate) fn build_secondary(
    builder: tauri::WebviewWindowBuilder<'_, tauri::Wry, AppHandle>,
) -> tauri::Result<tauri::WebviewWindow> {
    let window = builder.build()?;
    #[cfg(target_os = "linux")]
    window
        .state::<crate::window_frame::Frame>()
        .install_resize(&window);
    Ok(window)
}

pub(crate) fn start(
    app: &AppHandle,
    node: Arc<NodeClient>,
    settings: &performance_settings::Store,
) -> Performance {
    let (capture, collector, requests) = traffic_capture::channel();
    tauri::async_runtime::spawn(monitor::run_capture(app.clone(), node, collector, requests));
    tauri::async_runtime::spawn(performance_settings::Store::save_changes(
        app.clone(),
        settings.subscribe(),
    ));
    let popout = performance_window::cec_store();
    app.manage(popout);
    tauri::async_runtime::spawn(performance_window::PerformanceWindow::save_changes(
        app.clone(),
    ));
    Performance { capture }
}

fn require_performance(window: &Window) -> Result<(), String> {
    if monitor::is_reader(window.label()) {
        Ok(())
    } else {
        Err("Open Performance to use this action.".into())
    }
}

pub(crate) fn window_event(window: &Window, event: &WindowEvent) {
    if window.label() == monitor::WINDOW_LABEL {
        window
            .state::<performance_window::PerformanceWindow>()
            .on_window_event(window, event);
    }
    if matches!(event, WindowEvent::Destroyed) && monitor::is_reader(window.label()) {
        let node = window.state::<AppState>().node.clone();
        let label = window.label().to_owned();
        tauri::async_runtime::spawn(async move { monitor::release(&node, &label).await });
    }
}

#[tauri::command]
pub(crate) async fn set_performance_foreground(
    window: Window,
    state: State<'_, AppState>,
    foreground: bool,
    observed_at: Option<u64>,
) -> Result<(), String> {
    require_performance(&window)?;
    monitor::heartbeat(&state.node, window.label(), foreground, observed_at).await
}

#[tauri::command]
pub(crate) async fn performance_sampling(
    window: Window,
    state: State<'_, AppState>,
    patch: Option<Value>,
) -> Result<Value, String> {
    require_performance(&window)?;
    if patch.is_some() && window.label() != "main" {
        return Err("Use Performance settings in the main window.".into());
    }
    monitor::sampling(&state.node, patch).await
}

#[tauri::command]
pub(crate) async fn performance_history(
    window: Window,
    state: State<'_, AppState>,
) -> Result<Value, String> {
    require_performance(&window)?;
    monitor::history(&state.node).await
}

#[tauri::command]
pub(crate) async fn performance_temperatures(
    window: Window,
    state: State<'_, AppState>,
    refresh_cpu: bool,
) -> Result<Value, String> {
    require_performance(&window)?;
    state
        .node
        .request(
            "performance_temperatures",
            json!({ "refresh_cpu": refresh_cpu }),
        )
        .await
        .map_err(|error| error.to_string())
}

#[tauri::command]
pub(crate) fn performance_settings(
    window: Window,
    state: State<'_, AppState>,
) -> Result<performance_settings::Settings, String> {
    require_performance(&window)?;
    Ok(state.performance_settings.get())
}

#[tauri::command]
pub(crate) fn set_performance_settings(
    window: Window,
    state: State<'_, AppState>,
    settings: performance_settings::Settings,
) -> Result<performance_settings::Settings, String> {
    if window.label() != "main" {
        return Err("Use Performance settings in the main window.".into());
    }
    let applied = state.performance_settings.set(settings)?;
    performance_window::refresh_appearance(window.app_handle());
    let _ = window
        .app_handle()
        .emit("allmystuff://performance-settings", applied);
    Ok(applied)
}

#[tauri::command]
pub(crate) async fn traffic_capture(
    window: Window,
    state: State<'_, AppState>,
    action: Option<traffic_capture::Action>,
) -> Result<traffic_capture::Status, String> {
    require_performance(&window)?;
    state.performance.capture.request(action).await
}

pub(crate) fn restore(app: &AppHandle) {
    if !app
        .try_state::<performance_window::PerformanceWindow>()
        .is_some_and(|window| window.should_restore())
    {
        return;
    }
    let app = app.clone();
    tauri::async_runtime::spawn(async move {
        if let Err(error) = show_performance_window(&app, true).await {
            tracing::warn!(%error, "could not restore the Performance window");
        }
    });
}

#[tauri::command]
pub(crate) async fn open_performance_window(window: Window) -> Result<(), String> {
    require_performance(&window)?;
    show_performance_window(window.app_handle(), false).await
}

async fn show_performance_window(app: &AppHandle, restore: bool) -> Result<(), String> {
    let label = monitor::WINDOW_LABEL;
    let popout = app.state::<performance_window::PerformanceWindow>();
    let _opening = popout.launch.lock().await;
    if let Some(window) = app.get_webview_window(label) {
        if !restore {
            window.unminimize().map_err(|error| error.to_string())?;
            window.show().map_err(|error| error.to_string())?;
            window.set_focus().map_err(|error| error.to_string())?;
        }
        return Ok(());
    }
    let Some((generation, placement)) = popout.begin_launch(app, restore) else {
        return Ok(());
    };
    let builder_app = app.clone();
    let window = tauri::async_runtime::spawn_blocking(move || {
        let builder = secondary_builder(&builder_app, label, "index.html?performance")
            .title("Critical Support Performance")
            .inner_size(placement.inner_size.0, placement.inner_size.1)
            .min_inner_size(300.0, 148.0)
            .focused(placement.focus)
            .visible(false);
        #[cfg(target_os = "linux")]
        let builder = builder.transparent(true);
        let window = build_secondary(builder)?;
        if let Some((position, size)) = placement.bounds {
            let _ = window.set_position(position);
            let _ = window.set_size(size);
        }
        if placement.maximized {
            let _ = window.maximize();
        }
        window.show()?;
        Ok::<_, tauri::Error>(window)
    })
    .await
    .map_err(|error| error.to_string())?
    .map_err(|error| error.to_string())?;
    popout.launched(generation, &window.as_ref().window());
    performance_window::refresh_appearance(app);
    Ok(())
}

#[tauri::command]
pub(crate) fn resize_performance_window(window: Window, compact: bool) -> Result<(), String> {
    if window.label() != monitor::WINDOW_LABEL {
        return Err("Use the Performance popout.".into());
    }
    if window.is_maximized().map_err(|error| error.to_string())? {
        window.unmaximize().map_err(|error| error.to_string())?;
    }
    let (width, height) = if compact {
        monitor::WIDGET_SIZE
    } else {
        monitor::DASHBOARD_SIZE
    };
    window
        .set_size(tauri::LogicalSize::new(width, height))
        .map_err(|error| error.to_string())
}

#[tauri::command]
pub(crate) fn open_performance_destination(
    window: Window,
    destination: monitor::Destination,
) -> Result<(), String> {
    if window.label() != monitor::WINDOW_LABEL
        || !matches!(destination, monitor::Destination::PrivateNetworking)
    {
        return Err("This destination is unavailable here.".into());
    }
    crate::reveal_main_window(window.app_handle());
    window
        .app_handle()
        .emit_to("main", "allmystuff://performance-destination", destination)
        .map_err(|error| error.to_string())
}

#[tauri::command]
pub(crate) async fn performance_pawnio(
    window: Window,
    _install: bool,
) -> Result<Option<&'static str>, String> {
    require_performance(&window)?;
    #[cfg(windows)]
    {
        if !allmystuff_node::pawnio::processor_supported() {
            return Ok(None);
        }
        use windows_sys::Win32::System::Registry::{
            RegGetValueW, HKEY_LOCAL_MACHINE, RRF_RT_REG_SZ,
        };
        let mut size = 0;
        // SAFETY: the key and value are constant wide strings. The system
        // reports only the required value length through the valid output pointer.
        let result = unsafe {
            RegGetValueW(
                HKEY_LOCAL_MACHINE,
                windows_sys::w!(r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\PawnIO"),
                windows_sys::w!("InstallLocation"),
                RRF_RT_REG_SZ,
                std::ptr::null_mut(),
                std::ptr::null_mut(),
                &mut size,
            )
        };
        Ok(Some(if result == 0 && size > 2 {
            "installed"
        } else {
            "download"
        }))
    }
    #[cfg(not(windows))]
    Ok(None)
}

#[tauri::command]
pub(crate) fn open_toolbox_reference(window: Window, url: &str) -> Result<(), String> {
    require_performance(&window)?;
    if url != "https://pawnio.eu/" {
        return Err("Unknown Performance reference.".into());
    }
    use tauri_plugin_opener::OpenerExt;
    window
        .app_handle()
        .opener()
        .open_url(url, None::<&str>)
        .map_err(|error| error.to_string())
}

/// Only a local Toolbox action can request the CEC service handoff. No
/// executable, tool name, argument list or remote peer crosses this boundary.
#[tauri::command]
pub(crate) async fn toolbox_enable_repairs(
    window: Window,
    state: State<'_, AppState>,
) -> Result<(), String> {
    if window.label() != "toolbox" || !cfg!(windows) {
        return Err("Repair setup is only available in the local Windows Toolbox.".into());
    }
    // An installed AMS desktop owns its node until it exits. Installing a
    // competing service cannot change that process's Windows permissions.
    let owner = state
        .node
        .request("runtime_owner", json!({}))
        .await
        .map_err(|_| "Toolbox is reconnecting. Try again in a moment.")?;
    if owner["owner"] != allmystuff_node::node_control::RuntimeOwner::CecSupportBundled.as_str() {
        return Err("AllMyStuff is running Toolbox without repair access. Quit AllMyStuff on this PC, then try again in Critical Support.".into());
    }
    let result = crate::service_install(state).await?;
    if result["ok"] != true {
        return Err(result["output"]
            .as_str()
            .unwrap_or("Critical Support service setup failed.")
            .into());
    }
    Ok(())
}

#[tauri::command]
pub(crate) async fn ams_toolbox(
    window: Window,
    state: State<'_, AppState>,
    operation: ToolboxOperation,
) -> Result<Value, String> {
    match (window.label(), &operation) {
        ("main", ToolboxOperation::CachedHealth | ToolboxOperation::Health)
        | (
            "toolbox",
            ToolboxOperation::Catalog
            | ToolboxOperation::CachedHealth
            | ToolboxOperation::Health
            | ToolboxOperation::RecentEvents
            | ToolboxOperation::FixAll
            | ToolboxOperation::FixAllStatus
            | ToolboxOperation::Start { .. }
            | ToolboxOperation::Status { .. },
        ) => {}
        _ => return Err("This Toolbox action is unavailable in this window.".into()),
    }
    state
        .node
        .request(
            "toolbox",
            json!({ "node": "local", "operation": operation }),
        )
        .await
        .map_err(|error| error.to_string())
}
