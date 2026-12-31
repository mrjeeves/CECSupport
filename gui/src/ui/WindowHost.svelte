<script lang="ts">
  import { onMount } from "svelte";
  import { frame } from "../ams/upstream/window-frame.svelte";
  import WindowBar from "../ams/upstream/ui/WindowBar.svelte";
  import ToolboxHost from "../ams/ToolboxHost.svelte";
  import PerformancePopoutHost from "../ams/PerformancePopoutHost.svelte";
  import LegacyToolboxWindow from "./ToolboxWindow.svelte";
  import App from "./App.svelte";
  import { isTauri } from "../tauri";
  import { library } from "../ams/security.svelte";
  import PinGuard from "../ams/upstream/ui/PinGuard.svelte";

  const surface = new URLSearchParams(window.location.search);
  const toolbox = surface.has("ams-toolbox") || surface.has("toolbox");
  onMount(frame.connect);
  onMount(() => isTauri() ? library.connect() : undefined);
  $effect(() => {
    document.documentElement.classList.toggle("mac-titlebar", frame.trafficLights);
    if (toolbox) {
      document.documentElement.style.setProperty("--title-inset", (frame.visible ? frame.height : 0) + "px");
    }
  });
</script>

{#if toolbox}
  <WindowBar />
  {#if surface.has("ams-toolbox")}
    <ToolboxHost />
  {:else}
    <LegacyToolboxWindow />
  {/if}
{:else if surface.has("performance")}
  <PerformancePopoutHost />
{:else}
  <App />
{/if}

{#if isTauri()}<PinGuard {library} mainWindow={false} />{/if}

<style>
  :global(html.mac-titlebar) { --traffic-lights: 88px; }
</style>
