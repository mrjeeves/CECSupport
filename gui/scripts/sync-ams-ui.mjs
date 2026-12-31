import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const pin = new URL("../../.allmystuff-rev", import.meta.url);
const revision = readFileSync(pin, "utf8").trim();
if (!/^v\d+\.\d+\.\d+$/.test(revision)) throw new Error("Invalid AllMyStuff release pin");

const output = fileURLToPath(new URL("../src/ams/upstream/", import.meta.url));
const stamp = join(output, ".revision");
const sourceStamp = `${revision}:${createHash("sha256").update(readFileSync(new URL(import.meta.url))).digest("hex")}`;
const hostOverrides = {
  "native/credential.rs": [
    ["#[tauri::command]\npub async fn credential_wrap", "pub async fn credential_wrap"],
  ],
  "native/pin_backup.rs": [
    ["#[tauri::command]\npub(crate) async fn save_pin_backup", "pub(crate) async fn save_pin_backup"],
  ],
  // Use the native AMS security surfaces, with navigation inside Support.
  "ui/Security.svelte": [
    [/the AMS lock screen/g, "the app lock screen"],
    ["Lock every AMS window.", "Lock Support and AllMyStuff windows."],
    ["Leave off to keep other apps open when AMS is idle.", "Leave off to keep other windows open while Security stays protected."],
    ["Lock after AMS is idle", "Lock after inactivity"],
    ['import { builtInKey } from "../app-options.svelte";', ""],
    ['import PinBackup from "./settings/PinBackup.svelte"', 'import PinBackup from "../../PinBackupWithEmail.svelte"'],
    ['app.openAppSettings(builtInKey("security"))', 'app.openSecurityRecovery()'],
  ],
  "ui/settings/FleetAuthenticator.svelte": [
    ['import PinBackup from "./PinBackup.svelte"', 'import PinBackup from "../../../PinBackupWithEmail.svelte"'],
  ],
  "ui/settings/PinBackup.svelte": [
    ["Anyone with this file can unlock AMS.", "Anyone with this file can unlock the app."],
    ["AMS will verify it", "Critical Support will verify it"],
  ],
  "ui/settings/PinCards.svelte": [
    ["The AMS lock screen is optional.", "The app lock screen is optional."],
  ],
  "ui/OwnerDevicesMenu.svelte": [
    ["Manage devices", "Device details"],
    ["app.focusNode(device)", "app.showDevice(device)"],
  ],
  "ui/PinGuard.svelte": [
    ['import { notifications } from "../notifications.svelte";', ""],
    [" && !notifications.loading", ""],
    ["AllMyStuff is locked", "Critical Support is locked"],
    ["Starting AllMyStuff", "Starting Critical Support"],
  ],
  "owner-desk.svelte.ts": [
    ["import { meshPolicy, signPolicy,", "import { signPolicy,"],
    // This host has no browser signing path. Never simulate policy writes.
    [/}else if\(app\.browserWorkspace\)\{[\s\S]*?}else if\(!import\.meta\.env\.DEV\)throw Error\(blocked\);/, "}else throw Error(blocked);"],
  ],
  "device-lock.svelte.ts": [
    [/function reportDetails\(\) \{[\s\S]*?\n}/, "function reportDetails() { return app.supportDetails(); }"],
  ],
  "window-frame.svelte.ts": [['title = $state("AllMyStuff")', 'title = $state("Critical Support")']],
  "performance.ts": [["CEC Support and webview", "Critical Support and webview"]],
  // The main window and Toolbox already have their own refresh actions.
  // Only Performance registers AMS window-local refresh handlers.
  "ui/WindowControls.svelte": [
    ["refresh = true", "refresh = app.performancePopout"],
    ["Refresh this window and connections", "Refresh Performance"],
  ],
  // AMS and Support both use 100% opacity. Only the initial window mode
  // differs. Leave saved sizes and AMS's legacy geometry migration intact.
  "native/performance_window.rs": [
    [".unwrap_or_default()\n            .migrate()",
      ".unwrap_or_else(|| Preference { compact: true, ..Preference::default() })\n            .migrate()"],
  ],
  // The native client gets readings from the node. Leave the website's
  // traffic sampler and storage diagnostics out of this build.
  "performance-monitor.svelte.ts": [
    [/  \$effect\(\(\) => \{\n    const browser = app\.browserWorkspace;\n(?:    .*\n)+  \}\);\n/, ""],
  ],
  "ui/PerformanceWorkspace.svelte": [
    ['  import { builtInKey } from "../app-options.svelte";\n', ""],
    ['app.openAppSettings(builtInKey("performance"))', 'app.openSettings("performance")'],
    [">App settings</button>", ">Performance settings</button>"],
    [">Manage meshes</button>", ">Support settings</button>"],
    ['  import BrowserHealth from "./BrowserHealth.svelte";\n', ""],
    ["        {#if app.browserWorkspace}<BrowserHealth />{/if}\n", ""],
  ],
  // Keep AMS's normal launch, polling and Fix All planner. CEC owns the
  // local Windows service prompt and must not open AMS Always On settings.
  "ui/ToolboxWindow.svelte": [
    ['  import AlwaysOnSection from "./settings/AlwaysOnSection.svelte";', '  import ToolboxAccess from "../../ToolboxAccess.svelte";'],
    ['  import { alwaysOnStatus } from "../always-on";\n', ""],
    [/  const service = \$derived\(alwaysOnStatus.*\n  let setupDialog: HTMLDialogElement;\n  let setup = \$state\(false\);/,
      '  let access: ToolboxAccess;\n  const localWindows = $derived(!remote && navigator.platform.startsWith("Win"));'],
    ["event.key === toolboxStatusKey && !fixing", "event.key === toolboxStatusKey && !fixing && !checkingService"],
    [/  async function requestFixAll\(\) \{[\s\S]*?(?=  async function startFixAll\(\))/,
      `  async function repairAccess(tool?: ToolboxTool) {
    if (!localWindows) return tool ? canElevate : !needsElevation || canRunWithoutSetup;
    if (checkingService || disposed) return false;
    checkingService = true;
    const ready = async () => {
      if (!(await refreshHealth())) throw new Error(healthError || "Waiting for Toolbox status. Please try again.");
      return tool ? canElevate : !needsElevation;
    };
    try {
      return await access.request(tool?.title ?? "Fix All", () => !tool && canRunWithoutSetup, ready);
    } catch (reason) {
      if (!disposed) error = String(reason);
      return false;
    } finally {
      checkingService = false;
    }
  }

  async function requestFixAll() {
    if (!canFix || disposed || !(await repairAccess())) return;
    if (!disposed) await startFixAll();
  }

`],
    ["if (toolBusy(tool.id) || (tool.elevated && !canElevate)) return;",
      "if (toolBusy(tool.id) || checkingService || disposed) return;"],
    ["      if (remote && tool.remote_window) {",
      "      if (tool.elevated && (!(await repairAccess(tool)) || disposed)) return;\n      if (remote && tool.remote_window) {"],
    [/\(fixing && !tool\.open\) \|\| toolBusy\(tool\.id\) \|\| \(tool\.elevated && !canElevate\)/g,
      "checkingService || (fixing && !tool.open) || toolBusy(tool.id) || (tool.elevated && !canElevate && !localWindows)"],
    ["disabled={healthLoading || recentEventsLoading || fixing}", "disabled={checkingService || healthLoading || recentEventsLoading || fixing}"],
    ['{fixing ? "Fixing…" : "Fix All"}', '{fixing ? "Fixing…" : checkingService && !starting.length ? "Checking…" : "Fix All"}'],
    [/<dialog bind:this=\{setupDialog\}[\s\S]*?<\/dialog>/, '<ToolboxAccess bind:this={access} />'],
    [/  dialog \{ width:[\s\S]*?(?=  \.toolbox \{)/, ""],
  ],
  "ui/settings/PerformanceSection.svelte": [
    ["AllMyStuff and CEC Support", "AllMyStuff and Critical Support"],
    ["Performance uses the Tasks font size.", "Performance screen font size"],
  ],
};
const frontend = [
  "security.ts", "device-lock.svelte.ts", "window-security.ts", "refresh-flow.ts",
  "owner-vault.ts", "owner-security.ts", "owner-desk.svelte.ts", "mesh-approval.ts",
  "incident-capture.svelte.ts", "security-activity.svelte.ts",
  "ui/PinGuard.svelte", "ui/RefreshProgress.svelte", "ui/Security.svelte",
  "ui/OwnerDevicesMenu.svelte", "ui/OwnerPrompt.svelte", "ui/settings/OwnerActivity.svelte",
  "ui/settings/FleetAuthenticator.svelte", "ui/settings/SecuritySwitch.svelte",
  "ui/settings/PinCards.svelte", "ui/settings/PinMark.svelte",
  "ui/settings/PinBackup.svelte", "browser/browser-file-save.ts",
  "window-frame.svelte.ts", "window-refresh.ts", "window-close.ts", "app-icon-format.ts",
  "ui/WindowBar.svelte", "ui/WindowControls.svelte",
  "ui/WindowIcon.svelte", "ui/tasks/AppIcon.svelte", "fleet-apps.ts", "ui/RefreshButton.svelte",
  "performance.ts", "performance-monitor.svelte.ts", "performance-settings.svelte.ts",
  "toolbox-alerts.svelte.ts", "toolbox-status.ts", "toolbox-progress.ts", "types.ts", "device-map.ts",
  "always-on.ts", "ui/tasks/Icon.svelte", "ui/FleetfilesCapacityBar.svelte", "ui/LocalToolboxCard.svelte",
  "ui/PerformanceChart.svelte", "ui/PerformancePopout.svelte", "ui/PerformancePreview.svelte",
  "ui/PerformanceScopeToggle.svelte", "ui/PerformanceTemperature.svelte", "ui/PerformanceThermometer.svelte",
  "ui/PerformanceWorkspace.svelte", "ui/ToolboxRunStatus.svelte", "ui/ToolboxWindow.svelte",
  "ui/TrafficCapturePanel.svelte", "ui/settings/FontSizeSlider.svelte",
  "ui/settings/PerformanceSection.svelte",
];
const native = [
  "credential.rs", "pin_backup.rs",
  "performance_monitor.rs", "performance_settings.rs", "performance_window.rs",
  "secondary_window.rs", "traffic_capture.rs", "window_behavior.rs", "window_frame/linux.rs",
];
const sources = [
  ...frontend.map((file) => ["gui/src/" + file, file]),
  ...native.map((file) => ["gui/src-tauri/src/" + file, "native/" + file]),
  // Rust resolves children of a #[path] module beside the imported file.
  // Keep AMS's `mod linux;` beside its implementation without rewriting it.
  ["gui/src-tauri/src/window_frame.rs", "native/window_frame/mod.rs"],
];
if (existsSync(stamp) && readFileSync(stamp, "utf8") === sourceStamp
  && sources.every(([, file]) => existsSync(join(output, file)))) process.exit(0);

const local = process.env.CEC_AMS_UI_CHECKOUT;
const temporary = mkdtempSync(join(tmpdir(), "cec-ams-ui-"));
try {
  if (!local) {
    const archive = join(temporary, "source.tar.gz");
    const response = await fetch(`https://codeload.github.com/mrjeeves/AllMyStuff/tar.gz/${revision}`, {
      signal: AbortSignal.timeout(120_000),
    });
    if (!response.ok) throw new Error(`Downloading AllMyStuff UI: HTTP ${response.status}`);
    writeFileSync(archive, Buffer.from(await response.arrayBuffer()));
    const root = `AllMyStuff-${revision.replace(/^v/, "")}`;
    execFileSync("tar", ["-xzf", archive, "--strip-components=1", "-C", temporary, "--",
      ...sources.map(([file]) => `${root}/${file}`)], { stdio: "inherit" });
  }
  for (const [source, file] of sources) {
    const contents = local
      ? execFileSync("git", ["-c", `safe.directory=${local.replaceAll("\\", "/")}`, "-C", local, "show", `${revision}:${source}`])
      : readFileSync(join(temporary, source));
    const destination = join(output, file);
    mkdirSync(dirname(destination), { recursive: true });
    let adapted = contents.toString("utf8");
    for (const [before, after] of hostOverrides[file] ?? []) {
      const matches = typeof before === "string" ? adapted.includes(before) : before.test(adapted);
      if (!matches) throw new Error(`Review CECSupport’s share of ${file} for AllMyStuff ${revision}`);
      adapted = adapted.replace(before, after);
    }
    writeFileSync(destination, adapted);
  }
  // Components use the same API names in both hosts. CECSupport's adapter
  // keeps its own customer workflow and forwards local tools to the AMS node.
  writeFileSync(join(output, "tauri.ts"), 'export * from "../bridge";\nexport { onBundle, onOwnerRequest } from "../security.svelte";\n');
  writeFileSync(join(output, "store.svelte.ts"), 'export { app } from "../workspace.svelte";\nexport { canonicalNodeId } from "../security.svelte";\n');
  writeFileSync(join(output, "app-library.svelte.ts"), 'export type { SecurityLibrary as AppLibrary } from "../security.svelte";\n');
  writeFileSync(join(output, "notifications.ts"), 'export { notifySecurity as notify } from "../security.svelte";\n');
  writeFileSync(join(output, "ui/CecChatWindow.svelte"), '<script lang="ts">\nimport Chat from "../../../ui/ChatPanel.svelte";\nlet { peer }: { peer: string; embedded?: boolean } = $props();\n</script>\n<Chat {peer} />\n');
  writeFileSync(stamp, sourceStamp);
} finally {
  rmSync(temporary, { recursive: true, force: true });
}
