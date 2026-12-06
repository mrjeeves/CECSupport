import assert from "node:assert/strict";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";

let server, store, watchKvmHelp;
before(async () => {
  server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false,
    plugins: [svelte({ configFile: false, compilerOptions: { runes: true } })],
    server: { middlewareMode: true, watch: null, ws: false },
  });
  globalThis.window = { __TAURI_INTERNALS__: {} };
  ({ store } = await server.ssrLoadModule("/src/store.svelte.ts"));
  ({ watchKvmHelp } = await server.ssrLoadModule("/src/watch-kvm-help.ts"));
});
after(async () => {
  store?.destroy();
  delete globalThis.window;
  await server?.close();
});

test("discovery stays local; passive reads reuse the route and wait for reconnection after refusal", async () => {
  const calls = [];
  const node = "appliance-ABCDE";
  const site = { id: "web", port: 80, scheme: "http" };
  let status = "active";
  let mappings = [];
  window.__TAURI_INTERNALS__.invoke = async (cmd, args) => {
    calls.push({ cmd, args });
    switch (cmd) {
      case "session_snapshot": return { ready: true, me: "me", peers: [
        { node, owner: "me", features: ["kvm"], sites: [site] },
        { node: "unclaimed", claimable: true, features: ["kvm"], sites: [site] },
      ] };
      case "mesh_networks": return { networks: [{ network_id: "lan" }] };
      case "mesh_peers": return { peers: [{ device_id: node, status }, { device_id: "unclaimed", status: "active" }] };
      case "site_mappings": return mappings;
      case "site_map": return args.userInitiated ? { localPort: 47001 } : null;
      case "kvm_api": return { status: 200, localPort: args.port, body: { code: 0, data: { enabled: true } } };
      default: throw new Error(cmd);
    }
  };
  const argsFor = (cmd) => calls.filter((call) => call.cmd === cmd).map((call) => call.args);
  for (let i = 0; i < 5; i++) await store.refreshKvms();
  assert.equal(store.cecKvms.length, 2);
  assert.deepEqual(calls.filter(({ cmd }) => !["session_snapshot", "mesh_networks", "mesh_peers"].includes(cmd)), []);
  await store.loadKvmHelp(node);
  await store.loadKvmHelp(node);
  assert.deepEqual(argsFor("site_map"), [{ node, port: 80, userInitiated: false }]);
  assert.equal(argsFor("kvm_api").length, 0);
  mappings = [{ node: "appliance", port: 80, localPort: 47002, active: true }];
  await store.loadKvmHelp(node);
  assert.equal(argsFor("kvm_api")[0].port, 47002);
  assert.equal(argsFor("kvm_api")[0].background, true);
  mappings[0].active = false;
  await store.loadKvmHelp(node);
  assert.equal(argsFor("kvm_api").length, 1);
  assert.equal(argsFor("site_map").length, 1);
  status = "offline";
  await store.refreshKvms();
  status = "active";
  mappings = [];
  await store.refreshKvms();
  await store.loadKvmHelp(node);
  assert.equal(argsFor("site_map").length, 2);
  await store.refreshKvmsVisibly();
  assert.deepEqual(argsFor("site_map").at(-1), { node, port: 80, userInitiated: true });
  assert.equal(argsFor("kvm_api").at(-1).background, false);
  assert.equal(argsFor("kvm_api").length, 2);
  assert.equal(argsFor("site_map").length, 3);
});

test("only visible owned rows refresh, at most once a minute between user actions", (t) => {
  let now = 0, observe;
  t.mock.timers.enable({ apis: ["setTimeout"] });
  t.mock.method(performance, "now", () => now);
  const read = t.mock.method(store, "loadKvmHelp", async () => {});
  const page = new EventTarget();
  page.hidden = false;
  globalThis.IntersectionObserver = class {
    constructor(callback) { observe = (isIntersecting) => callback([{ isIntersecting }]); }
    observe() {}
    disconnect() {}
  };
  t.after(() => { delete globalThis.IntersectionObserver; });
  const row = watchKvmHelp({ ownerDocument: page }, undefined);
  t.after(() => row.destroy());
  const advance = (ms) => { now += ms; t.mock.timers.tick(ms); };
  observe(true);
  assert.equal(read.mock.callCount(), 0);
  row.update("owned");
  observe(false);
  observe(true);
  assert.equal(read.mock.callCount(), 1);
  advance(60_000);
  assert.equal(read.mock.callCount(), 2);
  page.hidden = true;
  page.dispatchEvent(new Event("visibilitychange"));
  advance(120_000);
  observe(false);
  page.hidden = false;
  page.dispatchEvent(new Event("visibilitychange"));
  assert.equal(read.mock.callCount(), 2);
  observe(true);
  assert.equal(read.mock.callCount(), 3);
  row.update(undefined);
  advance(60_000);
  assert.equal(read.mock.callCount(), 3);
  row.destroy();
  observe(true);
  advance(60_000);
  assert.equal(read.mock.callCount(), 3);
});
