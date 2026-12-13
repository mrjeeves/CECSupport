import assert from "node:assert/strict";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";

let server, store, render, StartScreen, AccessList;
before(async () => {
  server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false,
    // SSR and the running webview must never share the optimized Svelte entry.
    cacheDir: "node_modules/.vite-tests/overview",
    plugins: [svelte({ configFile: false, compilerOptions: { runes: true } })],
    server: { middlewareMode: true, watch: null, ws: false },
  });
  ({ store } = await server.ssrLoadModule("/src/store.svelte.ts"));
  ({ render } = await server.ssrLoadModule("svelte/server"));
  // Exercise the two customer-facing surfaces before CI syncs the AMS tools.
  ({ default: StartScreen } = await server.ssrLoadModule("/src/ui/StartScreen.svelte"));
  ({ default: AccessList } = await server.ssrLoadModule("/src/ui/AccessList.svelte"));
});
after(async () => {
  store?.destroy();
  await server?.close();
});

function overview() {
  return render(StartScreen).body + render(AccessList).body;
}

test("the main window follows shorter and taller views and accounts for the native frame", async () => {
  const { fittedHeight } = await server.ssrLoadModule("/src/main-window-fit.ts");
  const bounds = {
    inner: { height: 660 }, outer: { height: 699 }, top: 100,
    area: { position: { y: 0 }, size: { height: 1040 } },
  };
  assert.equal(fittedHeight(399.6, 1, bounds), 400);
  assert.equal(fittedHeight(810, 1, bounds), 810);
  assert.equal(fittedHeight(1200, 1, bounds), 901);
  assert.equal(fittedHeight(399.6, 1, { ...bounds, top: 720 }), 281);
});

test("fractional scaling converts only the content, including on a monitor above the primary", async () => {
  const { fittedHeight } = await server.ssrLoadModule("/src/main-window-fit.ts");
  const bounds = {
    inner: { height: 800 }, outer: { height: 809 }, top: -950,
    area: { position: { y: -1440 }, size: { height: 1392 } },
  };
  assert.equal(fittedHeight(621.5, 1.25, bounds), 777);
  assert.equal(fittedHeight(800, 1.25, bounds), 893);
  assert.equal(fittedHeight(1200, 1.25, { ...bounds, top: undefined }), 1383);
});

test("the next launch remembers the title bar choice and rolls back a failed save", async (t) => {
  const invoke = t.mock.fn(async (command, args) => {
    assert.equal(command, "set_system_title_bars");
    if (!args.enabled) throw new Error("Read-only preferences");
  });
  globalThis.window = { __TAURI_INTERNALS__: { invoke } };
  t.after(() => { delete globalThis.window; });
  assert.equal(store.nextSystemTitleBars, null);
  await store.saveTitleBars(true);
  assert.equal(store.nextSystemTitleBars, true);
  await store.saveTitleBars(false);
  assert.equal(store.nextSystemTitleBars, true);
  assert.equal(store.savingTitleBars, false);
  assert.match(store.toast, /Read-only preferences/);
  assert.equal(invoke.mock.callCount(), 2);
});

test("the support number gives way to chat, with screen status tied to the viewing event", () => {
  store.status = { number: "123456789" };
  assert.match(overview(), /Copy support number 123 456 789/);
  store.sessions = {
    current: { session_id: "current", state: "active", tech: "alex-AB123", agent_name: "Alex" },
  };
  store.activeChatPeer = "alex";
  const chatting = overview();
  assert.doesNotMatch(chatting, /Copy support number|[Vv]iewing your screen|[Cc]ontrolling your screen/);
  assert.match(chatting, /Chat with Alex/);
  store.viewing = { alex: { screen: true, control: false } };
  assert.match(overview(), /Viewing your screen/);
  store.viewing = { alex: { screen: true, control: true } };
  const sharing = overview();
  assert.equal(sharing.match(/Controlling your screen/g)?.length, 1);
  assert.match(sharing, /Disconnect &amp; forget/);
  store.viewing = {};
  assert.doesNotMatch(overview(), /Controlling your screen/);
});
