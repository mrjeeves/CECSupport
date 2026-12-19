import assert from "node:assert/strict";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";

test("Windows repair approval is limited to the requested action and verifies the live node", async (t) => {
  const server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false,
    optimizeDeps: { noDiscovery: true },
    server: { middlewareMode: true, watch: null, ws: false },
  });
  t.after(() => server.close());
  const { requestToolboxAccess } = await server.ssrLoadModule("/src/ams/toolbox-access.ts");
  t.after(() => { delete globalThis.window; });

  async function run(health, choices, install = async () => {}, active = () => true) {
    const prompts = [];
    const invoke = t.mock.fn(install);
    globalThis.window = { __TAURI_INTERNALS__: { invoke } };
    const proceed = await requestToolboxAccess(
      async () => {
        assert.ok(health.length, "unexpected health query");
        return health.shift();
      },
      async (status) => {
        prompts.push(status);
        assert.ok(choices.length, "unexpected prompt");
        return choices.shift();
      },
      active,
    );
    for (const call of invoke.mock.calls) {
      assert.equal(call.arguments[0], "toolbox_enable_repairs");
      assert.deepEqual(call.arguments[1], {});
    }
    return { proceed, prompts, installs: invoke.mock.callCount() };
  }

  assert.deepEqual(await run([true], []), { proceed: true, prompts: [], installs: 0 });
  for (const choice of ["cancel", "limited"]) {
    const result = await run([false], [choice]);
    assert.equal(result.proceed, choice === "limited");
    assert.equal(result.installs, 0);
  }
  const recovered = await run([false, true], ["enable"]);
  assert.equal(recovered.proceed, true);
  assert.equal(recovered.installs, 0);

  const denied = await run([false, false], ["enable", "cancel"], async () => {
    throw new Error("Administrator approval was cancelled.");
  });
  assert.equal(denied.proceed, false);
  assert.equal(denied.installs, 1);
  assert.match(denied.prompts[1].message, /cancelled/);

  const slow = await run([false, false, false, true], ["enable", "enable"]);
  assert.equal(slow.prompts[1].installed, true);
  assert.equal(slow.installs, 1);
  assert.equal(slow.proceed, true);

  let open = true;
  const closed = await run([false, false], ["enable"], async () => { open = false; }, () => open);
  assert.equal(closed.proceed, false);
  assert.equal(closed.installs, 1);
});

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
