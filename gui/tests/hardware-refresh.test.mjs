import assert from "node:assert/strict";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";

test("hardware samples are throttled and a manual refresh wins over a pending sample", async (t) => {
  const server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false,
    cacheDir: "node_modules/.vite-tests/hardware-refresh",
    plugins: [svelte({ configFile: false, compilerOptions: { runes: true } })],
    server: { middlewareMode: true, watch: null, ws: false },
  });
  t.after(() => server.close());

  const disk = (available_bytes) => ({ name: "System", mount: "C:", available_bytes, total_bytes: 100, removable: false });
  const gpu = { name: "Test GPU", kind: "discrete", vram_bytes: 4096, link_width: 16 };
  let sampleStarted = Promise.withResolvers();
  let sampleResult = Promise.withResolvers();
  const specsStarted = Promise.withResolvers();
  const specsResult = Promise.withResolvers();
  const invoke = t.mock.fn((command, args) => {
    if (command === "machine_resources") {
      assert.deepEqual(args, { gpuNames: [gpu.name] });
      sampleStarted.resolve();
      return sampleResult.promise;
    }
    assert.equal(command, "machine_specs");
    specsStarted.resolve();
    return specsResult.promise;
  });
  globalThis.window = { __TAURI_INTERNALS__: { invoke } };
  t.after(() => { delete globalThis.window; });
  const { store } = await server.ssrLoadModule("/src/store.svelte.ts");
  t.after(() => store.destroy());
  store.specs = { gpus: [gpu], disks: [disk(20)] };

  const sample = store.refreshHardwareResources();
  await sampleStarted.promise;
  await store.refreshHardwareResources();
  sampleResult.resolve({ gpus: [{ name: gpu.name, kind: gpu.kind, link_width: 8 }], disks: [disk(30)] });
  await sample;
  assert.deepEqual(store.specs.disks, [disk(30)]);
  assert.deepEqual(store.specs.gpus, [{ ...gpu, link_width: 8 }]);
  await store.refreshHardwareResources();
  assert.equal(invoke.mock.callCount(), 1);

  sampleStarted = Promise.withResolvers();
  sampleResult = Promise.withResolvers();
  store.nextResourcesAt = 0;
  const staleSample = store.refreshHardwareResources();
  await sampleStarted.promise;
  const refresh = store.refreshSpecs();
  const sameRefresh = store.refreshSpecs();
  await specsStarted.promise;
  specsResult.resolve({ gpus: [gpu], disks: [disk(40)] });
  await Promise.all([refresh, sameRefresh]);
  sampleResult.resolve({ gpus: [{ name: gpu.name }], disks: [disk(10)] });
  await staleSample;
  assert.deepEqual(store.specs.disks, [disk(40)]);
  assert.deepEqual(store.specs.gpus, [gpu]);
  assert.equal(invoke.mock.callCount(), 3);
});
