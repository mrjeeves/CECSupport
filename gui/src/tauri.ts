// Thin bridge to the Tauri backend.
//
// Everything degrades gracefully when the app runs as a plain web page (no
// Tauri) — `pnpm dev` in a browser, this repo's CI build — so the UI is always
// interactive even without the Rust side or a running node. In web mode the
// `cec_*` calls return null and the store falls back to a small demo.
//
// The command + event names here are the *fixed contract* the sibling agent
// implements on the AllMyStuff node's control socket:
//
//   cec_status {}                         -> { number, network_id, role }
//   cec_online {}                         -> { number }
//   cec_pending {}                        -> ConnectRequest[]
//   cec_approve { tech, scope, session_id, want_control }
//   cec_deny { tech, session_id }
//   cec_revoke { tech }
//   cec_grants {}                         -> Grant[]
//   cec_forget_node { node }
//   cec_set_label { label }               (friendly-name helper; see README)
//   cec_chat_send { peer, text }          -> { id, ts }
//   cec_chat_history { peer }             -> { messages: CecChatMsg[] }
//
//   event cec://request { tech, agent_name, want_control, session_id, verification_code }
//   event cec://session { session_id, state }
//   event cec://grants  { grants }
//   event cec://chat    { peer, message: CecChatMsg }
//
// The service commands (install / uninstall / status / …) go to the local
// `cec-support-service` crate via separate Tauri commands, NOT the node.

import type {
  CecChatMsg,
  CecStatus,
  ConnectRequest,
  Grant,
  ApprovalScope,
  MachineSpecs,
  MachineResources,
  MeshPeerInfo,
  NetworkSummary,
  SessionEvent,
  SessionSnapshot,
  ServiceStatus,
  ServiceResult,
  UpdateStatus,
  CheckOutcome,
  ComponentStatus,
  UpdatePrefs,
  KvmApiCallResult,
  KvmUsbReassignment,
  HostWifi,
} from "./types";

/** True when running inside the Tauri webview (vs a plain browser tab). */
export function isTauri(): boolean {
  return typeof window !== "undefined" && "__TAURI_INTERNALS__" in window;
}

export type ToolboxAction =
  | "sfc"
  | "dism"
  | "chkdsk"
  | "flush_dns"
  | "disk_cleanup"
  | "event_viewer"
  | "device_manager"
  | "services"
  | "system_information"
  | "task_manager"
  | "control_panel"
  | "windows_settings"
  | "crucible_tests"
  | "registry_editor"
  | "disk_management"
  | "computer_management"
  | "system_configuration"
  | "windows_features"
  | "resource_monitor"
  | "reliability_monitor"
  | `linux_${string}`;

export interface LinuxToolboxTool {
  id: ToolboxAction;
  title: string;
  description: string;
  group: "check" | "diagnostic" | "advanced";
  cta: "Run" | "Open";
  persistent: boolean;
}

export interface ToolboxResult {
  ok: boolean;
  label: string;
  output: string;
  persistent: boolean;
}

export interface ToolboxProgress {
  runId: string;
  stream: "stdout" | "stderr";
  chunk: string;
}

export interface ToolboxHistoryEntry {
  id: string;
  action: ToolboxAction;
  label: string;
  startedAt: string;
  completedAt: string;
  status: "complete" | "failed";
  output: string;
}

export interface ToolboxSession {
  id: string;
  startedAt: string;
  entries: ToolboxHistoryEntry[];
}

export interface ToolboxSessionStart {
  currentSessionId: string;
  sessions: ToolboxSession[];
  platform: string;
  linuxTools: LinuxToolboxTool[];
}

export interface ToolboxLogDownload {
  filename: string;
  path: string;
}

let previewToolboxSessions: ToolboxSession[] = [];

/** Open the dedicated Toolbox window. In browser preview mode, open the same
 * query-routed Svelte surface in a normal popup. */
export async function openToolbox(): Promise<void> {
  if (!isTauri()) {
    window.open("?toolbox=1", "cec-toolbox", "popup,width=1040,height=760");
    return;
  }
  await rawInvoke<void>("open_toolbox");
}

/** Start a new Toolbox visit and load the local platform's tool availability. */
export async function startToolboxSession(): Promise<ToolboxSessionStart> {
  if (!isTauri()) {
    const startedAt = new Date().toISOString();
    const currentSessionId = `session-${Date.now()}-preview-1`;
    previewToolboxSessions = [
      { id: currentSessionId, startedAt, entries: [] },
      ...previewToolboxSessions,
    ];
    return {
      currentSessionId,
      sessions: previewToolboxSessions,
      platform: "windows",
      linuxTools: [],
    };
  }
  return rawInvoke<ToolboxSessionStart>("toolbox_session_start");
}

/** Run one allowlisted action inside the current Toolbox visit. The backend
 * persists repair output and meaningful failures; successful window launches
 * explicitly return `persistent: false` so their UI cards can fade away. */
export async function runToolboxAction(
  action: ToolboxAction,
  runId: string,
  sessionId: string,
): Promise<ToolboxResult> {
  if (!isTauri()) {
    await new Promise((resolve) => setTimeout(resolve, 1200));
    return {
      ok: true,
      label: action,
      output: "Preview mode: action not run.",
      persistent: ["sfc", "dism", "chkdsk", "flush_dns"].includes(action),
    };
  }
  return rawInvoke<ToolboxResult>("toolbox_run", { action, runId, sessionId });
}

export async function downloadToolboxLog(sessionId?: string): Promise<ToolboxLogDownload> {
  if (!isTauri()) {
    const scope = sessionId ?? "all-sessions";
    return {
      filename: `cec-support-toolbox-${scope}-preview.log`,
      path: `Downloads/cec-support-toolbox-${scope}-preview.log`,
    };
  }
  return rawInvoke<ToolboxLogDownload>("toolbox_log_download", {
    sessionId: sessionId ?? null,
  });
}

/** Stream stdout/stderr from independently running Toolbox repairs. */
export async function onToolboxProgress(
  cb: (progress: ToolboxProgress) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<ToolboxProgress>("toolbox://progress", (event) => cb(event.payload));
}

async function rawInvoke<T>(
  cmd: string,
  args?: Record<string, unknown>,
): Promise<T> {
  const { invoke } = await import("@tauri-apps/api/core");
  return (await invoke(cmd, args)) as T;
}

/** Invoke a backend command, returning null (not throwing) in web mode or on
 *  failure — the calm default for a customer app that must never show a stack
 *  trace for a transient hiccup. */
async function tryInvoke<T>(
  cmd: string,
  args?: Record<string, unknown>,
): Promise<T | null> {
  if (!isTauri()) return null;
  try {
    return await rawInvoke<T>(cmd, args);
  } catch (e) {
    console.warn(`backend command ${cmd} failed:`, e);
    return null;
  }
}

/** Invoke a command that must surface its error to the caller (an approve /
 *  deny the customer explicitly tapped, where silent failure would be worse
 *  than a message). No-op-safe in web mode. */
async function mustInvoke(
  cmd: string,
  args?: Record<string, unknown>,
): Promise<void> {
  if (!isTauri()) return;
  await rawInvoke(cmd, args);
}

// ---- app metadata -----------------------------------------------------

/** The running app's version (e.g. "0.1.0"), or null in web mode. */
export async function appVersion(): Promise<string | null> {
  if (!isTauri()) return null;
  try {
    const { getVersion } = await import("@tauri-apps/api/app");
    return await getVersion();
  } catch (e) {
    console.warn("app version unavailable:", e);
    return null;
  }
}

// ---- CEC node control (the customer's own node) ------------------------

/** This customer's support identity. Null in web mode. */
export function cecStatus(): Promise<CecStatus | null> {
  return tryInvoke<CecStatus>("cec_status");
}

/** Take up residence on the shared support area so a technician can see and
 *  dial this device. Returns `{ number }` (the display label). Called once at
 *  startup; idempotent, safe to call again. */
export function cecOnline(): Promise<{ number: string } | null> {
  return tryInvoke<{ number: string }>("cec_online");
}

/** This machine's headline hardware for the spec card. Null in web mode, on
 *  an older node (no such command), or while the node is still starting —
 *  the card simply doesn't render then. */
export function machineSpecs(): Promise<MachineSpecs | null> {
  return tryInvoke<MachineSpecs>("machine_specs");
}

export function machineResources(gpuNames: string[]): Promise<MachineResources | null> {
  return tryInvoke<MachineResources>("machine_resources", { gpuNames });
}

/** Temps alone — no full scan behind it, cheap to poll. Null in web mode or
 *  on an older node (no such command); the poller just stops updating then. */
export function machineTemps(): Promise<{
  temps: MachineSpecs["temps"];
} | null> {
  return tryInvoke<{ temps: MachineSpecs["temps"] }>("machine_temps");
}

/** Open CEC's TikTok in the system browser — the waiting screen's "catch us
 *  live" link. The URL lives backend-side; web mode opens a plain tab. */
export function openTiktok(): void {
  if (!isTauri()) {
    window.open("https://www.tiktok.com/@criticalerrorcomputing", "_blank");
    return;
  }
  void tryInvoke("open_tiktok");
}

/** Open allmystuff.works in the system browser — the waiting screen's upsell
 *  link (CEC Support runs on the AllMyStuff system; the full app is for your
 *  own machines). Backend-opened in the app, a plain tab in web mode. */
export function openAllmystuffWorks(): void {
  if (!isTauri()) {
    window.open("https://allmystuff.works", "_blank");
    return;
  }
  void tryInvoke("open_allmystuff_works");
}

/** Open the KVM page in the system browser — the "no KVM connected" line on the
 *  KVM card. Backend-opened in the app, a plain tab in web mode. */
export function openKvmStore(): void {
  if (!isTauri()) {
    window.open("https://support.cec.direct/#kvms", "_blank");
    return;
  }
  void tryInvoke("open_kvm_store");
}

/** The technician requests currently awaiting the customer's decision. */
export async function cecPending(): Promise<ConnectRequest[]> {
  const r = await tryInvoke<ConnectRequest[]>("cec_pending");
  return Array.isArray(r) ? r : [];
}

/** Approve a technician's dial with one of the three scopes. `wantControl`
 *  echoes the request so the grant carries the right capability set. Throws on
 *  a real backend failure so the modal can say so. */
export function cecApprove(
  tech: string,
  scope: ApprovalScope,
  sessionId: string,
  wantControl: boolean,
): Promise<void> {
  return mustInvoke("cec_approve", {
    tech,
    scope,
    sessionId,
    wantControl,
  });
}

/** Decline a pending technician request. Revoke access to end active sessions. */
export function cecDeny(tech: string, sessionId: string): Promise<void> {
  return mustInvoke("cec_deny", { tech, sessionId });
}

/** Revoke a technician's standing approval — the "Forget this technician"
 *  action. Bites immediately, mid-session. */
export function cecRevoke(tech: string): Promise<void> {
  return mustInvoke("cec_revoke", { tech });
}

/** Forget a technician's node from the mesh entirely (drops the peer, not just
 *  the grant). Paired with {@link cecRevoke} in the Forget flow. */
export function cecForgetNode(node: string): Promise<void> {
  return mustInvoke("cec_forget_node", { node });
}

/** The customer's standing approvals (persistent + this-session). */
export async function cecGrants(): Promise<Grant[]> {
  const r = await tryInvoke<Grant[]>("cec_grants");
  return Array.isArray(r) ? r : [];
}

/** What each technician's live routes actually carry right now — screen
 *  (viewing) and control (driving input) — keyed by canonical tech id. This,
 *  not session state, is what the "Viewing your screen" chip keys on: a
 *  session outlives the console (chat rides it), so session state over-claims.
 *  Empty in web mode / on error. */
export type ViewingMap = Record<string, { screen: boolean; control: boolean }>;
export async function cecViewing(): Promise<ViewingMap> {
  const r = await tryInvoke<{ techs?: ViewingMap }>("cec_viewing");
  return r?.techs ?? {};
}

/** Set this computer's friendly name (shown to the technician on the mesh).
 *  A convenience beyond the core dial/approve contract; see README. */
export function cecSetLabel(label: string): Promise<null> {
  return tryInvoke("cec_set_label", { label });
}

// ---- CEC chat (live, while a technician is connected) ------------------

/** Send one chat line to `peer` (the connected technician's device id) over the
 *  live session. Returns the node-assigned `{ id, ts }` so the optimistic bubble
 *  can be reconciled. Chat is live-only: the node errors if there's no session
 *  to carry it, so this returns null (and the store keeps the calm optimistic
 *  line) rather than surfacing a stack trace to a customer. */
export function cecChatSend(
  peer: string,
  text: string,
): Promise<{ id: string; ts: number } | null> {
  return tryInvoke<{ id: string; ts: number }>("cec_chat_send", { peer, text });
}

/** The persisted transcript with `peer`, oldest-first. Null in web mode or on a
 *  transient failure (the store keeps whatever it already had). */
export async function cecChatHistory(
  peer: string,
): Promise<CecChatMsg[] | null> {
  const r = await tryInvoke<{ messages: CecChatMsg[] }>("cec_chat_history", {
    peer,
  });
  if (!r) return null;
  return Array.isArray(r.messages) ? r.messages : [];
}

// ---- KVM & claiming (the "KVM and Claiming" card) ----------------------
//
// These call the node's generic mesh commands (the same ones the AllMyStuff
// app drives) straight through — no `cec_` node-side counterpart, the node is
// already the source of truth. See src-tauri/main.rs for the pass-throughs.

/** The node's live mesh snapshot — peers presence has found (with their claim
 *  and KVM adverts) plus this node's own id (`me`). Feeds the KVM & Claiming
 *  card's discovery of claimable CEC KVMs. Null in web mode / on error. */
export function sessionSnapshot(): Promise<SessionSnapshot | null> {
  return tryInvoke<SessionSnapshot>("session_snapshot");
}

export function openSecurity(forApproval = false): Promise<void> {
  return mustInvoke("open_security", { forApproval });
}

/** Adopt a claimable device (a CEC KVM). Errors surface — a claim is an
 *  explicit tap, and the customer should know it didn't take. */
export function claimNode(node: string): Promise<void> {
  return mustInvoke("claim_node", { node });
}

/** Point a claimed KVM at this computer — `target` is our own node id
 *  (`session_snapshot.me`). Errors surface. */
export function kvmAttach(node: string, target: string): Promise<void> {
  return mustInvoke("kvm_attach", { node, target });
}

export function kvmUsbReassignments(): Promise<KvmUsbReassignment[] | null> {
  return tryInvoke<KvmUsbReassignment[]>("kvm_usb_reassignments");
}

export function kvmUsbReassignHere(node: string, previousHost: string): Promise<void> {
  return mustInvoke("kvm_usb_reassign_here", { node, previousHost });
}

/** Map a KVM's web UI (`port`) to a local port; `{ localPort }` is what every
 *  device call below is addressed to. Null in web mode / on error. */
/** The Wi-Fi networks this computer can see, and the one it's joined to.
 *
 *  Unprivileged by design — no UAC, no keychain prompt — so it never reads a
 *  password; reading one is privileged on every platform. It answers the half
 *  the customer can't be expected to get right (the exact network name) and
 *  leaves them the half they know.
 *
 *  Resolves an unsupported-but-quiet result rather than throwing when the
 *  platform can't scan, so the caller can show `note` and fall back to the
 *  manual field. */
export async function hostWifiScan(): Promise<HostWifi> {
  const out = await tryInvoke<HostWifi>("host_wifi_scan", {});
  return (
    out ?? {
      supported: false,
      current: null,
      networks: [],
      note: null,
    }
  );
}

export function siteMap(
  node: string,
  port: number,
  userInitiated = true,
): Promise<{ localPort: number } | null> {
  return tryInvoke<{ localPort: number }>("site_map", { node, port, userInitiated });
}

export function siteMappings() {
  return tryInvoke<Array<{ node: string; port: number; localPort: number; active: boolean }>>("site_mappings");
}

/** One call to a KVM's own web API over the mapped tunnel, performed in Rust.
 *
 *  It has to be Rust, not `fetch`: the webview's origin and the tunnel's
 *  `http://localhost:<port>` are different origins, and the appliance only
 *  sends CORS headers when its own auth is disabled (NanoKVM `server/main.go`),
 *  while the tunnel is a raw TCP proxy that adds none. In the webview a GET's
 *  response is unreadable and any JSON POST dies at a preflight gin never
 *  answers — both as a bare `TypeError: Failed to fetch` with no status, which
 *  is why this used to fail with nothing to report. Rust has no origin, so the
 *  call works and the real status/body come back.
 *
 *  Resolves `{ status, body, error }`: `body` is null when the device didn't
 *  send JSON, and `error` is set (with a `kind` of "timeout" | "connect" |
 *  "other") when the call never got a reply at all. Timeouts stay
 *  distinguishable on purpose — writing Wi-Fi credentials legitimately times
 *  out when the KVM hops onto the new network and the tunnel drops mid-write. */
export async function kvmApiCall(
  port: number,
  path: string,
  opts?: { method?: string; body?: unknown; timeoutMs?: number; background?: boolean },
): Promise<KvmApiCallResult> {
  if (!isTauri()) throw new Error("not available in the browser preview");
  return rawInvoke<KvmApiCallResult>("kvm_api", {
    port,
    path,
    method: opts?.method,
    body: opts?.body,
    timeoutMs: opts?.timeoutMs,
    background: opts?.background,
  });
}

/** Open a KVM's own web UI in the system browser — a LAN IP it reported, or the
 *  loopback port of the site tunnel. Host/port rather than a URL, and the
 *  backend refuses anything that isn't a literal private or loopback IP, so
 *  this stays a named door rather than an open-anything primitive. */
export function openKvmConsole(
  host: string,
  port: number,
  scheme: "http" | "https",
): Promise<void> {
  return mustInvoke("open_kvm_console", { host, port, scheme });
}

/** The shared node checks the role and waits for any approval in AMS. */
export function fleetKick(device: string): Promise<void> {
  return mustInvoke("fleet_kick", { device });
}

export type FleetApproval = {
  target: string;
  action: "admit" | "remove";
  mode: "owner" | "approval" | "code" | "manager";
};

/** Display-only progress. The original command still owns the result. */
export async function onFleetApproval(cb: (notice: FleetApproval) => void): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<FleetApproval>("cec://fleet-approval", (e) => cb(e.payload));
}

/** The node's networks — enumerated to find where a KVM lives for the
 *  reachability check. Null in web mode / on error. */
export async function meshNetworks(): Promise<NetworkSummary[] | null> {
  const r = await tryInvoke<{ networks?: NetworkSummary[] }>("mesh_networks");
  return r ? (r.networks ?? []) : null;
}

/** The live peers on `network`, each with a reachability `status`. Null in web
 *  mode / on error. */
export async function meshPeers(network: string): Promise<MeshPeerInfo[] | null> {
  const r = await tryInvoke<{ peers?: MeshPeerInfo[] }>("mesh_peers", { network });
  return r ? (r.peers ?? []) : null;
}

// ---- CEC events (drive the modal, banner, and access list live) --------

/** A technician is dialing in — drive the 3-choice Approve modal. Returns an
 *  unlisten fn (a no-op in web mode). */
export async function onCecRequest(
  cb: (r: ConnectRequest) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<ConnectRequest>("cec://request", (e) => cb(e.payload));
}

/** A session's state changed (connecting / active / ended) — update the
 *  Connected banner. */
export async function onCecSession(
  cb: (s: SessionEvent) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<SessionEvent>("cec://session", (e) => cb(e.payload));
}

/** The standing-grants set changed — refresh the "who can reach me" list. */
export async function onCecGrants(
  cb: (grants: Grant[]) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<{ grants: Grant[] }>("cec://grants", (e) =>
    cb(e.payload.grants ?? []),
  );
}

/** What technicians' live routes carry changed (console opened/closed, control
 *  granted route came up/down) — repaint the Viewing/Controlling chip. The
 *  node's consent sweep pushes the whole map on every transition. */
export async function onCecViewing(
  cb: (viewing: ViewingMap) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<{ techs?: ViewingMap }>("cec://viewing", (e) =>
    cb(e.payload.techs ?? {}),
  );
}

/** A chat line landed on some technician's transcript — a received line, or the
 *  echo of one we just sent. `peer` is the technician's canonical device id (the
 *  thread key); `message` is the line. Drives the chat panel live. */
export async function onCecChat(
  cb: (e: { peer: string; message: CecChatMsg }) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<{ peer: string; message: CecChatMsg }>("cec://chat", (e) =>
    cb(e.payload),
  );
}

// ---- background service (the local cec-support-service crate) -----------

/** The OS background-service status ({ installed, supported, manager, … }). */
export function serviceStatus(): Promise<ServiceStatus | null> {
  return tryInvoke<ServiceStatus>("service_status");
}

/** Install + start the CEC Support background service (so it reconnects after
 *  reboots during a repair). Elevates on Windows. Returns { ok, output }. */
export function serviceInstall(): Promise<ServiceResult | null> {
  return tryInvoke<ServiceResult>("service_install");
}

/** Stop + remove the background service. */
export function serviceUninstall(): Promise<ServiceResult | null> {
  return tryInvoke<ServiceResult>("service_uninstall");
}

/** Stop the background service without uninstalling it. */
export function serviceStop(): Promise<ServiceResult | null> {
  return tryInvoke<ServiceResult>("service_stop");
}

/** Whether "Start with this computer" (the login item) is registered. */
export async function autostartGet(): Promise<boolean> {
  const r = await tryInvoke<boolean>("autostart_get");
  return r ?? false;
}

/** Register / unregister the login item. Returns the resulting state. */
export async function autostartSet(enabled: boolean): Promise<boolean> {
  const r = await tryInvoke<boolean>("autostart_set", { enabled });
  return r ?? enabled;
}

/** When the app opens with the computer: only while a technician grant is
 *  live (`while_granted`, the default), `always`, or `off`. */
export type AutostartMode = "while_granted" | "always" | "off";

/** The current autostart policy. */
export async function autostartModeGet(): Promise<AutostartMode> {
  const r = await tryInvoke<string>("autostart_mode_get");
  return r === "always" || r === "off" ? r : "while_granted";
}

/** Set the autostart policy and apply it immediately. */
export async function autostartModeSet(mode: AutostartMode): Promise<void> {
  await tryInvoke("autostart_mode_set", { mode });
}

/** Whether closing the window keeps the app running in the tray (opt-in —
 *  off means the close button really quits). */
export async function backgroundGet(): Promise<boolean> {
  const r = await tryInvoke<boolean>("background_get");
  return r ?? false;
}

export function setSystemTitleBars(enabled: boolean): Promise<void> {
  return mustInvoke("set_system_title_bars", { enabled });
}

/** Flip keep-running-in-background. Returns the resulting state. */
export async function backgroundSet(enabled: boolean): Promise<boolean> {
  const r = await tryInvoke<boolean>("background_set", { enabled });
  return r ?? enabled;
}

/** Copy text to the clipboard — used by the "copy my number" button. Uses the
 *  browser clipboard API (available in the Tauri webview too). */
export async function copyToClipboard(text: string): Promise<boolean> {
  try {
    if (typeof navigator !== "undefined" && navigator.clipboard) {
      await navigator.clipboard.writeText(text);
      return true;
    }
  } catch (e) {
    console.warn("clipboard write failed:", e);
  }
  return false;
}

// ---- self-update -------------------------------------------------------
//
// CEC Support's own release feed, not the node's. These degrade to null in web
// mode (no backend), so the settings panel can render a plain version line
// instead of throwing.

/** Current updater state: running version, install kind, prefs, what's staged. */
export function updateStatus(): Promise<UpdateStatus | null> {
  return tryInvoke<UpdateStatus>("update_status");
}

export function componentStatus(): Promise<ComponentStatus | null> {
  return tryInvoke<ComponentStatus>("component_status");
}

export async function componentRepair(component: string): Promise<unknown> {
  if (!isTauri()) throw new Error("component repair needs the installed app");
  const { invoke } = await import("@tauri-apps/api/core");
  return invoke("component_repair", { component });
}

/** Check the release feed now, ignoring the interval cooldown. */
export function updateCheck(): Promise<CheckOutcome | null> {
  return tryInvoke<CheckOutcome>("update_check");
}

/** Apply a staged update to disk. Takes effect when the app next starts. */
export function updateApply(): Promise<{ applied: string | null } | null> {
  return tryInvoke<{ applied: string | null }>("update_apply");
}

/** Apply a staged update and relaunch into it. The process restarts on
 *  success, so this never resolves then — it only returns (throwing) if the
 *  apply failed and we stayed on the old build. Uses a raw invoke so that
 *  failure surfaces instead of being swallowed to null. */
export async function updateRelaunch(): Promise<void> {
  if (!isTauri()) return;
  await rawInvoke("update_relaunch");
}

/** Change updater preferences. Returns the resulting status. */
export function updateSetPrefs(
  prefs: UpdatePrefs,
): Promise<UpdateStatus | null> {
  return tryInvoke<UpdateStatus>("update_set_prefs", { prefs });
}

/** The background ticker reporting what a check decided — the launch check
 *  (~30s after start) and then every `check_interval_hours`. Without this the
 *  ticker is mute: it stages updates nobody is told about, which is what makes
 *  auto-update look like it never runs. No-op listener in web mode. */
export async function onUpdateChecked(
  cb: (o: CheckOutcome) => void,
): Promise<() => void> {
  if (!isTauri()) return () => {};
  const { listen } = await import("@tauri-apps/api/event");
  return listen<CheckOutcome>("update://checked", (e) => cb(e.payload));
}
