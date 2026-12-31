<script lang="ts">
  import { onMount } from "svelte";
  import { connectAuthenticator, library } from "./security.svelte";
  import { desk } from "./upstream/owner-desk.svelte";
  import { deviceLock } from "./upstream/device-lock.svelte";
  import Security from "./upstream/ui/Security.svelte";
  import PinGuard from "./upstream/ui/PinGuard.svelte";
  import OwnerPrompt from "./upstream/ui/OwnerPrompt.svelte";
  import { setBackupPrompt } from "./PinBackupWithEmail.svelte";
  import RecoveryEmail from "./RecoveryEmail.svelte";

  let email = $state<RecoveryEmail>();
  setBackupPrompt((file, owner) => {
    if (library.ready && !deviceLock.locked) email?.open(file, owner);
  });

  onMount(() => library.connect());
  onMount(() => desk.connect(library, true));
  $effect(() => {
    return library.ready ? connectAuthenticator(library.securityScope) : undefined;
  });
</script>

<main>
  <header>
    <h1>{library.recovery ? "Recovery & permissions" : "Security"}</h1>
    <button class="btn small" onclick={() => library.recovery = !library.recovery}>
      {library.recovery ? "Back to Security" : "Recovery & permissions"}
    </button>
  </header>
  {#if library.message}
    <p role="status">{library.message} <button class="link" onclick={() => library.message = ""}>Dismiss</button></p>
  {/if}
  {#if library.ready && !deviceLock.locked}
    {#key JSON.stringify([library.securityScope, library.context?.me, library.recovery])}
      <Security {library} settings={library.recovery} />
      <RecoveryEmail bind:this={email} />
    {/key}
    <OwnerPrompt />
  {/if}
</main>
<PinGuard {library} mainWindow />

<style>
  main {
    height: 100dvh;
    width: min(100%, 64rem);
    margin: auto;
    padding: clamp(12px, 3vw, 26px);
    overflow: auto;
  }
  header, p { display: flex; align-items: center; justify-content: space-between; gap: 10px; flex-wrap: wrap; margin: 0 0 1rem; }
  h1 { margin: 0; font-size: 1.4rem; }
  p { color: var(--accent-ink); }
</style>
