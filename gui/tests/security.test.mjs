import assert from "node:assert/strict";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";
import { createServer } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";
import { BlobReader, ZipReader, TextWriter } from "@zip.js/zip.js";

let server, security;
before(async () => {
  server = await createServer({
    root: fileURLToPath(new URL("../", import.meta.url)),
    configFile: false, cacheDir: "node_modules/.vite-tests/security",
    plugins: [svelte({ configFile: false, compilerOptions: { runes: true } })],
    server: { middlewareMode: true, watch: null, ws: false },
  });
  globalThis.window = { __TAURI_INTERNALS__: {} };
  security = await server.ssrLoadModule("/src/ams/security.svelte.ts");
});
after(async () => {
  delete globalThis.window;
  await server?.close();
});

test("the signed roster governs the three PIN roles, including a founder without a stamped role", () => {
  const context = { me: "mine-ABCDE", is_owner: true, members: [
    { device: "mine" }, { device: "technician", role: "controller" },
    { device: "restricted", role: "limited" }, { device: "other" },
  ] };
  assert.equal(security.fleetRole(context, "mine"), "owner");
  assert.equal(security.fleetRole(context, "technician-ABCDE"), "manager");
  assert.equal(security.fleetRole(context, "restricted"), "limited");
  assert.equal(security.fleetRole(context, "other"), "member");
  assert.equal(security.fleetRole(context, "unknown"), null);
});

test("security records follow scope changes and reject stale writes", async () => {
  const library = new security.SecurityLibrary();
  const { createPin, initialOptions } = await server.ssrLoadModule("/src/ams/upstream/security.ts");
  const { policy } = await createPin("428136", initialOptions);
  let scope = "";
  const calls = [];
  let resolve;
  window.__TAURI_INTERNALS__.invoke = async (command, args) => {
    if (command === "security_context") return { network_id: scope, me: "device", members: [] };
    assert.equal(command, "security_records");
    calls.push(args);
    if (args.scope === "previous") return new Promise(done => { resolve = done; });
    return { records: [{id:":security/policy",value:policy}], protected: !!scope };
  };
  await library.refresh();
  assert.equal(library.ready, true);
  assert.equal(library.policy.id, policy.id);
  const before = library.policy;
  await library.savePolicy(null, before);
  assert.deepEqual(calls.at(-1), { scope: "", change: {id:":security/policy", value:null} });
  scope = "previous";
  const previous = library.refresh();
  await new Promise(r => setImmediate(r));
  scope = "current";
  await library.refresh();
  resolve({records:[],protected:false});
  await previous;
  assert.equal(library.securityScope, "current");
  assert.equal(library.policy.id, policy.id);
  await assert.rejects(library.savePolicy(null, {}), /changed/);
  await assert.rejects(library.recordFailure({source:"device"}, 0, "previous"), /changed/);
});

test("email drafts include only a password-protected backup, never a recipient or passphrase", async () => {
  const { recoveryAttachment, recoveryDraft } = await server.ssrLoadModule("/src/ams/recovery-email.ts");
  const data = JSON.stringify({format:"test-recovery", secret:"fictional-credential"});
  const password = "separate test passphrase";
  await assert.rejects(recoveryAttachment(data, false, "123456"), /passphrase/);
  for (const owner of [false, true]) {
    const archive = await recoveryAttachment(data, owner, password);
    const draft = await (await recoveryDraft(archive)).text();
    assert.match(draft, /^X-Unsent: 1\r\n/);
    assert.doesNotMatch(draft, /^(?:To|Cc|Bcc|From):|fictional-credential|separate test passphrase/im);
    const bytes = Buffer.from(draft.split("base64\r\n\r\n")[1].split("\r\n--")[0], "base64");
    assert.ok(!bytes.includes("fictional-credential"));
    const reader = new ZipReader(new BlobReader(new Blob([bytes])), { useWebWorkers: false });
    try {
      const entries = await reader.getEntries();
      assert.equal(entries.length, 1);
      const entry = entries[0];
      assert.equal(entry.filename, owner ? "AMS-owner-recovery.json" : "AMS-recovery.json");
      assert.ok(entry.encrypted);
      assert.ok(!entry.zipCrypto);
      await assert.rejects(entry.getData(new TextWriter()));
      assert.equal(await entry.getData(new TextWriter(), { password }), data);
    } finally { await reader.close(); }
  }
});
