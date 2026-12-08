<script lang="ts">
  import type { PerformanceMonitor } from "./upstream/performance-monitor.svelte";
  import PerformancePreview from "./upstream/ui/PerformancePreview.svelte";

  let { monitor, open }: { monitor: PerformanceMonitor; open: () => void } = $props();
</script>

<button class="card performance-card" class:live={monitor.history.length > 0}
  aria-label="Open Performance popout" onclick={open}>
  <span class="plot">
    <PerformancePreview history={monitor.history} temperatures={monitor.temperatures} />
  </span>
  <span class="caption"><strong>Performance</strong><span aria-hidden="true">↗</span></span>
</button>

<style>
  .performance-card {
    display: grid;
    width: 100%;
    min-width: 0;
    padding: 0;
    overflow: hidden;
    text-align: left;
    color: var(--ink);
  }
  .performance-card:hover, .performance-card:focus-visible { border-color: var(--accent); }
  .plot { height: 5.5rem; background: var(--bg); border-bottom: 1px solid var(--line); }
  .live .plot {
    background: linear-gradient(140deg, color-mix(in oklab, var(--ok) 10%, var(--surface)), var(--bg) 72%);
  }
  .caption { display: flex; justify-content: space-between; padding: 0.64rem 0.82rem; }
  .caption > span { color: var(--accent-ink); }
</style>
