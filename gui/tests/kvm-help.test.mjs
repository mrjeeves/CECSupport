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
    cacheDir: "node_modules/.vite-tests/kvm-help",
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

test("the claim card offers a local link only for an owned KVM without an assigned host", async (t) => {
  const { default: Card } = await server.ssrLoadModule("/src/ui/KvmClaimCard.svelte");
  const { render } = await server.ssrLoadModule("svelte/server");
  const me = "local-PC001";
  const kvm = { node: "test-kvm", owner: me, features: ["kvm"], kvm: {} };
  const host = { node: "studio-PC002", label: "Studio PC", hostname: "FRANK2" };
  const card = (binding, peers = [host]) => {
    store.snapshot = { ready: true, me, peers: [{ ...kvm, kvm: binding }, ...peers] };
    return render(Card).body;
  };
  const initial = store.snapshot;
  t.after(() => { store.snapshot = initial; });

  const invoke = window.__TAURI_INTERNALS__.invoke = t.mock.fn();
  assert.match(card({}), /Is this KVM plugged into/);
  const elsewhere = card({ attached_to: "studio" });
  assert.match(elsewhere, /Linked to Studio PC/);
  assert.doesNotMatch(elsewhere, /Is this KVM plugged into|It(?:'|&#39;)s on this computer/);
  // A click queued before the new binding arrived must also leave it intact.
  await store.attachKvmHere(kvm.node);
  assert.equal(invoke.mock.callCount(), 0);
  const unknown = card(undefined);
  assert.match(unknown, /Computer assignment unavailable/);
  assert.doesNotMatch(unknown, /Is this KVM plugged into|It(?:'|&#39;)s on this computer/);
  await store.attachKvmHere(kvm.node);
  assert.equal(invoke.mock.callCount(), 0);
  assert.match(card({ attached_to: "studio" }, [{ ...host, label: "" }]), /Linked to FRANK2/);
  assert.match(card({ attached_to: "studio" }, []), /Linked to another computer/);
  assert.match(card({ attached_to: "local" }), /Linked to this computer/);
  assert.match(card({}), /Is this KVM plugged into/);
  store.dismissAttachPrompt(kvm.node);
  const dismissed = card({});
  assert.doesNotMatch(dismissed, /Is this KVM plugged into/);
  assert.match(dismissed, /It(?:'|&#39;)s on this computer/);
  assert.doesNotMatch(card({ attached_to: "studio" }), /It(?:'|&#39;)s on this computer/);
  store.snapshot = { ready: true, me, peers: [{ ...kvm, owner: null, claimable: true }] };
  assert.match(render(Card).body, /Claim this KVM/);
  assert.doesNotMatch(render(Card).body, /Is this KVM plugged into/);
});

test("only a USB-confirmed move offers reassignment, and the node rechecks on click", async (t) => {
  const { default: Card } = await server.ssrLoadModule("/src/ui/KvmClaimCard.svelte");
  const { render } = await server.ssrLoadModule("svelte/server");
  const initial = { snapshot: store.snapshot, reachable: store.reachable, usbMatches: store.usbMatches };
  t.after(() => Object.assign(store, initial));
  const oldHost = { node: "oldpc-ABCDE", label: "Old PC" };
  const kvm = {
    node: "movekvm-ABCDE",
    owner: "amshost-ABCDE",
    features: ["kvm"],
    kvm: { attached_to: oldHost.node, usb_id: "b31e0f18f6d822bfafdedc063bdf0e5a73f6c47d2f3419965f1dea342a173fe2" },
  };
  let matches = [];
  let failCheck = true;
  const invoke = window.__TAURI_INTERNALS__.invoke = t.mock.fn(async (cmd, args) => {
    switch (cmd) {
      case "session_snapshot": return { ready: true, me: "newpc-ABCDE", peers: [kvm, oldHost] };
      case "mesh_networks": return null;
      case "kvm_usb_reassignments": return matches;
      case "kvm_usb_reassign_here":
        assert.deepEqual(args, { node: kvm.node, previousHost: oldHost.node });
        if (failCheck) throw new Error("The KVM was unplugged");
        return null;
      default: throw new Error(cmd);
    }
  });
  const card = () => render(Card).body;
  await store.refreshKvms();
  assert.doesNotMatch(card(), /Move it here/);

  matches = [{ node: "different-kvm", previous_host: oldHost.node }];
  await store.refreshKvms();
  assert.doesNotMatch(card(), /Move it here/);
  matches = [{ node: kvm.node, previous_host: "different-host" }];
  await store.refreshKvms();
  assert.doesNotMatch(card(), /Move it here/);

  matches = [{ node: kvm.node, previous_host: oldHost.node }];
  await store.refreshKvms();
  assert.match(card(), /Linked to Old PC.*plugged into/);
  assert.match(card(), /Move it here/);
  assert.doesNotMatch(card(), /Claim this KVM|Unclaim/);
  await store.attachKvmHere(kvm.node);
  assert.equal(invoke.mock.calls.filter(({ arguments: [cmd] }) => cmd === "kvm_attach").length, 0);
  assert.equal(invoke.mock.calls.filter(({ arguments: [cmd] }) => cmd === "kvm_usb_reassign_here").length, 1);

  failCheck = false;
  matches = [];
  await store.refreshKvms();
  assert.doesNotMatch(card(), /Move it here/);
  await store.attachKvmHere(kvm.node);
  assert.equal(invoke.mock.calls.filter(({ arguments: [cmd] }) => cmd === "kvm_usb_reassign_here").length, 1);
});

test("multiple KVM rows expose support numbers and open details only for waiting requests", async (t) => {
  const { default: Card } = await server.ssrLoadModule("/src/ui/KvmClaimCard.svelte");
  const { render } = await server.ssrLoadModule("svelte/server");
  const initial = { snapshot: store.snapshot, kvmHelp: store.kvmHelp };
  t.after(() => Object.assign(store, initial));
  const owned = { owner: "me", features: ["kvm"], kvm: {}, sites: [{ id: "web", port: 80, scheme: "http" }] };
  const studio = { node: "studio", label: "Studio KVM", ...owned };
  const office = { node: "office", label: "Office KVM", ...owned };
  store.snapshot = { ready: true, me: "me", peers: [studio, office] };
  const idle = { enabled: true, grantSeconds: 3600, authorised: false, approvalRemainingSeconds: 0, observedAt: performance.now() };
  store.kvmHelp = {
    studio: { ...idle, supportId: "123456789", authorised: true },
    office: { ...idle, supportId: "987654321", approvalRemainingSeconds: 90 },
  };
  const card = () => render(Card).body;
  const overview = card();
  assert.equal(overview.match(/aria-expanded="false"/g)?.length, 2);
  assert.match(overview, /123 456 789/);
  assert.match(overview, /987 654 321/);
  assert.match(overview, /Approve next/);
  assert.match(overview, /Refresh window/);
  assert.doesNotMatch(overview, /Is this KVM plugged into/);

  const request = { technician: "tech", sessionId: "first", agentName: "Ann", verificationCode: "654321" };
  store.kvmHelp.office.pending = [request];
  const waiting = card();
  assert.equal(waiting.match(/aria-expanded="true"/g)?.length, 1);
  assert.match(waiting, /Approve Ann for 1 hour on Office KVM/);
  assert.match(waiting, /654321/);
  assert.match(waiting, /Decline/);
  store.kvmHelp.office.pending.push({ ...request, sessionId: "second", agentName: "Lee" });
  assert.equal(card().match(/Approve for 1 hour/g)?.length, 2);
  store.kvmHelp.office.pending = [];
  assert.equal(card().match(/aria-expanded="false"/g)?.length, 2);
  store.snapshot.peers = [office];
  assert.match(card(), /Is this KVM plugged into/);
  assert.doesNotMatch(card(), /aria-expanded=/);
});

test("a protected claim subscribes before dispatch and stops if Security cannot start", async (t) => {
  const before = {fleetProtected:store.fleetProtected, kvmChangeError:store.kvmChangeError};
  t.after(() => Object.assign(store, before));
  store.fleetProtected = true;
  const order = [];
  window.__TAURI_INTERNALS__.invoke = async (command, args) => {
    order.push([command,args]);
    throw Error("Security is unavailable");
  };
  await store.claimKvm("kvm");
  assert.deepEqual(order,[["open_security", {forApproval:true}]]);
  assert.match(store.kvmChangeError,/Security is unavailable/);
  assert.equal(store.kvmChange,null);
});

test("protected KVM changes wait for AMS without blocking technician consent or retrying", async (t) => {
  const { default: Card } = await server.ssrLoadModule("/src/ui/KvmClaimCard.svelte");
  const { render } = await server.ssrLoadModule("svelte/server");
  const initial = { snapshot: store.snapshot, attachAsked: store.attachAsked, kvmChangeError: store.kvmChangeError };
  t.after(() => Object.assign(store, initial));
  const node = "studio-ABCDE";
  const peer = { node, label: "Studio KVM", features: ["kvm"], kvm: {}, owner: "me" };
  store.snapshot = { ready: true, me: "me", peers: [peer] };
  store.attachAsked = { studio: true };
  const notify = t.mock.method(store, "notify", () => {});
  const refresh = t.mock.method(store, "refreshKvmsSoon", async () => {});
  let resolve, reject;
  const calls = [];
  window.__TAURI_INTERNALS__.invoke = (cmd, args) => {
    calls.push([cmd, args]);
    return new Promise((ok, fail) => { resolve = ok; reject = fail; });
  };
  const tick = () => new Promise(done => setImmediate(done));
  const review = store.unclaimKvm(node);
  await tick();
  assert.equal(store.busy, false);
  await store.claimKvm("other");
  await store.unclaimKvm(node);
  assert.deepEqual(calls, [["fleet_kick", { device: node }]]);
  store.noteFleetApproval({ target: "other", action: "remove", mode: "manager" });
  store.noteFleetApproval({ target: "studio", action: "admit", mode: "approval" });
  assert.equal(store.kvmChange.waiting, false);
  store.noteFleetApproval({ target: "studio", action: "remove", mode: "manager" });
  const pending = render(Card).body;
  assert.match(pending, /Unclaiming Studio KVM/);
  assert.match(pending, /Manager PIN/);
  assert.doesNotMatch(pending, /<input/);
  assert.equal(notify.mock.callCount(), 0);
  reject("Owner approval cancelled.");
  await review;
  assert.equal(store.kvmChange, null);
  assert.equal(store.attachAsked.studio, true);
  assert.equal(refresh.mock.callCount(), 0);
  assert.match(render(Card).body, /Owner approval cancelled/);

  const retry = store.unclaimKvm(node);
  await tick();
  assert.equal(store.kvmChangeError, null);
  store.noteFleetApproval({ target: "studio", action: "remove", mode: "code" });
  assert.match(render(Card).body, /six-digit Fleet Authenticator/);
  resolve(null);
  await retry;
  assert.equal(store.attachAsked.studio, undefined);
  assert.equal(refresh.mock.callCount(), 1);
  assert.equal(store.kvmChange, null);

  store.snapshot.peers = [{ ...peer, owner: null, claimable: true }];
  const claim = store.claimKvm(node);
  await tick();
  store.noteFleetApproval({ target: "studio", action: "admit", mode: "approval" });
  assert.match(render(Card).body, /enrolled owner/);
  assert.deepEqual(calls[2], ["claim_node", { node }]);
  reject("Owner approval timed out. Open AMS and try again.");
  await claim;
  assert.match(render(Card).body, /approval timed out/);
  assert.equal(refresh.mock.callCount(), 1);
  assert.equal(notify.mock.callCount(), 1);
  assert.equal(calls.length, 3);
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
  assert.ok(store.cecKvms.every((kvm) => kvm.online));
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
