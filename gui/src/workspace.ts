import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";

// Only the main window subscribes. No support data or app commands.
type Mode = "none" | "standalone" | "grouped";
export function connectWorkspace() {
  let active = true;
  let revision = 0;
  let stop: (() => void) | undefined;
  const set = (mode: Mode) => {
    if (active) document.documentElement.dataset.workspace = mode;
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
    requestAnimationFrame(() => {
      if (active && mode !== "none") void invoke("workspace_ready").catch(console.warn);
    });
  }).catch((error) => console.warn("Window layout unavailable", error));
  return () => {
    active = false;
    stop?.();
    delete document.documentElement.dataset.workspace;
  };
}
