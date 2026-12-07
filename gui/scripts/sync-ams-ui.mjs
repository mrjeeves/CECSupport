import { execFileSync } from "node:child_process";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const preview = new URL("../../.allmystuff-ui-rev", import.meta.url);
const pin = new URL("../../.allmystuff-rev", import.meta.url);
const revision = readFileSync(existsSync(preview) ? preview : pin, "utf8").trim();
if (!/^(?:[a-f0-9]{40}|v\d+\.\d+\.\d+)$/.test(revision)) throw new Error("Invalid AllMyStuff UI revision");

const output = fileURLToPath(new URL("../src/ams/upstream/", import.meta.url));
const stamp = join(output, ".revision");
const frontend = [
  "performance.ts", "performance-monitor.svelte.ts", "performance-settings.svelte.ts",
  "toolbox-progress.ts", "types.ts",
  "ui/FleetfilesCapacityBar.svelte", "ui/LocalToolboxCard.svelte",
  "ui/PerformanceChart.svelte", "ui/PerformancePopout.svelte", "ui/PerformancePreview.svelte",
  "ui/PerformanceScopeToggle.svelte", "ui/PerformanceTemperature.svelte", "ui/PerformanceThermometer.svelte",
  "ui/PerformanceWorkspace.svelte", "ui/ToolboxRunStatus.svelte", "ui/ToolboxWindow.svelte",
  "ui/TrafficCapturePanel.svelte", "ui/settings/FontSizeSlider.svelte",
  "ui/settings/PerformanceSection.svelte",
];
const native = [
  "performance_monitor.rs", "performance_settings.rs", "performance_window.rs",
  "secondary_window.rs", "traffic_capture.rs", "window_behavior.rs",
];
const sources = [
  ...frontend.map((file) => ["gui/src/" + file, file]),
  ...native.map((file) => ["gui/src-tauri/src/" + file, "native/" + file]),
];
if (existsSync(stamp) && readFileSync(stamp, "utf8") === revision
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
    // CECSupport's destination is its own Settings page. The full AMS
    // network-management workspace is only available in the AMS desktop app.
    const adapted = file === "ui/PerformanceWorkspace.svelte"
      ? contents.toString("utf8").replace(">Manage meshes</button>", ">Support settings</button>")
      : contents;
    writeFileSync(destination, adapted);
  }
  // Components use the same API names in both hosts. CECSupport's adapter
  // keeps its own customer workflow and forwards local tools to the AMS node.
  writeFileSync(join(output, "tauri.ts"), 'export * from "../bridge";\n');
  writeFileSync(join(output, "store.svelte.ts"), 'export { app } from "../workspace.svelte";\n');
  writeFileSync(join(output, "workspace-features.ts"), 'export type WorkspaceFeatureId = "private-networking";\n');
  writeFileSync(join(output, "ui/CecChatWindow.svelte"), '<script lang="ts">\nimport Chat from "../../../ui/ChatPanel.svelte";\nlet { peer }: { peer: string; embedded?: boolean } = $props();\n</script>\n<Chat {peer} />\n');
  writeFileSync(stamp, revision);
} finally {
  rmSync(temporary, { recursive: true, force: true });
}
