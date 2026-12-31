import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import { runInNewContext } from "node:vm";
import ts from "typescript";

const source = readFileSync(new URL("../src/workspace.ts", import.meta.url), "utf8");
const code = ts.transpileModule(source, {
  compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
}).outputText;
const tick = () => new Promise(resolve => setImmediate(resolve));

function fixture() {
  const root = {
    dataset: {},
    style: {
      setProperty(key, value) { this[key] = value; },
      removeProperty(key) { delete this[key]; },
    },
    getBoundingClientRect() { state.layouts++; },
  };
  const state = { root, layouts: 0, calls: [], stopped: 0 };
  const api = {
    async listen(topic, handler) {
      assert.equal(topic, "cec-layout");
      state.emit = payload => handler({ payload });
      return () => state.stopped++;
    },
    async invoke(name) {
      if (name === "workspace_mode") return new Promise(resolve => { state.reply = resolve; });
      state.calls.push(name);
    },
  };
  const exports = {};
  runInNewContext(code, {
    exports, console, require: () => api, window: { devicePixelRatio: 1.5 },
    document: { documentElement: root, fonts: { ready: Promise.resolve() } },
  });
  state.start = exports.connectWorkspace;
  return state;
}

test("a fresh layout wins over the initial read and readiness waits for the first safe frame", async () => {
  const f = fixture();
  let unlock;
  const stop = f.start(new Promise(resolve => { unlock = resolve; }));
  await tick();
  f.emit(["grouped", 60, true, 57]);
  f.reply(["standalone", 72]);
  await tick();
  assert.equal(f.root.dataset.workspace, "grouped");
  assert.equal(f.root.style["--cds-native-height"], "40px");
  assert.equal(f.root.dataset.placement, "sidebar");
  assert.equal(f.root.style["--cds-footer-height"], "38px");
  f.emit(["grouped", 30, false, 57]);
  assert.equal(f.root.dataset.placement, "tabs");
  assert.equal(f.root.style["--cds-native-height"], "20px");
  assert.deepEqual(f.calls, []);
  unlock();
  await tick();
  f.emit(["standalone", 72, false, 57]);
  await tick();
  assert.equal(f.root.style["--cds-native-height"], "48px");
  assert.deepEqual(f.calls, ["workspace_ready"]);
  assert.equal(f.layouts, 1);
  stop();
  assert.equal(f.stopped, 1);
  assert.equal(f.root.dataset.workspace, undefined);
  assert.equal(f.root.dataset.placement, undefined);
  assert.equal(f.root.style["--cds-footer-height"], undefined);
  assert.equal(f.root.style["--cds-native-height"], undefined);
});

test("missing workspace and unmount before readiness never announce a replacement", async () => {
  for (const mode of [["none", 0], ["grouped", 72]]) {
    const f = fixture();
    let unlock;
    const stop = f.start(new Promise(resolve => { unlock = resolve; }));
    await tick();
    f.reply(mode);
    await tick();
    if (mode[0] === "grouped") stop();
    unlock();
    await tick();
    if (mode[0] === "none") stop();
    assert.deepEqual(f.calls, []);
    assert.equal(f.stopped, 1);
  }
});

test("Support hosts the pinned Applications drawer without handing off to a peer", () => {
  const read = path => readFileSync(new URL("../src-tauri/" + path, import.meta.url), "utf8");
  const rev = read("Cargo.toml").match(/^cec-dock-sdk = .*rev = "([a-f0-9]{40})"/m)?.[1];
  assert.ok(rev && read("Cargo.lock").includes("rev=" + rev + "#" + rev));
  const dock = read("src/dock.rs");
  assert.match(dock, /CecMarketplaceAttach\(root\.0\)/);
  assert.doesNotMatch(dock, /DrawerSearch|CecDockBindOffer/);
});
