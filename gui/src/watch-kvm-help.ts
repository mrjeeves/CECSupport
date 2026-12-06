import { store } from "./store.svelte";

// Firmware exposes pending support requests by HTTP. Requests live for two
// minutes, so one read a minute keeps an open approval card current.
const HELP_REFRESH_MS = 60_000;

export function watchKvmHelp(row: HTMLElement, node: string | undefined) {
  const page = row.ownerDocument;
  let inView = false;
  let lastRead = -Infinity;
  let timer: ReturnType<typeof setTimeout> | undefined;

  function schedule() {
    clearTimeout(timer);
    if (!node || !inView || page.hidden) return;
    const now = performance.now();
    // A manual refresh or approval response may already have updated the card.
    const lastStatus = store.helpFor(node)?.observedAt ?? -Infinity;
    const wait = Math.max(lastRead, lastStatus) + HELP_REFRESH_MS - now;
    if (wait > 0) {
      timer = setTimeout(schedule, wait);
      return;
    }
    lastRead = now;
    void store.loadKvmHelp(node);
    timer = setTimeout(schedule, HELP_REFRESH_MS);
  }

  const observer = new IntersectionObserver((entries) => {
    inView = entries[entries.length - 1].isIntersecting;
    schedule();
  });
  observer.observe(row);
  page.addEventListener("visibilitychange", schedule);
  return {
    update(next: string | undefined) {
      if (node === next) return;
      node = next;
      lastRead = -Infinity;
      schedule();
    },
    destroy() {
      node = undefined;
      observer.disconnect();
      page.removeEventListener("visibilitychange", schedule);
      clearTimeout(timer);
    },
  };
}
