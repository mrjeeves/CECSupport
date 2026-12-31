//! Narrow adapter for AMS Security. The support, Toolbox and Performance
//! windows can enforce the screen lock but cannot sign or manage protection.
use super::{credential, secondary_window, AppState, NodeEvent};
use serde_json::{json, Value};
use tauri::{ipc::Channel, Manager, State, WebviewWindow, WebviewWindowBuilder};
use tokio::sync::{mpsc, watch};

const DENIED: &str = "Open Security to manage protection.";
const LABEL: &str = "security";

fn dedicated(window: &WebviewWindow) -> Result<(), String> {
    if window.label() != LABEL {
        return Err(DENIED.into());
    }
    Ok(())
}

#[derive(Default)]
pub(super) struct Authenticator {
    generation: watch::Sender<u64>,
    ready: watch::Sender<bool>,
}

impl Authenticator {
    pub fn disconnect(&self) {
        self.generation.send_modify(|id| *id = id.wrapping_add(1));
        self.ready.send_replace(false);
    }
}

#[tauri::command]
pub(super) async fn open_security(
    window: WebviewWindow,
    auth: State<'_, Authenticator>,
    for_approval: bool,
) -> Result<(), String> {
    if window.label() != "main" {
        return Err(DENIED.into());
    }
    let app = window.app_handle();
    {
        let lock = secondary_window::launch_lock(LABEL);
        let _opening = lock.lock().await;
        if let Some(existing) = app.get_webview_window(LABEL) {
            let _ = existing.unminimize();
            existing.show().map_err(|e| e.to_string())?;
            existing.set_focus().map_err(|e| e.to_string())?;
        } else {
            WebviewWindowBuilder::new(app, LABEL, tauri::WebviewUrl::App("security.html".into()))
                .title("Security · Critical Support")
                .inner_size(860., 740.)
                .min_inner_size(400., 420.)
                .center()
                .build()
                .map_err(|e| e.to_string())?;
        }
    }
    if for_approval {
        // The node does not replay challenges. Wait for the authenticator to
        // subscribe before asking it to change a protected roster.
        let mut rx = auth.ready.subscribe();
        tokio::time::timeout(std::time::Duration::from_secs(12), rx.wait_for(|v| *v))
            .await
            .ok()
            .and_then(Result::ok)
            .ok_or("Security isn't ready. Check the Security window and try again.")?;
    }
    Ok(())
}

fn owner_packet(packet: &Value) -> bool {
    let Some(kind) = packet["kind"].as_str() else {
        return false;
    };
    matches!(
        kind,
        "owner/request"
            | "owner/reply"
            | "owner/enroll"
            | "owner/manager-enroll"
            | "owner/decline"
            | "owner/invalid"
            | "owner/pending"
            | "owner/get-pin"
            | "owner/activity"
            | "owner/activity-ack"
            | "owner/pin"
    ) && packet["body"]
        .as_str()
        .is_some_and(|body| body.len() <= 18000)
        && packet.as_object().is_some_and(|fields| {
            fields.keys().all(|k| {
                matches!(k.as_str(), "body" | "kind")
                    || (k == "proof" && kind == "owner/reply")
                    || (k == "digits" && kind == "owner/request")
            })
        })
}

// Keep the signed challenge byte-for-byte intact. The pinned authenticator
// validates the action, policy, requester's role and signature before use.
fn message(event: &str, data: &Value, scope: &str) -> Option<Value> {
    match event {
        "allmystuff://owner-request" => {
            let body = data.get("body")?.as_str()?;
            if body.len() > 18000 {
                return None;
            }
            let parsed: Value = serde_json::from_str(body).ok()?;
            (parsed["scope"] == scope && parsed["nonce"].is_string())
                .then(|| json!({"challenge":body}))
        }
        "allmystuff://app-bundle" if data["scope"] == scope && owner_packet(&data["packet"]) => {
            Some(json!({"scope":scope,"peer":data.get("peer")?.as_str()?,"packet":data["packet"]}))
        }
        _ => None,
    }
}

#[tauri::command]
pub(super) async fn connect_authenticator(
    window: WebviewWindow,
    state: State<'_, AppState>,
    auth: State<'_, Authenticator>,
    scope: String,
    events: Channel<Value>,
) -> Result<(), String> {
    dedicated(&window)?;
    auth.disconnect();
    if scope.is_empty() {
        return Ok(());
    }
    let mut generation = auth.generation.subscribe();
    let (tx, mut rx) = mpsc::channel(32);
    state
        .node
        .subscribe_events(tx)
        .await
        .map_err(|e| e.to_string())?;
    if generation.has_changed().unwrap_or(true) {
        return Err(DENIED.into());
    }
    auth.ready.send_replace(true);
    let ready = auth.ready.clone();
    // This is an opt-in, window-bound IPC channel. Never put these messages
    // on the app's public event bus or retain them after the window closes.
    tauri::async_runtime::spawn(async move {
        loop {
            tokio::select! {
                _ = generation.changed() => return,
                event = rx.recv() => match event {
                    Some(NodeEvent::Emit{event, payload}) => {
                        if let Some(value) = message(&event,&payload,&scope) {
                            if events.send(value).is_err() {break;}
                        }
                    }
                    Some(_) => (),
                    None => break,
                }
            }
        }
        if !generation.has_changed().unwrap_or(true) {
            ready.send_replace(false);
            let _ = events.send(json!({"disconnected":true}));
        }
    });
    Ok(())
}

#[tauri::command]
pub(super) async fn credential_wrap(
    window: WebviewWindow,
    slot: String,
    value: String,
    seal: bool,
) -> Result<String, String> {
    dedicated(&window)?;
    credential::credential_wrap(slot, value, seal).await
}

// Only the authenticator can request a backup. The native AMS picker owns
// the path and verifies the saved bytes before the UI can activate a PIN.
#[tauri::command]
pub(super) async fn save_pin_backup(window: WebviewWindow, data: String) -> Result<bool, String> {
    dedicated(&window)?;
    super::pin_backup::save_pin_backup(window, data).await
}

async fn rpc(state: &AppState, command: &str, args: Value) -> Result<Value, String> {
    state
        .node
        .request(command, args)
        .await
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub(super) async fn security_context(state: State<'_, AppState>) -> Result<Value, String> {
    let roster = rpc(&state, "owned_roster", json!({})).await?;
    // Session discovery can still be starting. Ask the daemon directly for
    // this device's identity rather than trusting an empty "me" in a snapshot.
    let local = rpc(&state, "mesh_identity", json!({})).await?;
    let me = local["pubkey"]
        .as_str()
        .filter(|key| !key.is_empty())
        .or_else(|| local["device_id"].as_str().filter(|id| !id.is_empty()))
        .ok_or("Waiting for this device's identity.")?;
    let members: Vec<_> = roster["members"]
        .as_array()
        .into_iter()
        .flatten()
        .map(|m| {
            json!({
                "device": m["device"], "label":m["label"], "role":m["role"]
            })
        })
        .collect();
    Ok(
        json!({"me":me,"members":members,"is_owner":roster["is_owner"],
        "network_id":roster["network_id"],"in_fleet":roster["in_fleet"]}),
    )
}

fn allowed(id: &str, manage: bool) -> bool {
    (manage && matches!(id, ":security/owners" | ":security/policy"))
        || id.starts_with(":security/failure/")
}

fn security_only(mut records: Value, manage: bool) -> Result<Value, String> {
    let list = records.as_array_mut().ok_or("Invalid security settings")?;
    let protected = list
        .iter()
        .any(|r| r["id"] == ":security/owners" && r["deleted"] != true);
    list.retain(|r| {
        r["id"] == ":security/policy"
            || (manage && r["id"].as_str().is_some_and(|id| allowed(id, true)))
    });
    Ok(json!({"records":records,"protected":protected}))
}

#[tauri::command]
pub(super) async fn security_records(
    window: WebviewWindow,
    state: State<'_, AppState>,
    scope: String,
    change: Option<Value>,
) -> Result<Value, String> {
    let manage = dedicated(&window).is_ok();
    let records = if let Some(m) = change {
        let id = m["id"]
            .as_str()
            .filter(|id| allowed(id, manage))
            .ok_or(DENIED)?;
        let args = json!({"scope":scope,"mutations":[{"id":id,"kind":"preference","value":m["value"],"deleted":m["value"].is_null()}]});
        rpc(&state, "app_library_apply", args).await?
    } else {
        rpc(&state, "app_library_snapshot", json!({"scope":scope})).await?
    };
    security_only(records, manage)
}

#[tauri::command]
pub(super) async fn app_pin_status(state: State<'_, AppState>) -> Result<Value, String> {
    rpc(&state, "app_pin_status", json!({})).await
}
#[tauri::command]
pub(super) async fn fleet_mfa_status(
    window: WebviewWindow,
    state: State<'_, AppState>,
) -> Result<Value, String> {
    dedicated(&window)?;
    rpc(&state, "fleet_mfa_status", json!({})).await
}
#[tauri::command]
pub(super) async fn fleet_mfa_disable(
    window: WebviewWindow,
    state: State<'_, AppState>,
    code: String,
) -> Result<Value, String> {
    dedicated(&window)?;
    rpc(&state, "fleet_mfa_disable", json!({"code":code})).await
}
#[tauri::command]
pub(super) async fn owner_policy(
    window: WebviewWindow,
    state: State<'_, AppState>,
    input: Value,
) -> Result<Value, String> {
    dedicated(&window)?;
    rpc(&state, "owner_policy", json!({"input":input})).await
}
#[tauri::command]
pub(super) async fn owner_answer(
    window: WebviewWindow,
    state: State<'_, AppState>,
    answer: Value,
) -> Result<Value, String> {
    dedicated(&window)?;
    rpc(&state, "owner_answer", json!({"answer":answer})).await
}
#[tauri::command]
pub(super) async fn app_bundle_send(
    window: WebviewWindow,
    state: State<'_, AppState>,
    scope: String,
    peer: String,
    packet: Value,
) -> Result<Value, String> {
    dedicated(&window)?;
    if !owner_packet(&packet) {
        return Err(DENIED.into());
    }
    rpc(
        &state,
        "app_bundle_send",
        json!({"scope":scope,"peer":peer,"packet":packet}),
    )
    .await
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_security_records_and_no_owner_envelope_in_support() {
        let data = json!([{"id":"app.one"},{"id":":security/policy"},{"id":":security/owners"},{"id":":security/failure/d/0"}]);
        assert_eq!(
            security_only(data.clone(), false).unwrap(),
            json!({"records":[{"id":":security/policy"}],"protected":true})
        );
        assert_eq!(
            security_only(data, true).unwrap()["records"]
                .as_array()
                .unwrap()
                .len(),
            3
        );
        assert!(!allowed(":security/owners", false));
        assert!(!allowed(":security/policy", false));
        assert!(!allowed("app.one", true));
    }
    #[test]
    fn scope_and_packet_filters() {
        let e = "allmystuff://app-bundle";
        let mut data = json!({"peer":"p","scope":"s","packet":{"kind":"owner/pending","body":"rev"},"other":true});
        assert!(message(e, &data, "s").unwrap().get("other").is_none());
        assert!(message(e, &data, "other").is_none());
        data["packet"]["kind"] = json!("owner/unknown");
        assert!(message(e, &data, "s").is_none());
        let local = json!({"body":json!({"scope":"s","nonce":"once"}).to_string()});
        assert!(message("allmystuff://owner-request", &local, "s").is_some());
        assert!(message("allmystuff://owner-request", &local, "elsewhere").is_none());
    }
}
