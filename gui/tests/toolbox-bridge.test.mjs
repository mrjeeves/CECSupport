import assert from "node:assert/strict";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";

test("the Support alert and Wizard use the local AMS Toolbox operations", async (t) => {
  const server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false,
    optimizeDeps: { noDiscovery: true },
    server: { middlewareMode: true, watch: null, ws: false },
  });
  t.after(() => server.close());
  const invoke = t.mock.fn(async () => null);
  globalThis.window = { __TAURI_INTERNALS__: { invoke } };
  t.after(() => { delete globalThis.window; });

  const toolbox = await server.ssrLoadModule("/src/ams/bridge.ts");
  await toolbox.toolboxCachedHealth();
  await toolbox.toolboxHealth("local");
  await toolbox.toolboxFixAll("local");
  await toolbox.toolboxFixAllStatus("local");
  await assert.rejects(toolbox.toolboxFixAll("another-device"), /this computer/);

  assert.deepEqual(invoke.mock.calls.map(({ arguments: args }) => args.slice(0, 2)), [
    ["ams_toolbox", { operation: { kind: "cached_health" } }],
    ["ams_toolbox", { operation: { kind: "health" } }],
    ["ams_toolbox", { operation: { kind: "fix_all" } }],
    ["ams_toolbox", { operation: { kind: "fix_all_status" } }],
  ]);
});
