<script lang="ts">
  import type { Snippet } from "svelte";
  import { store } from "../store.svelte";
  import type { CecKvm, KvmHelpStatus } from "../types";
  import { watchKvmHelp } from "../watch-kvm-help";

  let { kvm, compact, children }: { kvm: CecKvm; compact: boolean; children: Snippet } = $props();
  const detailsId = $props.id();
  const watchedNode = $derived(kvm.mine && kvm.hasWeb ? kvm.node : undefined);
  const help = $derived(watchedNode ? store.helpFor(watchedNode) : null);
  const pending = $derived(help?.enabled ? help.pending ?? [] : []);
  const onlyRequest = $derived(pending.length === 1 ? pending[0] : undefined);
  let manuallyOpen = $state(false);
  let foldedRequests = $state.raw<NonNullable<KvmHelpStatus["pending"]>>([]);
  // Folding a waiting row acknowledges these requests. A new session can still open it.
  const expanded = $derived(!compact || manuallyOpen || pending.some((request) =>
    !foldedRequests.some((seen) => seen.technician === request.technician && seen.sessionId === request.sessionId)
  ));

  function toggleDetails() {
    if (expanded) {
      manuallyOpen = false;
      foldedRequests = pending;
    } else {
      manuallyOpen = true;
    }
  }

  function formatSupportId(id: string): string {
    return id.replace(/^(\d{3})(\d{3})(\d{3})$/, "$1 $2 $3");
  }
</script>

{#snippet identity()}
  <span class="dot" class:online={kvm.online} role="img" aria-label={kvm.online ? "Online" : "Connection status unknown"} title={kvm.online ? "Online" : "Connection status unknown"}></span>
  <span class="who">
    <span class="name">{kvm.label}</span>
    {#if compact && kvm.moveFrom && !expanded}
      <span class="number">Plugged into this computer</span>
    {/if}
    {#if help?.enabled}
      <span class="number">Support number <strong>{formatSupportId(help.supportId || "") || "Starting…"}</strong></span>
    {/if}
  </span>
{/snippet}

<div class="item" use:watchKvmHelp={watchedNode}>
  <div class="row">
    {#if compact}
      <button class="identity disclosure" aria-expanded={expanded} aria-controls={detailsId} onclick={toggleDetails}>
        {@render identity()}
        <svg class="chevron" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.7" aria-hidden="true"><path d="m6 4 4 4-4 4"/></svg>
      </button>
    {:else}
      <div class="identity">{@render identity()}</div>
    {/if}
    {#if onlyRequest}
      {@const request = onlyRequest}
      <button class="btn small primary" disabled={store.helpPending(kvm.node)}
        aria-label={`Approve ${request.agentName || "technician"} for ${store.helpWindowLabel(kvm.node)} on ${kvm.label}`}
        onclick={() => void store.decideKvmSupport(kvm.node, request.technician, request.sessionId, true)}>Approve</button>
    {:else if pending.length > 1}
      {#if expanded}
        <span class="count">{pending.length} requests</span>
      {:else}
        <button class="btn small" aria-controls={detailsId} onclick={() => manuallyOpen = true}>Review requests</button>
      {/if}
    {:else if help?.enabled && help.approvalRemainingSeconds !== undefined}
      {@const armed = store.approvalTimeLeft(kvm.node)}
      <button class="btn small" disabled={store.helpPending(kvm.node)}
        title={`Approve the current or next request within 5 minutes for ${store.helpWindowLabel(kvm.node)} of access`}
        onclick={() => void store.armKvmSupport(kvm.node)}>{armed ? "Refresh window" : "Approve next"}</button>
    {/if}
  </div>

  <div id={detailsId} class="details" hidden={!expanded}>
    {#if expanded}
      {#each pending as request (JSON.stringify([request.technician, request.sessionId]))}
        <div class="request" role="status">
          <strong>{request.agentName || "A technician"}</strong> wants to connect to this KVM.
          <div>Verify code <strong>{request.verificationCode}</strong> with your technician.</div>
          <div class="decisions">
            {#if pending.length > 1}
              <button class="btn small primary" disabled={store.helpPending(kvm.node)}
                onclick={() => void store.decideKvmSupport(kvm.node, request.technician, request.sessionId, true)}>Approve for {store.helpWindowLabel(kvm.node)}</button>
            {/if}
            <button class="btn small" disabled={store.helpPending(kvm.node)}
              onclick={() => void store.decideKvmSupport(kvm.node, request.technician, request.sessionId, false)}>Decline</button>
          </div>
        </div>
      {/each}
      {@render children()}
      {#if help?.enabled}
        <div class="help" class:granted={help.authorised}>
          {#if help.authorised}
            {@const left = store.helpTimeLeft(kvm.node)}
            <div>A technician has access{#if left} — <strong>{left}</strong> left{/if}</div>
          {/if}
          {#if help.approvalRemainingSeconds !== undefined}
            {@const approval = store.approvalTimeLeft(kvm.node)}
            {#if approval}
              <div>Waiting for one request · {approval} left</div>
            {:else if !pending.length}
              <div>Approve next opens a 5-minute window for one request.</div>
            {/if}
            <div>Approved access lasts {store.helpWindowLabel(kvm.node)}.</div>
          {:else}
            <div>Update this KVM to enable support-request approvals here.</div>
          {/if}
        </div>
      {/if}
    {/if}
  </div>
</div>

<style>
  .item {
    padding: 0.65rem 0.85rem;
    background: var(--surface-2);
    border: 1px solid var(--line);
    border-radius: var(--r-md);
  }
  .row, .identity, .decisions {
    display: flex;
    align-items: center;
    gap: 0.6rem;
  }
  .identity {
    flex: 1;
    min-width: 0;
    text-align: left;
  }
  .disclosure {
    align-self: stretch;
    padding: 0.2rem 0;
    border: 0;
    background: transparent;
    color: inherit;
    font: inherit;
    cursor: pointer;
  }
  .disclosure:hover .name { text-decoration: underline; }
  .disclosure:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
  .dot {
    flex: 0 0 0.65rem;
    height: 0.65rem;
    align-self: flex-start;
    margin-top: 0.25rem;
    border-radius: 50%;
    background: var(--ink-faint);
  }
  .dot.online { background: var(--ok); box-shadow: 0 0 0 3px var(--ok-soft); }
  .who { min-width: 0; }
  .name { display: block; font-weight: 700; font-size: 0.95rem; line-height: 1.25; overflow-wrap: anywhere; }
  .chevron { flex: 0 0 0.85rem; width: 0.85rem; color: var(--ink-soft); }
  [aria-expanded="true"] .chevron { transform: rotate(90deg); }
  .number, .count, .help, .request { font-size: 0.82rem; line-height: 1.4; color: var(--ink-soft); }
  .number { display: block; }
  .number strong { white-space: nowrap; font-variant-numeric: tabular-nums; }
  strong { color: var(--ink); }
  .details:not([hidden]) { display: grid; gap: 0.6rem; margin-top: 0.6rem; }
  .help, .request { padding-top: 0.5rem; border-top: 1px solid var(--line); }
  .help.granted { border-color: var(--ok); }
  .decisions { flex-wrap: wrap; margin-top: 0.35rem; }
</style>
