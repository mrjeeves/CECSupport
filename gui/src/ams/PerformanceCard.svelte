<script lang="ts">
  import type { PerformanceMonitor } from "./upstream/performance-monitor.svelte";
  import PerformancePreview from "./upstream/ui/PerformancePreview.svelte";

  let { monitor, open }: { monitor: PerformanceMonitor; open: () => void } = $props();
  const system = $derived(monitor.scope === "system");
  const description = $derived(system ? "Usage across the whole computer"
    : "Combined usage of Critical Support, AllMyStuff and MyOwnMesh, including their webviews and services. Expand the popout to see Processes.");
</script>

<button class="card performance-card" class:live={monitor.history.length > 0}
  aria-label={`Open Performance popout. ${description}`} title={description} onclick={open}>
  <span class="caption">
    <span class="icon" aria-hidden="true">
      <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
        <path d="M2 12h5l3-7 4 14 3-7h5"/>
      </svg>
    </span>
    <strong>Performance</strong>
    <span class="scope">{system ? "System" : "Combined"}</span>
    <span class="arrow" aria-hidden="true">↗</span>
  </span>
  <span class="plot">
    <PerformancePreview history={monitor.history} temperatures={monitor.temperatures} scope={monitor.scope} />
  </span>
</button>

<style>
  .performance-card {
    flex: 1;
    display: grid;
    grid-template-rows: auto 1fr;
    width: 100%;
    min-width: 0;
    gap: 0.55rem;
    padding: 0.7rem 0.9rem 0.8rem;
    overflow: hidden;
    text-align: left;
    color: var(--ink);
    border-color: color-mix(in oklab, #69c3fb 22%, var(--line));
    background: radial-gradient(ellipse at top right, color-mix(in oklab, #69c3fb 12%, transparent), transparent 72%), var(--surface);
  }
  .performance-card:hover, .performance-card:focus-visible { border-color: var(--accent); }
  .performance-card:focus-visible { outline: 2px solid var(--accent-ink); outline-offset: 2px; }
  .plot { min-height: 5.4rem; min-width: 0; }
  .plot :global(.performance-preview) {
    --performance-font-unit: 1.2rem;
    padding: 0;
    gap: 0.35rem;
  }
  .plot :global(.mini) { border-radius: 0.42rem; }
  .live .icon { color: #8dd7ff; }
  .caption { display: flex; align-items: center; gap: 0.54rem; font-size: 1rem; }
  .scope { color: var(--ink-soft); font-size: 0.76rem; }
  .icon {
    display: grid;
    place-items: center;
    width: 1.72rem;
    height: 1.72rem;
    border: 1px solid color-mix(in oklab, #69c3fb 32%, var(--line));
    border-radius: var(--r-sm);
    color: #adddff;
    background: color-mix(in oklab, #69c3fb 10%, var(--surface));
  }
  .icon svg { width: 0.95rem; height: 0.95rem; }
  .arrow { margin-left: auto; color: var(--ink-soft); }
</style>
