<script lang="ts">
  import { store } from "../store.svelte";
  import { app } from "./workspace.svelte";
  import { performancePreferences } from "./upstream/performance-settings.svelte";
  import type { PerformanceMonitor } from "./upstream/performance-monitor.svelte";
  import PerformanceWorkspace from "./upstream/ui/PerformanceWorkspace.svelte";
  import PerformanceSection from "./upstream/ui/settings/PerformanceSection.svelte";
  import FontSizeSlider from "./upstream/ui/settings/FontSizeSlider.svelte";

  let { monitor }: { monitor: PerformanceMonitor } = $props();
</script>

<section class="performance-view" aria-label="Performance"
  style:--ui-font-unit={performancePreferences.fontUnit("featureFontScale")}>
  {#if store.view === "performance-settings"}
    <nav aria-label="Performance settings">
      <button class="btn small" onclick={() => { store.view = "performance"; }}>← Performance</button>
      {#if app.settingsTab === "font_size"}
        <button class="btn small" onclick={() => { app.settingsTab = "performance"; }}>Sampling and appearance</button>
      {/if}
    </nav>
    {#if app.settingsTab === "font_size"}
      <FontSizeSlider label="Performance screen font size" setting="featureFontScale" />
    {:else}
      <PerformanceSection />
    {/if}
  {:else}
    <h1>Performance</h1>
    <PerformanceWorkspace {monitor} onSelect={() => { store.view = "settings"; }} />
  {/if}
</section>

<style>
  .performance-view { padding: 0 0.4rem 1rem; }
  h1 { margin: 0 0 0.7rem; font-size: 1.38rem; }
  nav { display: flex; flex-wrap: wrap; gap: 0.4rem; margin-bottom: 0.8rem; }
</style>
