<script lang="ts">
  import { onMount, onDestroy, untrack } from "svelte";
  import { store } from "../store.svelte";
  import { isTauri } from "../tauri";
  import { connectWorkspace } from "../workspace";
  import { fitMainWindow } from "../main-window-fit";
  import Overview from "./Overview.svelte";
  import ApproveModal from "./ApproveModal.svelte";
  import ConfirmDialog from "./ConfirmDialog.svelte";
  import SettingsPanel from "./SettingsPanel.svelte";
  import PerformanceView from "../ams/PerformanceView.svelte";
  import { frame } from "../ams/upstream/window-frame.svelte";
  import WindowControls from "../ams/upstream/ui/WindowControls.svelte";
  import { connectPerformanceSettings } from "../ams/upstream/performance-settings.svelte";
  import { performancePercent, performanceTrendValue } from "../ams/upstream/performance";
  import { humanBytes } from "../ams/upstream/types";
  import { usePerformanceMonitor } from "../ams/upstream/performance-monitor.svelte";
  import { monitorToolbox } from "../ams/upstream/toolbox-alerts.svelte";
  import { onPerformanceDestination, openPerformanceWindow, toolboxHealth } from "../ams/bridge";
  import cecLogo from "../assets/cec-logo.png";

  let contentEl = $state<HTMLElement | null>(null);
  let flowEl = $state<HTMLElement | null>(null);
  let refreshing = $state(false);
  const performance = usePerformanceMonitor(true, () => store.view === "performance");
  // Schedule once in the main window, independently of Overview navigation.
  monitorToolbox(true);
  const latestPerformance = $derived(performance.history.at(-1));
  const cpu = $derived(performanceTrendValue(latestPerformance, "cpu", performance.scope));
  const memory = $derived(performanceTrendValue(latestPerformance, "memory", performance.scope));
  const scope = $derived(performance.scope === "system" ? "System" : "Combined");
  const connected = $derived(store.liveSessions.some(({ state }) => state === "active"));
  const supportStatus = $derived(store.demo ? "Preview"
    : connected ? "Technician connected"
    : store.liveSessions.length ? "Connecting to technician"
    : store.online ? "Ready for support" : "Connecting…");

  $effect(() => {
    if (latestPerformance) untrack(() => void store.refreshHardwareResources());
  });

  // On short windows a conversation can start while the customer is
  // looking at hardware or a saved approval near the bottom of the page.
  $effect(() => {
    if (store.view === "start" && store.activeChatPeer && contentEl) contentEl.scrollTop = 0;
  });

  async function refreshUi() {
    if (refreshing) return;
    refreshing = true;
    try {
      await Promise.allSettled([
        store.refreshKvmsVisibly(),
        store.checkUpdates(),
        store.refreshSpecs(),
        isTauri() ? toolboxHealth("local") : undefined,
      ]);
    } finally {
      refreshing = false;
    }
  }

  function openPerformancePopout() {
    void openPerformanceWindow().catch((error) => store.notify(`Couldn't open Performance: ${String(error)}`));
  }

  function navigateHeader() {
    if (store.view === "start" || store.view === "performance") store.openSettings();
    else store.view = "start";
  }

  onMount(() => {
    void store.init();
    const stopSettings = connectPerformanceSettings(true);
    let active = true;
    let stopDestination: (() => void) | undefined;
    if (isTauri()) {
      void onPerformanceDestination(() => store.openSettings()).then((stop) => {
        if (active) stopDestination = stop;
        else stop();
      }).catch((error) => console.warn("Performance navigation:", error));
    }
    const stopWorkspace = isTauri() ? connectWorkspace() : undefined;
    const stopFit = isTauri() && contentEl && flowEl ? fitMainWindow(contentEl, flowEl) : undefined;
    return () => {
      active = false;
      stopFit?.();
      stopWorkspace?.();
      stopDestination?.();
      stopSettings();
    };
  });
  onDestroy(() => store.destroy());

  // Narrow the current request to a plain variable so it can be passed to the
  // modal as a non-null prop (a getter can't be narrowed by `{#if}`).
  let request = $derived(store.request);
</script>

<div class="shell" class:with-frame={frame.visible}>
  <header class="topbar" class:framed={frame.visible} data-tauri-drag-region={frame.drag}>
    <div class="brand" data-tauri-drag-region={frame.deepDrag}>
      <img class="mark" src={cecLogo} alt="" aria-hidden="true" draggable="false" />
      <h1 class="name">Critical <span class="name-dim">Support</span></h1>
      {#if store.view === "start" && !store.activeChatPeer}
        <span class="status" class:online={!store.demo && store.online} role="status">{supportStatus}</span>
      {/if}
    </div>
    <div class="support" aria-live="polite">
      {#if store.status?.number && (store.view !== "start" || store.activeChatPeer)}
        <span class="support-label">Support #</span>
        <span class="support-num">{store.grouped}</span>
      {/if}
    </div>
    <div class="header-actions" data-tauri-drag-region={frame.drag}>
      <div class="tools" inert={!!request || !!store.confirmDialog || !!store.updateRepair}>
        <button
          class="btn ghost small header-action"
          title="Refresh Toolbox, hardware, and KVMs"
          aria-label="Refresh"
          disabled={refreshing || store.updateBusy}
          onclick={() => void refreshUi()}
        >
          <svg class="ico" class:spin={refreshing} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
            <path d="M21 12a9 9 0 1 1-2.64-6.36" /><path d="M21 3v6h-6" />
          </svg>
          <span>Refresh</span>
        </button>
        <button
          class="btn ghost small header-action"
          aria-label={store.view !== "start" ? "Back" : "Settings"}
          title={store.view !== "start" ? "Back" : "Settings"}
          onclick={navigateHeader}
        >
          {#if store.view !== "start"}
            <svg class="ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
              <line x1="19" y1="12" x2="5" y2="12" /><polyline points="12 19 5 12 12 5" />
            </svg>
            <span>Back</span>
          {:else}
            <svg class="ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
              <circle cx="12" cy="12" r="3" />
              <path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z" />
            </svg>
            <span>Settings</span>
          {/if}
        </button>
      </div>
      {#if frame.controls}
        <div class="caption"><WindowControls /></div>
      {/if}
    </div>
  </header>

  <main class="content" class:home={store.view === "start"} bind:this={contentEl} inert={!!request}>
    <div class="flow" bind:this={flowEl}>
    {#if store.view === "settings"}
      <SettingsPanel />
    {:else if store.view === "performance"}
      <PerformanceView monitor={performance} />
    {:else}
      <Overview {performance} openPerformance={openPerformancePopout} />
    {/if}
    </div>
  </main>

  <footer class="workspace-footer" inert={!!request || !!store.confirmDialog || !!store.updateRepair}>
    <span class="version">{store.version ? "v" + store.version : "Critical Support"}</span>
    <button type="button" onclick={openPerformancePopout}
      title={scope === "System" ? "Whole computer usage" : "Critical Support, AllMyStuff and MyOwnMesh combined"}>
      <span>{scope}</span>
      <span>CPU <b>{performancePercent(cpu)}</b></span>
      <span>RAM <b>{memory === null ? "—" : humanBytes(memory)}</b></span>
      <span aria-label="Open Performance">ⓘ</span>
    </button>
  </footer>

  {#if request}
    <ApproveModal {request} />
  {/if}

  {#if store.updateRepair}
    <div class="update-curtain" role="alert" aria-live="assertive">
      <section class="update-card">
        <div
          class="update-spinner"
          class:done={store.updateRepair.phase === "done"}
          class:failed={store.updateRepair.phase === "failed"}
          aria-hidden="true"
        >
          {store.updateRepair.phase === "done" ? "✓" : store.updateRepair.phase === "failed" ? "!" : ""}
        </div>
        <h2>{store.updateRepair.title}</h2>
        <p>{store.updateRepair.note}</p>
        <div
          class="update-progress"
          role="progressbar"
          aria-label="Update repair progress"
          aria-valuemin="0"
          aria-valuemax="100"
          aria-valuenow={store.updateRepair.progress}
        >
          <span style={`width: ${store.updateRepair.progress}%`}></span>
        </div>
        <div class="update-attempt">
          <span>Attempt {store.updateRepair.attempt} of {store.updateRepair.total}</span>
          <span>{store.updateRepair.progress}%</span>
        </div>
      </section>
    </div>
  {/if}

  <ConfirmDialog />

  {#if store.toast}
    <button class="toast" onclick={() => store.dismissToast()}>{store.toast}</button>
  {/if}
  {#if store.updateNotice}
    <div class="toast update-toast" role="status" aria-live="polite">
      <span>{store.updateNotice.message}</span>
      <span class="update-actions">
        {#each store.updateNotice.actions as action}
          <button
            class:primary={action === "restart"}
            disabled={store.updateBusy}
            onclick={() => void store.runUpdateNoticeAction(action)}
          >
            {action === "apply" ? "Apply" : action === "restart" ? "Restart & update" : "Update details"}
          </button>
        {/each}
        <button class="notice-dismiss" aria-label="Dismiss" onclick={() => store.dismissUpdateNotice()}>x</button>
      </span>
    </div>
  {/if}
</div>

<style>
  .shell {
    height: 100vh;
    display: flex;
    flex-direction: column;
  }

  .header-actions, .tools {
    display: flex;
    align-items: center;
    justify-content: flex-end;
    gap: 0.4rem;
  }
  .header-actions { align-self: stretch; }
  .caption {
    display: flex;
    align-self: stretch;
    border-left: 1px solid var(--line);
    margin-left: 0.35rem;
  }

  /* The Refresh icon turns while a discovery pass runs. Held to a minimum
     duration in the store, because feedback shorter than a blink reads as
     nothing having happened. */
  .spin {
    animation: spin 0.8s linear infinite;
  }
  @keyframes spin {
    to {
      transform: rotate(360deg);
    }
  }
  @media (prefers-reduced-motion: reduce) {
    .spin {
      animation: none;
      opacity: 0.55;
    }
  }

  .topbar {
    flex: 0 0 auto;
    /* Three cells — brand left, Support number dead-centre, the action pair
       right — so the number stays centred regardless of the side widths. */
    display: grid;
    grid-template-columns: 1fr auto 1fr;
    align-items: center;
    gap: 0.6rem;
    padding: 0.7rem 1.1rem;
    border-bottom: 1px solid var(--line);
    background: var(--surface);
  }

  .brand {
    display: flex;
    align-items: center;
    gap: 0.6rem;
    font-weight: 700;
    justify-self: start;
  }

  /* Leave the title bar usable during approvals and update repairs. Only
     the application actions become inert while a dialog is open. */
  .shell.with-frame {
    display: grid;
    position: relative;
    grid-template: auto minmax(0, 1fr) auto / minmax(0, 1fr);
  }
  .with-frame > :global(.scrim), .with-frame > .update-curtain {
    position: absolute;
    grid-area: 2 / 1;
    grid-template: minmax(0, 1fr) / minmax(0, 1fr);
  }
  .framed .tools[inert] { visibility: hidden; }
  .topbar.framed {
    grid-template-columns: minmax(0, 1fr) auto minmax(max-content, 1fr);
    padding: 0 0 0 1rem;
    min-height: 54px;
    user-select: none;
  }
  :global(html.mac-titlebar) .topbar.framed {
    padding-inline: var(--traffic-lights) 1rem;
  }
  .framed .brand { align-self: stretch; min-width: 0; }
  .framed .support-num { user-select: text; }
  .framed .tools { padding-block: 0.45rem; }

  /* Centre cell. */
  .status {
    display: inline-flex;
    gap: 0.43rem;
    align-items: center;
    color: var(--ink-soft);
    font-size: 0.8rem;
    font-weight: 500;
    white-space: nowrap;
    margin-left: 0.5rem;
    padding-left: 1rem;
    border-left: 1px solid var(--line-strong);
  }
  .status::before {
    content: "";
    width: 0.43rem;
    height: 0.43rem;
    border-radius: 50%;
    background: currentColor;
  }
  .status.online { color: var(--ok); }
  .status.online::before { box-shadow: 0 0 0 3px var(--ok-soft); }
  .support {
    display: inline-flex;
    align-items: baseline;
    gap: 0.43rem;
    justify-self: center;
    min-width: 0;
    white-space: nowrap;
  }
  .support-label {
    font-size: 0.78rem;
    font-weight: 600;
    color: var(--ink-soft);
  }
  .support-num {
    font-family: var(--mono);
    font-size: 1.05rem;
    font-weight: 700;
    letter-spacing: 0.04em;
    color: var(--ink);
  }
  .header-action {
    justify-self: end;
  }
  .brand .mark {
    display: block;
    height: 2rem;
    width: auto;
  }
  .brand .name {
    margin: 0;
    white-space: nowrap;
    font-family: var(--font-display);
    font-size: 1.42rem;
    font-weight: 700;
    letter-spacing: 0.01em;
  }
  .brand .name-dim {
    color: var(--dim);
    font-weight: 500;
  }
  .ico {
    flex: none;
    width: 1rem;
    height: 1rem;
  }

  .content {
    flex: 1 1 auto;
    min-height: 0;
    overflow-y: auto;
    /* Wrapping should not change when a fit hides the scrollbar. */
    scrollbar-gutter: stable;
  }
  .content.home {
    background: radial-gradient(ellipse at 30% 0%, var(--violet-soft), transparent 38rem), var(--bg);
  }
  /* Include the view's padding in its measured height, even when scrolled. */
  .flow {
    padding: 1.4rem;
    display: flex;
    flex-direction: column;
    gap: 1.1rem;
    align-items: center;
  }
  .home .flow {
    padding: clamp(0.75rem, 1.65vw, 1.5rem) clamp(0.75rem, 2vw, 1.5rem);
  }
  .update-curtain {
    position: fixed;
    inset: 0;
    z-index: 1000;
    display: grid;
    place-items: center;
    padding: 1.25rem;
    background: oklch(0.08 0.02 285 / 0.82);
    backdrop-filter: blur(10px) saturate(0.75);
  }
  .update-card {
    width: min(31rem, 100%);
    max-height: 100%;
    overflow-y: auto;
    padding: 1.5rem;
    border: 1px solid var(--line-strong);
    border-radius: var(--r-lg);
    background: var(--surface);
    box-shadow: var(--shadow-lg), 0 24px 70px oklch(0 0 0 / 0.48);
    text-align: center;
  }
  .update-card h2 {
    margin: 0.75rem 0 0.35rem;
    font-size: 1.05rem;
  }
  .update-card p {
    min-height: 2.6em;
    margin: 0 0 1rem;
    color: var(--ink-soft);
    font-size: 0.82rem;
    line-height: 1.45;
  }
  .update-spinner {
    width: 2.35rem;
    height: 2.35rem;
    margin: 0 auto;
    display: grid;
    place-items: center;
    border: 3px solid var(--line-strong);
    border-top-color: var(--accent);
    border-radius: 50%;
    color: var(--ok);
    font-size: 1.15rem;
    font-weight: 900;
    animation: update-spin 0.8s linear infinite;
  }
  .update-spinner.done,
  .update-spinner.failed {
    animation: none;
    border-color: var(--ok);
  }
  .update-spinner.failed {
    color: var(--danger);
    border-color: var(--danger);
  }
  @keyframes update-spin {
    to { transform: rotate(360deg); }
  }
  .update-progress {
    height: 0.55rem;
    overflow: hidden;
    border-radius: var(--r-pill);
    background: var(--surface-2);
    box-shadow: inset 0 1px 3px oklch(0 0 0 / 0.34);
  }
  .update-progress span {
    display: block;
    height: 100%;
    border-radius: inherit;
    background: linear-gradient(90deg, var(--accent), var(--ok));
    transition: width 0.25s ease;
  }
  .update-attempt {
    display: flex;
    justify-content: space-between;
    margin-top: 0.4rem;
    color: var(--ink-faint);
    font-size: 0.68rem;
    font-weight: 650;
  }
  @media (max-width: 53rem) {
    .topbar.framed { grid-template-columns: minmax(0, 1fr) auto auto; }
    .framed .header-action > span { display: none; }
    .framed .btn.header-action { width: 2.1rem; height: 2.1rem; padding: 0; }
  }
  @media (max-width: 39rem) {
    .topbar { grid-template-columns: minmax(0, 1fr) auto auto; gap: 0.45rem; padding-inline: 0.75rem; }
    .brand { gap: 0.4rem; }
    .brand .mark { height: 1.55rem; }
    .brand .name { font-size: 1.03rem; }
    .support-label, .header-action > span { display: none; }
    .support-num { font-size: 0.87rem; }
    .btn.header-action { width: 2.1rem; height: 2.1rem; padding: 0; }
    .status { padding-left: 0.7rem; margin-left: 0.25rem; font-size: 0.75rem; }
    .topbar.framed { padding-left: 0.75rem; }
    .framed .caption { margin-left: 0; }
    .framed .status { overflow: hidden; text-overflow: ellipsis; display: block; }
    .framed .status::before { display: inline-block; margin-right: 0.45rem; }
  }
  @media (max-width: 32rem) {
    .framed .brand .name { display: none; }
    .framed .status { margin: 0; padding: 0; border: 0; }
    .framed .tools, .framed .header-actions { gap: 0.1rem; }
    .framed .support-num { font-size: 0.8rem; }
  }
  /* The native handle occupies the first 66 logical pixels only when solo. */
  :global(html[data-workspace="standalone"]) .topbar { padding-left: 80px; }
  @media (max-width: 62rem) {
    :global(html[data-workspace="standalone"]) .topbar { grid-template-columns: minmax(0, 1fr) auto auto; }
    :global(html[data-workspace="standalone"]) .header-action > span { display: none; }
  }
  @media (max-width: 47rem) {
    .brand .name { font-size: 1.05rem; }
    .brand .status { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
    .support-label { display: none; }
  }
  @media (max-width: 38rem) {
    :global(html[data-workspace="standalone"]) .brand .name { display: none; }
  }
  @media (max-width: 30rem) {
    .topbar .brand .status { display: none; }
  }
  /* The host owns the footer inside its viewport. The dock owns the outer seam. */
  .workspace-footer { display: none; }
  :global(html:is([data-workspace="standalone"], [data-workspace="grouped"])) .workspace-footer {
    display: flex;
    box-sizing: border-box;
    align-items: center;
    justify-content: space-between;
    height: 38px;
    flex: 0 0 38px;
    padding: 0 clamp(8px, 2%, 20px);
    border-top: 1px solid #302c47;
    background: #090914;
    color: #aaaac2;
    font: 500 11px/14px "IBM Plex Mono", Consolas, monospace;
    font-variant-numeric: tabular-nums;
    white-space: nowrap;
  }
  :global(html:is([data-workspace="standalone"], [data-workspace="grouped"])) .topbar.framed {
    min-height: clamp(34px, min(5.37vw, 8.45dvh), 48px);
    border-bottom-color: #302c47;
  }
  .workspace-footer .version { overflow: hidden; text-overflow: ellipsis; }
  .workspace-footer button {
    display: flex; align-items: center; gap: 10px; font: inherit;
    cursor: pointer; color: #cdcce0; background: transparent; border: 0; padding: 5px 0;
  }
  .workspace-footer button:is(:hover, :focus-visible) { color: #48e9ff; }
  .workspace-footer button span:first-child { padding-right: 10px; border-right: 1px solid #393752; }
  .workspace-footer b { display: inline-block; min-width: 6ch; font-weight: 500; color: #86ecff; }
  .workspace-footer span:nth-child(3) b { min-width: 9ch; color: #e2c1ff; }
  @media (max-width: 390px) {
    .workspace-footer button { gap: 5px; }
    .workspace-footer b, .workspace-footer span:nth-child(3) b { min-width: 0; }
  }
  .toast {
    position: fixed;
    left: 50%;
    bottom: 1.3rem;
    transform: translateX(-50%);
    max-width: min(30rem, 90vw);
    text-align: left;
    border: 1px solid var(--line-strong);
    background: var(--ink);
    color: var(--bg);
    padding: 0.7rem 1rem;
    border-radius: var(--r-md);
    box-shadow: var(--shadow-md);
    font-size: 0.92rem;
    font-weight: 500;
    z-index: 60;
    animation: fade 0.14s ease;
  }
  .update-toast {
    top: 4.6rem;
    bottom: auto;
    width: max-content;
    max-width: min(42rem, calc(100vw - 2rem));
    display: flex;
    align-items: center;
    gap: 0.75rem;
    background: var(--surface-raised, var(--surface));
    color: var(--ink);
  }
  .update-actions {
    display: flex;
    align-items: center;
    gap: 0.35rem;
  }
  .update-actions button {
    border: 1px solid var(--line-strong);
    border-radius: var(--r-pill);
    background: transparent;
    color: inherit;
    padding: 0.36rem 0.62rem;
    font: inherit;
    cursor: pointer;
    white-space: nowrap;
  }
  .update-actions button.primary {
    background: var(--accent);
    border-color: var(--accent);
    color: white;
  }
  .update-actions button:disabled {
    opacity: 0.55;
    cursor: wait;
  }
  .update-actions .notice-dismiss {
    border: 0;
    color: var(--ink-faint);
    padding-inline: 0.3rem;
  }
</style>
