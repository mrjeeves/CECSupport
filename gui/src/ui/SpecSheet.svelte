<script lang="ts">
  // Inventory identifies the hardware. Performance samples supply live RAM
  // and GPU usage, and the store refreshes capacity and GPU wiring separately.
  import { store } from "../store.svelte";
  import type { MachineSpecs } from "../types";
  import type { PerformanceReading } from "../ams/upstream/performance";

  let { reading }: { reading?: PerformanceReading } = $props();

  type Gpu = MachineSpecs["gpus"][number];

  const specs = $derived(store.specs);
  /** "Name (HOSTNAME)" — the identity pair, spelled exactly like the
   *  technician's card so matching up is a read, not a guess. */
  const title = $derived(store.computerName || "This computer");

  /** "16 GB" / "512 GB" / "1.8 TB" — spec-sheet sizes, one decimal max. */
  function gb(bytes: number | null | undefined): string {
    if (!bytes || bytes <= 0) return "n/a";
    const g = bytes / 1024 ** 3;
    if (g >= 1024) return `${(g / 1024).toFixed(1)} TB`;
    return `${g >= 100 ? Math.round(g) : Math.round(g * 10) / 10} GB`;
  }

  /** The CPU line: brand plus cores when known. */
  const cpuLine = $derived.by(() => {
    const c = specs?.cpu;
    if (!c) return "";
    const cores = c.cores ? ` · ${c.cores} cores` : "";
    return `${c.brand}${cores}`;
  });

  /** RAM as "in use / total" — used is what a support call cares about. */
  const ramLine = $derived.by(() => {
    if (reading?.system.memory != null && reading.systemMemoryTotal) {
      return `${gb(reading.system.memory)} used / ${gb(reading.systemMemoryTotal)}`;
    }
    const m = specs?.memory;
    if (!m) return "";
    const used = Math.max(0, m.total_bytes - m.available_bytes);
    return `${gb(used)} used / ${gb(m.total_bytes)}`;
  });

  /** Fixed disks first; removables tag themselves. */
  const disks = $derived.by(() =>
    [...(specs?.disks ?? [])].sort((a, b) => Number(a.removable) - Number(b.removable)),
  );

  function gpuActivity(gpu: Gpu): number | undefined {
    const name = gpu.name.trim().toLowerCase();
    if (specs?.gpus.filter((item) => item.name.trim().toLowerCase() === name).length !== 1) return;
    const matches = reading?.gpuAdapters.filter((item) => item.name.trim().toLowerCase() === name);
    return matches?.length === 1 ? matches[0].percent : undefined;
  }

  function linkProblem(gpu: Gpu): boolean {
    return (
      gpu.link_width != null &&
      gpu.max_link_width != null &&
      gpu.link_width < gpu.max_link_width
    );
  }

  function linkText(gpu: Gpu): string {
    if (gpu.link_width == null) return "Unavailable";
    if (gpu.max_link_width != null && gpu.max_link_width !== gpu.link_width) {
      return `PCIe x${gpu.link_width} (max x${gpu.max_link_width})`;
    }
    return `PCIe x${gpu.link_width}`;
  }

  function linkWarning(gpu: Gpu): string | undefined {
    if (!linkProblem(gpu)) return undefined;
    return `This GPU is running at x${gpu.link_width} instead of its x${gpu.max_link_width} maximum. Move the GPU to the motherboard's primary x16 slot.`;
  }

  function monitorText(gpu: Gpu): string {
    if (gpu.primary_monitor == null) return "Unavailable";
    if (gpu.primary_monitor) return "Primary monitor connected";
    return gpu.primary_monitor_adapter
      ? `Primary monitor on ${gpu.primary_monitor_adapter}`
      : "Primary monitor on another GPU";
  }

  function monitorWarning(gpu: Gpu): string | undefined {
    if (gpu.primary_monitor !== false) return undefined;
    const location = gpu.primary_monitor_adapter
      ? ` to ${gpu.primary_monitor_adapter}`
      : " to another graphics adapter";
    return `The primary monitor is connected${location}. Move its display cable to a port on ${gpu.name}.`;
  }

  // Temperature rendering is intentionally gone for now — see the note in
  // the template where the temps block used to be. The data still rides
  // `specs.temps`; only the display is parked.
</script>

{#if !specs && store.specsPending}
  <!-- The scan takes a few seconds after boot; hold the card's spot with a
       quiet reading state instead of an empty rail. Resolves either into the
       real card or (older node, no command) into nothing. -->
  <section class="card sheet pending" role="status" aria-label="Reading this computer's specs">
    <span class="spin" aria-hidden="true"></span>
    <p class="pending-note">Reading this computer's specs…</p>
  </section>
{/if}
{#if specs}
  <section class="card sheet" aria-label="Computer specifications">
    <header class="identity">
      <svg width="21" height="21" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
        <rect x="2" y="3" width="20" height="14" rx="2"/><path d="M12 17v4m-4 0h8"/>
      </svg>
      <div>
        <h2 class="title">{title}</h2>
        <p class="os">{specs.os}</p>
      </div>
    </header>
    <div class="grid">
      <span class="k">CPU</span>
      <span class="v">{cpuLine}</span>
      <span class="k">RAM</span>
      <span class="v">{ramLine}</span>
      {#each specs.gpus as g, i (g.name + i)}
        {@const active = gpuActivity(g)}
        <span class="k">{specs.gpus.length > 1 ? `GPU ${i + 1}` : "GPU"}</span>
        <span class="v gpu">
          <span>{g.name}{g.vram_bytes ? ` · ${gb(g.vram_bytes)}` : ""}{active === undefined ? "" : ` · ${Math.round(active)}% active`}</span>
          {#if g.kind === "discrete"}
            <span class="gpu-details">
              <span
                class:problem={linkProblem(g)}
                class="gpu-detail"
                title={linkWarning(g)}
              >
                <span class="gpu-detail-key">Link Speed</span>
                <span>{linkText(g)}</span>
              </span>
              <span
                class:problem={g.primary_monitor === false}
                class="gpu-detail"
                title={monitorWarning(g)}
              >
                <span class="gpu-detail-key">Monitor</span>
                <span>{monitorText(g)}</span>
              </span>
            </span>
          {/if}
        </span>
      {/each}
      {#if specs.board}
        <span class="k">Board</span>
        <!-- The system's board field, shown exactly as reported — the node
             does no parsing or formatting on it, and neither do we. -->
        <span class="v">{specs.board}</span>
      {/if}
    </div>
    {#if disks.length > 0}
      <div class="disks">
        {#each disks as d (d.name + (d.mount ?? ""))}
          {@const used = Math.max(0, d.total_bytes - d.available_bytes)}
          <div class="disk">
            <span class="disk-name" title={d.name}>
              {d.mount || d.name}{d.removable ? " (removable)" : ""}
            </span>
            <span class="disk-size">{gb(used)} used / {gb(d.total_bytes)}</span>
            <span class="bar" aria-hidden="true">
              <span
                class="fill"
                style={`width: ${d.total_bytes > 0 ? Math.min(100, Math.round((used / d.total_bytes) * 100)) : 0}%`}
              ></span>
            </span>
          </div>
        {/each}
      </div>
    {/if}
    <!-- Temperatures are hidden until the reading is more accurate and on a
         5-second poll — the OS sensors we get today are too coarse and the
         30s cadence made the one "live" number look stuck. The scan still
         collects them (see `temps` below, and machine_temps in the node),
         so re-enabling is just restoring this block. -->
  </section>
{/if}

<style>
  .sheet {
    align-self: start;
    width: 100%;
    padding: 0.92rem 1.13rem 1rem;
    display: flex;
    flex-direction: column;
    gap: 0.55rem;
  }
  .sheet.pending {
    align-items: center;
    justify-content: center;
    min-height: 9rem;
    gap: 0.8rem;
  }
  .spin {
    width: 1.6rem;
    height: 1.6rem;
    border-radius: 50%;
    border: 3px solid var(--line);
    border-top-color: var(--accent);
    animation: spin 0.9s linear infinite;
  }
  @keyframes spin {
    to {
      transform: rotate(360deg);
    }
  }
  @media (prefers-reduced-motion: reduce) {
    .spin {
      animation: none;
    }
  }
  .pending-note {
    margin: 0;
    font-size: 0.8rem;
    color: var(--ink-faint);
  }
  .title {
    margin: 0;
    font-size: 1rem;
    font-weight: 700;
    overflow-wrap: anywhere;
  }
  .identity { display: flex; align-items: flex-start; gap: 0.55rem; padding-bottom: 0.55rem; border-bottom: 1px solid var(--line); }
  .identity svg { flex: none; color: #9acbff; }
  .identity .title { line-height: 1.28; }
  .grid {
    display: grid;
    grid-template-columns: auto 1fr;
    column-gap: 0.9rem;
    row-gap: 0.3rem;
    line-height: 1.35;
    align-items: baseline;
  }
  .k {
    font-size: 0.7rem;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.05em;
    color: var(--ink-soft);
  }
  .v {
    font-size: 0.88rem;
    color: var(--ink);
    min-width: 0;
    overflow-wrap: anywhere;
  }
  .gpu {
    display: flex;
    flex-direction: column;
    gap: 0.25rem;
  }
  .gpu-details {
    display: flex;
    flex-direction: column;
    gap: 0.16rem;
    padding-left: 0.55rem;
    border-left: 2px solid var(--line);
  }
  .gpu-detail {
    display: grid;
    grid-template-columns: 5.2rem minmax(0, 1fr);
    gap: 0.45rem;
    font-size: 0.75rem;
    color: var(--ink-soft);
  }
  .gpu-detail-key {
    font-weight: 700;
    color: var(--ink-soft);
  }
  .gpu-detail.problem,
  .gpu-detail.problem .gpu-detail-key {
    color: #ffa0af;
  }
  .gpu-detail.problem {
    cursor: help;
  }

  .disks {
    display: flex;
    flex-direction: column;
    gap: 0.55rem;
    border-top: 1px solid var(--line);
    padding-top: 0.52rem;
  }
  .disk {
    display: grid;
    grid-template-columns: minmax(0, 1fr) auto;
    gap: 0.25rem 0.6rem;
    line-height: 1.3;
    align-items: baseline;
  }
  .disk-name {
    font-size: 0.82rem;
    font-weight: 600;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .disk-size {
    font-size: 0.78rem;
    color: var(--ink-soft);
    font-variant-numeric: tabular-nums;
  }
  .bar {
    grid-column: 1 / -1;
    height: 0.37rem;
    border-radius: 999px;
    background: var(--line);
    overflow: hidden;
  }
  .fill {
    display: block;
    height: 100%;
    background: linear-gradient(90deg, #aa88ff, #ff54b3);
    border-radius: inherit;
  }

  .os {
    margin: 0.1rem 0 0;
    font-size: 0.8rem;
    line-height: 1.35;
    color: var(--ink-soft);
  }
</style>
