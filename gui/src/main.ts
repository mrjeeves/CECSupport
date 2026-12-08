import { mount } from "svelte";
import App from "./ui/App.svelte";
import LegacyToolboxWindow from "./ui/ToolboxWindow.svelte";
import ToolboxHost from "./ams/ToolboxHost.svelte";
import PerformancePopoutHost from "./ams/PerformancePopoutHost.svelte";
import "./app.css";

// Surface uncaught errors *in the window itself*. A blank webview otherwise
// gives a nervous customer no clue why it failed to paint; this renders the
// error into a fixed overlay so it can be read off the screen (and relayed to
// their technician), instead of a silent blank.
function showFatal(label: string, err: unknown): void {
  const detail =
    err instanceof Error ? `${err.name}: ${err.message}\n\n${err.stack ?? ""}` : String(err);
  let el = document.getElementById("fatal-overlay");
  if (!el) {
    el = document.createElement("pre");
    el.id = "fatal-overlay";
    el.style.cssText =
      "position:fixed;inset:0;z-index:2147483647;margin:0;padding:16px;" +
      "background:#1a0000;color:#ff9a9a;font:12px/1.5 ui-monospace,monospace;" +
      "white-space:pre-wrap;overflow:auto;";
    (document.body ?? document.documentElement).appendChild(el);
  }
  el.textContent = `${label}\n\n${detail}`;
}

window.addEventListener("error", (e) => showFatal("Uncaught error", e.error ?? e.message));
window.addEventListener("unhandledrejection", (e) =>
  showFatal("Unhandled promise rejection", e.reason),
);

let app: ReturnType<typeof mount> | undefined;
try {
  const surface = new URLSearchParams(window.location.search);
  const Root = surface.has("ams-toolbox") ? ToolboxHost
    : surface.has("toolbox") ? LegacyToolboxWindow
    : surface.has("performance") ? PerformancePopoutHost
    : App;
  app = mount(Root, { target: document.getElementById("app")! });
} catch (e) {
  showFatal("App mount failed", e);
  throw e;
}

export default app;
