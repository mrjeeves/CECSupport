<script lang="ts">
  import { onDestroy } from "svelte";
  import { recoveryAttachment, recoveryDraft } from "./recovery-email";

  let dialog: HTMLDialogElement;
  let file = $state("");
  let owner = $state(false);
  let password = $state("");
  let repeat = $state("");
  let error = $state("");
  let busy = $state(false);
  let draft = $state("");
  let zip = $state("");
  let generation = 0;

  function clear() {
    generation++;
    file = password = repeat = error = "";
    busy = false;
    if (draft) URL.revokeObjectURL(draft);
    if (zip) URL.revokeObjectURL(zip);
    draft = zip = "";
  }
  onDestroy(clear);

  export function open(verified: string, isOwner: boolean) {
    clear();
    file = verified;
    owner = isOwner;
    dialog.showModal();
  }

  async function prepare() {
    if (busy || !file) return;
    const current = generation;
    if (password !== repeat) { error = "The passphrases don’t match."; return; }
    busy = true;
    error = "";
    try {
      const archive = await recoveryAttachment(file, owner, password);
      const message = await recoveryDraft(archive);
      if (generation === current) {
        file = "";
        draft = URL.createObjectURL(message);
        zip = URL.createObjectURL(archive);
      }
    } catch {
      if (generation === current) error = "Couldn’t prepare the backup. Use a separate passphrase of at least 16 characters, including letters.";
    } finally {
      if (generation === current) {
        password = repeat = "";
        busy = false;
      }
    }
  }
</script>

<dialog bind:this={dialog} aria-labelledby="backup-title" onclose={clear}>
  <h2 id="backup-title">Email an encrypted backup</h2>
  <p>{owner ? "Owner PIN" : "PIN"} active. Recovery file verified. Keep the original private and send only the encrypted ZIP to yourself.</p>
  {#if draft}
    <a href={draft} download="recovery.eml">Save email draft</a>
    <p>Open the draft in your mail app, check the attachment, then address it to yourself. Nothing is sent automatically.</p>
    <p>If your app opens drafts as read-only, <a href={zip} download="recovery.zip">save the encrypted ZIP</a> and attach it yourself. Extract the JSON with an AES-compatible ZIP app to recover.</p>
  {:else if file}
    <p>Use a new passphrase of at least 16 characters. Store it separately in a password manager. You’ll need it to open the backup.</p>
    <label>Backup passphrase <input type="password" autocomplete="new-password" maxlength="256" bind:value={password} /></label>
    <label>Confirm passphrase <input type="password" autocomplete="new-password" maxlength="256" bind:value={repeat} /></label>
    {#if error}<p role="alert">{error}</p>{/if}
    <button class="btn" type="button" disabled={busy || password.trim().length < 16 || !repeat} onclick={prepare}>{busy ? "Encrypting…" : "Prepare email draft"}</button>
  {/if}
  <button class="btn" type="button" onclick={() => dialog.close()}>{draft ? "Done" : "Skip email"}</button>
</dialog>

<style>
  dialog { width: min(28rem, 94vw); margin: auto; padding: 1.25rem; border: 1px solid var(--line-strong); border-radius: 1rem; background: var(--surface); color: var(--ink); }
  dialog::backdrop { background: rgb(0 0 0 / .65); }
  h2 { margin: 0; font-size: 1.2rem; }
  a { color: var(--accent-ink); font-weight: 650; cursor: pointer; }
  button { margin-top: .4rem; }
  p, label { margin: .6rem 0; font-size: .9rem; line-height: 1.45; }
  label { display: grid; gap: .3rem; }
  input { background: var(--bg); color: var(--ink); padding: .55rem; border: 1px solid var(--line-strong); border-radius: .4rem; }
</style>
