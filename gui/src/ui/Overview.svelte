<script lang="ts">
  import { store } from "../store.svelte";
  import { isTauri, openAllmystuffWorks } from "../tauri";
  import type { PerformanceMonitor } from "../ams/upstream/performance-monitor.svelte";
  import ToolboxCard from "../ams/upstream/ui/LocalToolboxCard.svelte";
  import PerformanceCard from "../ams/PerformanceCard.svelte";
  import AccessList from "./AccessList.svelte";
  import KvmClaimCard from "./KvmClaimCard.svelte";
  import SpecSheet from "./SpecSheet.svelte";
  import StartScreen from "./StartScreen.svelte";

  let { performance, openPerformance }: { performance: PerformanceMonitor; openPerformance: () => void } = $props();
</script>

<div class="overview">
  <div class="columns" class:paired={isTauri() && !store.activeChatPeer}>
    <div class="support">
      <StartScreen />
      <div class="permissions">
        <AccessList />
        <KvmClaimCard />
      </div>
    </div>
    <div class="computer">
      <div class="tools">
        <div class="toolbox"><ToolboxCard /></div>
        {#if isTauri()}<PerformanceCard monitor={performance} open={openPerformance} />{/if}
      </div>
      <SpecSheet reading={performance.history.at(-1)} />
    </div>
  </div>
  <footer>
    {#if isTauri()}
      <button onclick={() => store.openSettings("security")}>Security &amp; PINs</button>
      <span aria-hidden="true">·</span>
    {/if}
    <button onclick={() => openAllmystuffWorks()}>Powered by <strong>AllMyStuff</strong> <span aria-hidden="true">↗</span></button>
  </footer>
</div>

<style>
  .overview {
    --space: clamp(0.75rem, 1.5vw, 1rem);
    --spotlight-height: 16rem;
    --r-lg: 16px;
    --r-md: 10px;
    width: min(100%, 72rem);
    margin-inline: auto;
    container: overview / inline-size;
  }
  .columns {
    display: grid;
    grid-template-columns: minmax(0, 1.12fr) minmax(0, 1fr);
    gap: var(--space);
  }
  .support, .computer, .tools, .permissions {
    display: flex;
    flex-direction: column;
    gap: var(--space);
    min-width: 0;
  }
  /* Align the number and tools when side by side. A long chat should
     never stretch the charts or push hardware details off screen. */
  @container overview (width > 42rem) {
    .paired .support, .paired .computer {
      display: grid;
      grid-row: span 2;
      grid-template-rows: subgrid;
      grid-template-columns: minmax(0, 1fr);
    }
  }
  /* Keep AMS in charge of status, alerts and launch. Fit its button beside the
     check summary rather than spending a second row on the same title. */
  .toolbox :global(.toolbox-card) {
    position: relative;
    grid-template-columns: minmax(0, 1fr) auto;
    align-items: center;
    padding: 0.82rem 1rem;
    gap: 0.6rem;
    border-color: color-mix(in oklab, var(--violet) 25%, var(--line));
    background: radial-gradient(ellipse at left bottom, var(--violet-soft), transparent 82%), var(--surface);
  }
  .toolbox :global(.toolbox-icon) {
    color: #c9b5ff;
    background: var(--violet-soft);
    border-color: color-mix(in oklab, var(--violet) 40%, var(--line));
  }
  .toolbox :global(.toolbox-launch) {
    min-height: 2.25rem;
    padding: 0.45rem 0.66rem;
    gap: 0;
  }
  .toolbox :global(.toolbox-launch)::after {
    content: "";
    position: absolute;
    inset: 0;
    border-radius: var(--r-lg);
  }
  .toolbox :global(.toolbox-launch:active) { transform: none; }
  .toolbox :global(.toolbox-card:hover) { border-color: var(--accent); }
  /* Keep the alert visible without running a permanent animation in the
     overview or repainting the visually hidden launch label. */
  .toolbox :global(.attention-dot)::after { animation-iteration-count: 1; }
  .toolbox :global(.toolbox-label) {
    animation: none;
    position: absolute;
    width: 1px;
    height: 1px;
    overflow: hidden;
    clip-path: inset(50%);
  }
  .toolbox :global(.toolbox-arrow) { margin: 0; font-size: 1.15rem; line-height: 1; }
  .toolbox :global(.toolbox-launch:has(.alerting)) { color: var(--warn); }
  .toolbox :global(.card-copy) {
    display: flex;
    align-items: baseline;
    flex-wrap: wrap;
    column-gap: 0.7rem;
  }
  .toolbox :global(.card-copy h2) { font-size: 1rem; line-height: 1.3; }
  .toolbox :global(.card-copy time) { margin: 0; }
  .toolbox :global(.card-copy p) { order: 1; flex-basis: 100%; }
  footer { margin-top: 0.55rem; text-align: center; }
  footer button {
    background: transparent;
    color: var(--ink-soft);
    border: 0;
    padding: 0.18rem 0.25rem;
    font-size: 0.76rem;
  }
  footer button:hover { color: var(--accent-ink); }
  footer span { margin-left: 0.24rem; color: var(--accent-ink); }
  @container overview (max-width: 42rem) {
    .columns { grid-template-columns: minmax(0, 1fr); }
    .columns { --spotlight-height: 0px; }
  }
</style>
