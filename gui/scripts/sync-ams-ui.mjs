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
const cecPopoutOpacity = 100;
const hostOverrides = {
  "window-frame.svelte.ts": [['title = $state("AllMyStuff")', 'title = $state("CEC Support")']],
  "performance.ts": [["opacity: 70,", `opacity: ${cecPopoutOpacity},`]],
  "native/performance_settings.rs": [
    ["opacity: 70,", `opacity: ${cecPopoutOpacity},`],
    ["assert_eq!(store.get().opacity, 70);", `assert_eq!(store.get().opacity, ${cecPopoutOpacity});`],
  ],
  // The native client gets readings from the node. Leave the website's
  // traffic sampler and storage diagnostics out of this build.
  "performance-monitor.svelte.ts": [
    [/  \$effect\(\(\) => \{\n    const browser = app\.browserWorkspace;\n(?:    .*\n)+  \}\);\n/, ""],
  ],
  "ui/PerformanceWorkspace.svelte": [
    [">Manage meshes</button>", ">Support settings</button>"],
    ['  import BrowserHealth from "./BrowserHealth.svelte";\n', ""],
    ["        {#if app.browserWorkspace}<BrowserHealth />{/if}\n", ""],
  ],
  // CEC runs only the local Toolbox. Its installer owns the service, and
  // the node's live health response determines which repairs it can run.
  "ui/ToolboxWindow.svelte": [
    ['  import AlwaysOnSection from "./settings/AlwaysOnSection.svelte";\n', ""],
    ["if (known && service.running && needsElevation)", "if (known && needsElevation)"],
    ["if (needsElevation || (!remote && service.offline))", "if (needsElevation)"],
    [/    <p>Some scans and repairs need administrator access\..*<\/p>\n    \{#if remote\}\n.*\n    \{:else\}\n      <AlwaysOnSection serviceOnly \/>\n    \{\/if\}/,
      `    <p>Some scans and repairs need administrator access.</p>
    {#if app.serviceInfo?.platform === "windows" && app.serviceInfo.installed}
      <p>In CEC Support, open Settings → Updates and repair the CEC Support service payload. Then refresh Toolbox status.</p>
    {:else}
      <p>Ask your technician to help enable system repairs, then refresh Toolbox status.</p>
    {/if}`],
  ],
  "ui/settings/PerformanceSection.svelte": [
    ["Main Performance view uses the Tasks font size.", "Main Performance view font size"],
  ],
};
const frontend = [
  "window-frame.svelte.ts", "ui/WindowBar.svelte", "ui/WindowControls.svelte",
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
  writeFileSync(join(output, "tauri.ts"), 'export * from "../bridge";\n');
  writeFileSync(join(output, "store.svelte.ts"), 'export { app } from "../workspace.svelte";\n');
  writeFileSync(join(output, "ui/CecChatWindow.svelte"), '<script lang="ts">\nimport Chat from "../../../ui/ChatPanel.svelte";\nlet { peer }: { peer: string; embedded?: boolean } = $props();\n</script>\n<Chat {peer} />\n');
  writeFileSync(stamp, sourceStamp);
} finally {
  rmSync(temporary, { recursive: true, force: true });
}
