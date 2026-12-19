import { getCurrentWindow } from "@tauri-apps/api/window";
import { store } from "../store.svelte";
import { isTauri, openToolbox, serviceStatus } from "../tauri";
import { networkDisplayName } from "./upstream/types";

let settingsPage = $state<"performance" | "font_size">("performance");

// The shared components are also mounted in auxiliary windows. Those windows
// use the native node bridge directly and do not initialize another CEC store.
export const app = {
  browserWorkspace: null,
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
  toast(_severity: string, message: string) { store.notify(message); },
};
