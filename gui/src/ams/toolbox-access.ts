import { invoke } from "@tauri-apps/api/core";

export type AccessChoice = "enable" | "limited" | "cancel";
export type AccessStatus = { installed: boolean; message: string };

// A service installation and the privileges of the current node are two
// different facts. Never start a scan on the strength of the UAC result alone.
export async function requestToolboxAccess(
  check: () => Promise<boolean>,
  ask: (status: AccessStatus) => Promise<AccessChoice>,
  active: () => boolean,
): Promise<boolean> {
  if (await check()) return active();
  let installed = false;
  let message = "";
  while (active()) {
    const choice = await ask({ installed, message });
    if (!active() || choice === "cancel") return false;
    if (choice === "limited") return true; // AMS filters the batch by current privileges.
    try {
      // Access may have changed while the customer was reading the prompt.
      if (!installed) {
        if (await check()) return active();
        if (!active()) return false;
        await invoke("toolbox_enable_repairs");
        installed = true;
      }
      if (!active()) return false;
      if (await check()) return active();
      message = "Toolbox is still waiting for administrator access. Check again in a moment.";
    } catch (error) {
      message = error instanceof Error ? error.message : String(error);
    }
  }
  return false;
}
