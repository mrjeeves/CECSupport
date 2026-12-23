<script lang="ts">
  import { onDestroy } from "svelte";
  import { requestToolboxAccess, type AccessChoice, type AccessStatus } from "./toolbox-access";

  let dialog: HTMLDialogElement;
  let action = $state("");
  let limited = $state(false);
  let busy = $state(false);
  let message = $state("");
  let approved = $state(false);
  let choose: ((choice: AccessChoice) => void) | undefined;
  let disposed = false;

  // Only the local Windows Toolbox can reach this prompt. The caller keeps
  // the selected action and starts it once, through the normal AMS bridge.
  export async function request(title: string, allowLimited: () => boolean, check: () => Promise<boolean>) {
    const ask = (status: AccessStatus) => {
      action = title;
      limited = allowLimited();
      approved = status.installed;
      message = status.message;
      busy = false;
      if (!dialog.open) dialog.showModal();
      return new Promise<AccessChoice>((resolve) => { choose = resolve; });
    };
    try {
      return await requestToolboxAccess(check, ask, () => !disposed);
    } finally {
      if (!disposed) dialog.close();
    }
  }

  function settle(choice: AccessChoice) {
    if (!choose) return;
    busy = true;
    message = "";
    choose(choice);
    choose = undefined;
  }

  onDestroy(() => {
    disposed = true;
    choose?.("cancel");
  });
</script>

<dialog bind:this={dialog} aria-labelledby="repair-access" aria-describedby="repair-details"
  oncancel={(event) => { event.preventDefault(); if (!busy) settle("cancel"); }}>
  <h2 id="repair-access">Administrator access needed</h2>
  <p id="repair-details">To continue with <strong>{action}</strong>, approve the Windows prompt to install or repair the Critical Support service. This service runs in the background and starts with Windows.</p>
  <p>Critical Support will reconnect and continue automatically. Your support permissions stay the same.</p>
  {#if message}<p role="alert">{message}</p>{/if}
  {#if busy}<p role="status">{approved ? "Checking repair access…" : "Waiting for Windows…"}</p>{/if}
  <div class="choices">
    <button class="btn" disabled={busy} onclick={() => settle("cancel")}>Cancel</button>
    {#if limited}
      <button class="btn" disabled={busy} onclick={() => settle("limited")}>Run available checks only</button>
    {/if}
    <button class="btn primary" disabled={busy} onclick={() => settle("enable")}>
      {approved ? "Check again" : message ? "Try again" : "Request administrator access"}
    </button>
  </div>
</dialog>

<style>
  dialog {
    width: min(30rem, 90vw);
    max-height: 90dvh;
    margin: auto;
    background: var(--surface);
    color: var(--ink);
    border: 1px solid var(--line);
    border-radius: 1rem;
    padding: 1.25rem;
  }
  dialog::backdrop { background: #0009; }
  h2 { margin: 0; font-size: 1.15rem; }
  p { margin: .7rem 0; line-height: 1.5; color: var(--ink-soft); }
  strong { color: var(--ink); }
  [role="alert"] { color: var(--warn, #ffbf62); }
  .choices { margin-top: 1rem; display: flex; gap: .5rem; justify-content: flex-end; flex-wrap: wrap; }
</style>
