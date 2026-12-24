import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";

type Mode = ["none" | "standalone" | "grouped", number, boolean, number];

export function showWorkspaceApps() {
  return invoke<void>("workspace_show_apps");
}

// The browser, popouts and support sessions never bind a workspace.
export function connectWorkspace(firstFrame: Promise<void> = Promise.resolve()) {
  let active = true;
  let revision = 0;
  let announced = false;
  let stop: (() => void) | undefined;
  const root = document.documentElement;
  const ready = async () => {
    // AMS resolves this after the lock or recovery screen is mounted.
    await firstFrame;
    if (!active || announced || root.dataset.workspace === "none") return;
    // A parked WebView can suspend animation frames. Commit layout before
    // acknowledging a replacement even while its window is still private.
    await document.fonts.ready;
    if (!active || announced || root.dataset.workspace === "none") return;
    root.getBoundingClientRect();
    announced = true;
    await invoke("workspace_ready");
  };
  const set = ([mode, height, sidebar, footer]: Mode) => {
    if (!active) return;
    root.dataset.workspace = mode;
    root.dataset.placement = sidebar ? "sidebar" : mode === "grouped" ? "tabs" : "standalone";
    if (footer > 0) root.style.setProperty("--cds-footer-height", (footer / window.devicePixelRatio) + "px");
    else root.style.removeProperty("--cds-footer-height");
    if (height > 0) root.style.setProperty("--cds-native-height", (height / window.devicePixelRatio) + "px");
    else root.style.removeProperty("--cds-native-height");
    if (mode !== "none" && !announced) void ready().catch(console.warn);
  };
  void listen<Mode>("cec-layout", ({ payload }) => {
    revision++;
    set(payload);
  }).then(async (unsubscribe) => {
    if (!active) return unsubscribe();
    stop = unsubscribe;
    const before = revision;
    const mode = await invoke<Mode>("workspace_mode");
    if (revision === before) set(mode);
  }).catch((error) => console.warn("Window layout unavailable", error));
  return () => {
    active = false;
    stop?.();
    delete root.dataset.workspace;
    delete root.dataset.placement;
    root.style.removeProperty("--cds-footer-height");
    root.style.removeProperty("--cds-native-height");
  };
}
