<script lang="ts">
  import { store } from "../store.svelte";
  import { performancePreferences } from "./upstream/performance-settings.svelte";
  import type { PerformanceMonitor } from "./upstream/performance-monitor.svelte";
  import PerformanceWorkspace from "./upstream/ui/PerformanceWorkspace.svelte";

  let { monitor }: { monitor: PerformanceMonitor } = $props();
</script>

<section class="performance-view" aria-label="Performance"
  style:--ui-font-unit={performancePreferences.fontUnit("featureFontScale")}>
  <h1>Performance</h1>
  <PerformanceWorkspace {monitor} onSelect={() => store.openSettings()} />
</section>

<style>
  .performance-view { padding: 0 0.4rem 1rem; }
  h1 { margin: 0 0 0.7rem; font-size: 1.38rem; }
</style>
