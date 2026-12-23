import type { Monitor, PhysicalSize } from "@tauri-apps/api/window";

type Geometry = {
  inner: Pick<PhysicalSize, "height">;
  outer: Pick<PhysicalSize, "height">;
  area: Monitor["workArea"];
  top: number | undefined;
};

// DOM measurements are CSS pixels. All native positions, including those on
// screens above the primary display, are already in the same physical space.
export function fittedHeight(cssHeight: number, pixelRatio: number, { inner, outer, area, top }: Geometry) {
  const frame = Math.max(0, outer.height - inner.height);
  // Some compositors don't expose window positions. In that case use the
  // work area's height and let the compositor handle placement.
  const offset = Math.max(0, (top ?? area.position.y) - area.position.y);
  const available = area.size.height - offset - frame;
  return Math.max(1, Math.min(Math.ceil(cssHeight * pixelRatio), available));
}

export function fitMainWindow(viewport: HTMLElement, flow: HTMLElement) {
  const api = import("@tauri-apps/api/window");
  let timer: ReturnType<typeof setTimeout> | undefined;
  let revision = 0;
  let disposed = false;
  let stopMoving: (() => void) | undefined;

  async function fit(expected: number) {
    const { getCurrentWindow, currentMonitor, PhysicalSize } = await api;
    const win = getCurrentWindow();
    const [maximized, minimized, fullscreen, monitor, position, inner, outer] = await Promise.all([
      win.isMaximized(), win.isMinimized(), win.isFullscreen(), currentMonitor(),
      win.outerPosition().catch(() => undefined), win.innerSize(), win.outerSize(),
    ]);
    if (document.documentElement.dataset.workspace === "grouped") return;
    if (disposed || revision !== expected || !monitor || maximized || minimized || fullscreen ||
        document.fullscreenElement || !inner.width || !inner.height) return;

    // The viewport starts under the actual header. The padded flow's height
    // is independent of both the current scroll offset and any spare space.
    const footer = viewport.parentElement?.querySelector(".workspace-footer");
    const cssHeight = viewport.getBoundingClientRect().top + flow.getBoundingClientRect().height
      + (footer?.getBoundingClientRect().height ?? 0);
    const height = fittedHeight(cssHeight, window.devicePixelRatio, {
      inner, outer, top: position?.y, area: monitor.workArea,
    });
    if (height !== inner.height) await win.setSize(new PhysicalSize(inner.width, height));
  }

  function schedule() {
    if (disposed) return;
    const expected = ++revision;
    clearTimeout(timer);
    timer = setTimeout(() => void fit(expected).catch(error => console.warn("Fit main window:", error)), 100);
  }

  const observer = new ResizeObserver(schedule);
  observer.observe(flow, { box: "border-box" });
  observer.observe(viewport);
  window.addEventListener("resize", schedule);
  void api.then(({ getCurrentWindow }) => getCurrentWindow().onMoved(schedule)).then(stop => {
    if (disposed) stop();
    else stopMoving = stop;
  }).catch(error => console.warn("Watch main window position:", error));

  return () => {
    disposed = true;
    clearTimeout(timer);
    observer.disconnect();
    window.removeEventListener("resize", schedule);
    stopMoving?.();
  };
}
