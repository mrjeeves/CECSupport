<script module lang="ts">
  import { createContext, type ComponentProps } from "svelte";
  import PinBackup from "./upstream/ui/settings/PinBackup.svelte";

  export const [getBackupPrompt, setBackupPrompt] = createContext<(file: string, owner: boolean) => void>();
</script>

<script lang="ts">
  let { busy = $bindable(), confirm, ...backup }: ComponentProps<typeof PinBackup> = $props();
  const prompt = getBackupPrompt();
  let email = $state(false);

  async function activate(contents: string) {
    const owner = !!backup.owner;
    await confirm(contents);
    if (email) prompt(contents, owner);
  }
</script>

<label>
  <input type="checkbox" bind:checked={email} disabled={busy} />
  Prepare an encrypted email backup after saving
</label>
<PinBackup {...backup} bind:busy confirm={activate} />

<style>
  label { display: flex; align-items: center; gap: .55rem; cursor: pointer; color: var(--ink-soft); }
  input { accent-color: var(--accent); }
</style>
