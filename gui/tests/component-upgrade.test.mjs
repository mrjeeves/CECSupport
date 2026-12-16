import assert from "node:assert/strict";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";

test("an older support install updates the live node and mesh and leaves newer tools alone", async (t) => {
  const server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false,
    cacheDir: "node_modules/.vite-tests/component-upgrade",
    plugins: [svelte({ configFile: false, compilerOptions: { runes: true } })],
    server: { middlewareMode: true, watch: null, ws: false },
  });
  t.after(() => server.close());

  const rows = [
    { id: "allmystuff", current: "0.4.6", pinned: "v0.5.0" },
    { id: "myownmesh", current: "0.3.22", pinned: "v0.4.0" },
    { id: "amst", current: "0.5.1", pinned: "v0.5.0" },
  ];
  const repairs = [];
  const invoke = async (cmd, args) => {
    if (cmd === "component_status") return { rows: structuredClone(rows) };
    assert.equal(cmd, "component_repair");
    repairs.push(args.component);
    const row = rows.find(r => r.id === args.component);
    row.current = row.pinned.slice(1);
  };
  globalThis.window = { __TAURI_INTERNALS__: { invoke } };
  t.after(() => { delete globalThis.window; });
  const { store } = await server.ssrLoadModule("/src/store.svelte.ts");
  t.after(() => store.destroy());

  assert.equal(await store.repairInstalledComponents(), true);
  assert.deepEqual(repairs, ["allmystuff", "myownmesh"]);
  assert.deepEqual(store.componentVersions.map(r => r.current), ["0.5.0", "0.4.0", "0.5.1"]);
  assert.equal(await store.repairInstalledComponents(), true);
  assert.equal(repairs.length, 2);

  // An existing 0.3.0 install needs both patch releases even though
  // it already supports hybrid key exchange.
  rows[0].pinned = "v0.5.1";
  rows[1].pinned = "v0.4.1";
  rows[2].pinned = "v0.5.1";
  assert.equal(await store.repairInstalledComponents(), true);
  assert.deepEqual(repairs.slice(2), ["allmystuff", "myownmesh"]);
  assert.deepEqual(store.componentVersions.map(r => r.current), ["0.5.1", "0.4.1", "0.5.1"]);
  assert.equal(await store.repairInstalledComponents(), true);
  assert.equal(repairs.length, 4);

  // 0.3.1 already has the current mesh. Only the node and AMST need updating.
  rows[0].pinned = rows[2].pinned = "v0.5.5";
  assert.equal(await store.repairInstalledComponents(), true);
  assert.deepEqual(repairs.slice(4), ["allmystuff", "amst"]);
  assert.deepEqual(store.componentVersions.map(r => r.current), ["0.5.5", "0.4.1", "0.5.5"]);
  assert.equal(await store.repairInstalledComponents(), true);
  assert.equal(repairs.length, 6);
});
