import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";

const sdk = process.env.CEC_SDK_URL ? new URL(process.env.CEC_SDK_URL) : new URL("../../../cec-dock-sdk/", import.meta.url);
const bundled = new URL("../src-tauri/dock/", import.meta.url);
const source = (base, name) => readFileSync(new URL(name, base), "utf8").replaceAll("\r\n", "\n");

test("Support ships the workspace drawer and Updater files unchanged", {
  skip: !existsSync(new URL("CECDock.cpp", sdk)) && "standalone checkout",
}, () => {
  for (const name of [
    "CECDock.cpp", "CECMarketplace.h", "CECCatalog.h", "CECProducts.inc", "Connector.cpp",
    "marketplace/feed.cjs", "marketplace/updater.cjs", "marketplace/rgb-updater.cjs",
  ]) {
    assert.equal(source(bundled, name), source(sdk, name), name);
  }
});
