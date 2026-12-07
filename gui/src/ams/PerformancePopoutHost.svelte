<script lang="ts">
  import { onMount } from "svelte";
  import { connectPerformanceSettings } from "./upstream/performance-settings.svelte";
  import PerformancePopout from "./upstream/ui/PerformancePopout.svelte";

  onMount(() => connectPerformanceSettings(false));
</script>

<PerformancePopout />
