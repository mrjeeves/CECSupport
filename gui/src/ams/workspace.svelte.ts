import { getCurrentWindow } from "@tauri-apps/api/window";
import { store } from "../store.svelte";
import { isTauri, openToolbox, serviceStatus } from "../tauri";
import { networkDisplayName } from "./upstream/types";
import { windowRefresh } from "./upstream/window-refresh";
import { invoke } from "@tauri-apps/api/core";
import { canonicalNodeId, fleetRole, library } from "./security.svelte";
import type { desktopProgress } from "./upstream/refresh-flow";

let settingsPage = $state<"performance" | "font_size">("performance");
let refreshing = $state(false);

// The shared components are also mounted in auxiliary windows. Those windows
// use the native node bridge directly and do not initialize another CEC store.
export const app = {
  get localId() { return library.context?.me || store.localId || "this"; },
  get ownedFleet() { return library.context; },
  get inFleet() { return !!library.context?.in_fleet; },
  get fleetNetworkId() { return library.securityScope || null; },
  get myFleetRole() { return this.fleetRoleOf(this.localId); },
  get canManageFleet() { return this.myFleetRole === "owner" || this.myFleetRole === "manager"; },
  get fleetMfaEnrolled() { return library.mfa; },
  set fleetMfaEnrolled(value: boolean) { library.mfa = value; },
  async loadFleetMfa() {
    const scope = library.securityScope;
    try {
      const status = await invoke<{enrolled:boolean}>("fleet_mfa_status");
      if (scope === library.securityScope) library.mfa = status.enrolled;
    } catch { library.message = "Couldn’t check the external authenticator. Reopen Security."; }
  },
  fleetRoleOf(id: string) { return fleetRole(library.context, id); },
  isMe(id: string) { return canonicalNodeId(id) === canonicalNodeId(this.localId); },
  node(id: string) {
    return library.context?.members.find(m => canonicalNodeId(m.device) === canonicalNodeId(id));
  },
  showDevice(id: string) { library.message = (this.node(id)?.label || "Device") + " · " + id; },
  supportDetails() {
    return [
      ...store.pending.map(r => "Support request · " + r.agent_name),
      ...Object.values(store.sessions).map(s => "Support session · " + s.agent_name + " · " + s.state),
      ...store.grants.map(g => "Support approval · " + g.agent_name),
    ].slice(0, 24).map(s => s.replace(/[\p{Cc}\p{Cf}]/gu, "").slice(0, 100));
  },
  get taskLocation() { return { selected: "" }; },
  get refreshProgress(): ReturnType<typeof desktopProgress> | undefined { return undefined; },
  openSecurityRecovery() { library.recovery = true; },
  browserWorkspace: null,
  performancePopout: new URLSearchParams(window.location.search).has("performance"),
  get refreshing() { return refreshing; },
  // AMS calls this from its caption button. Refresh just this webview so
  // a performance refresh cannot interrupt an active support connection.
  async restartNetwork(_allWindows = false) {
    if (refreshing) return;
    refreshing = true;
    try {
      await windowRefresh.run();
    } catch (error) {
      console.warn("Performance refresh failed", error);
    } finally {
      refreshing = false;
    }
  },
  get backendConnected() {
    // Wait for a real node response before the main window's first scheduled
    // health check. The separate Toolbox window has no CEC store bring-up.
    return isTauri() && (getCurrentWindow().label !== "main" || store.online);
  },
  get settingsOpen() { return store.view === "settings"; },
  get serviceInfo() { return store.service; },
  get serviceBusy() { return store.busy || store.componentBusy === "cec_service"; },
  get localNode() {
    return store.computerName ? {
      id: "local",
      label: store.computerName,
      features: [] as string[],
      summary: store.specs ? { os: store.specs.os } : undefined,
    } : undefined;
  },
  get settingsTab() { return settingsPage; },
  set settingsTab(page: "performance" | "font_size") { settingsPage = page; },
  async loadServiceStatus() {
    const status = await serviceStatus();
    store.service = status;
    return status !== null;
  },
  markChatRead(peer: string) { store.markChatRead(peer); },
  supportChatUnread(peer: string) { return store.chatUnreadFor(peer); },
  // The network action is labelled "Support settings" in the CEC host.
  openTask(_task: "networking") { store.openSettings(); },
  openSettings(page: "performance") {
    settingsPage = page;
    store.openSettings(page);
  },
  openToolbox() { void openToolbox().catch((error) => store.notify(String(error))); },
  init() {},
  machineByAnyId(_peer: string): typeof this.localNode { return undefined; },
  capsOf(_peer: string): { id: string }[] { return []; },
  openConsole(_peer: string) { store.notify("Open remote consoles in AllMyStuff."); },
  async openApplicationWindow(_cap: { id: string }) {
    throw new Error("Open remote application consoles in AllMyStuff.");
  },
  isManagedCecMesh(network: { network_id: string }) {
    return network.network_id === "cecsupport-clients" || /^cec-\d{9}$/.test(network.network_id);
  },
  meshLabel(network: { network_id: string; config_id: string; label: string }) {
    return networkDisplayName(network);
  },
  toast(_severity: string, message: string) {
    if (location.pathname.endsWith("/security.html")) library.message = message;
    else store.notify(message);
  },
};
