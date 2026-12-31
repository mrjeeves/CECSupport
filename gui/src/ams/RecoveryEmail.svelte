<script lang="ts">
  import { onDestroy } from "svelte";
  import { recoveryAttachment, recoveryDraft } from "./recovery-email";

  let { file, owner = false }: {file: string; owner?: boolean} = $props();
  let password = $state("");
  let repeat = $state("");
  let error = $state("");
  let busy = $state(false);
  let draft = $state("");
  let zip = $state("");
  let disposed = false;
  onDestroy(() => {
    disposed = true;
    password = repeat = "";
    if (draft) URL.revokeObjectURL(draft);
    if (zip) URL.revokeObjectURL(zip);
  });

  async function prepare() {
    if (busy) return;
    if (password !== repeat) { error = "The passphrases don’t match."; return; }
    busy = true;
    error = "";
    try {
      const archive = await recoveryAttachment(file, owner, password);
      const message = await recoveryDraft(archive);
      if (!disposed) {
        draft = URL.createObjectURL(message);
        zip = URL.createObjectURL(archive);
      }
    } catch {
      error = "Couldn’t prepare the backup. Use a separate passphrase of at least 16 characters, including letters.";
    } finally {
      password = repeat = "";
      busy = false;
    }
  }
</script>

<details>
  <summary>Email an encrypted backup</summary>
  <p>Keep the original file for verification. Send only the encrypted ZIP to yourself. Anyone with the file and passphrase can use your backup.</p>
  {#if draft}
    <a href={draft} download="recovery.eml">Save email draft</a>
    <p>Open the draft in your mail app, check the attachment, then address it to yourself. Nothing is sent automatically.</p>
    <p>If your app opens drafts as read-only, <a href={zip} download="recovery.zip">save the encrypted ZIP</a> and attach it yourself. Extract the JSON with an AES-compatible ZIP app to recover.</p>
  {:else}
    <p>Use a new passphrase of at least 16 characters. Store it separately in a password manager. You’ll need it to open the backup.</p>
    <label>Backup passphrase <input type="password" autocomplete="new-password" maxlength="256" bind:value={password} /></label>
    <label>Confirm passphrase <input type="password" autocomplete="new-password" maxlength="256" bind:value={repeat} /></label>
    {#if error}<p role="alert">{error}</p>{/if}
    <button class="btn" type="button" disabled={busy || password.trim().length < 16 || !repeat} onclick={prepare}>{busy ? "Encrypting…" : "Prepare email draft"}</button>
  {/if}
</details>

<style>
  details { width: 100%; padding: .75rem; border: 1px solid var(--line); border-radius: .65rem; }
  summary, a { color: var(--accent-ink); font-weight: 650; cursor: pointer; }
  p, label { margin: .6rem 0; font-size: .9rem; line-height: 1.45; }
  label { display: grid; gap: .3rem; }
  input { background: var(--bg); color: var(--ink); padding: .55rem; border: 1px solid var(--line-strong); border-radius: .4rem; }
</style>
