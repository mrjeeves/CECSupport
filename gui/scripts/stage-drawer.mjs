// Bundle the same verified Windows x64 runtime as the other CEC apps.
// No executable, package path or arguments come from the customer UI.
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { createHash } from "node:crypto";
const root = fileURLToPath(new URL("../src-tauri/", import.meta.url));
const dest = path.join(root, "resources/runtime");
const exe = path.join(dest, "node.exe");
const license = path.join(root, "dock/node-v24.18.0-LICENSE.txt");
const digest = data => createHash("sha256").update(data).digest("hex");
const expected = "9a4eb5f1c29c6a2e93852ead46b999e284a6a5ca8bab4d4e241d587d025a52de";
if (digest(fs.readFileSync(license)) !== "148eacf7863ef4329224a29398623077200a27194aa075569faf4a0a85566ca5")
  throw new Error("Invalid Node license");
fs.mkdirSync(dest, { recursive: true });
if (!fs.existsSync(exe) || digest(fs.readFileSync(exe)) !== expected) {
  let binary = fs.readFileSync(process.execPath);
  if (digest(binary) !== expected) {
    const response = await fetch("https://nodejs.org/dist/v24.18.0/win-x64/node.exe", {
      redirect: "error", signal: AbortSignal.timeout(120000),
    });
    if (!response.ok) throw new Error("Missing pinned Windows Node runtime");
    binary = Buffer.from(await response.arrayBuffer());
  }
  if (digest(binary) !== expected) throw new Error("Invalid Windows runtime");
  fs.writeFileSync(exe, binary);
}
fs.copyFileSync(license, path.join(dest, "LICENSE.txt"));
