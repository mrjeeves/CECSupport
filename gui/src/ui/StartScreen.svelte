<script lang="ts">
  import { store } from "../store.svelte";
  import { copyToClipboard } from "../tauri";
  import ChatPanel from "./ChatPanel.svelte";
  import ContactCard from "./ContactCard.svelte";

  let copied = $state(false);
  let copyTimer: ReturnType<typeof setTimeout> | undefined;
  $effect(() => () => clearTimeout(copyTimer));

  async function copyNumber(): Promise<void> {
    const number = store.status?.number;
    if (!number) return;
    if (!(await copyToClipboard(number))) {
      store.notify("Couldn’t copy your number. You can read it to your technician.");
      return;
    }
    copied = true;
    clearTimeout(copyTimer);
    copyTimer = setTimeout(() => (copied = false), 1600);
  }
</script>

<section class="start" class:chat-open={!!store.activeChatPeer} aria-label="Get support">
  {#if store.activeChatPeer}
    <ChatPanel peer={store.activeChatPeer} />
  {:else}
    <div class="spotlight">
      <svg class="signal" viewBox="0 0 480 210" preserveAspectRatio="none" fill="none" aria-hidden="true">
        <defs>
          <linearGradient id="support-signal">
            <stop stop-color="#ff409e" stop-opacity="0" />
            <stop offset=".64" stop-color="#ff409e" stop-opacity=".18" />
            <stop offset="1" stop-color="#b98cff" stop-opacity=".62" />
          </linearGradient>
        </defs>
        <g stroke="url(#support-signal)" stroke-width="0.9">
          {#each Array(18) as _, i}
            <path d={`M 130 ${228-i*3} C 285 ${250-i*6}, 372 ${55+i*10}, 497 ${23+i*4}`}/>
          {/each}
        </g>
      </svg>
      <div class="title">
        <span class="icon" aria-hidden="true">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round">
            <path d="M3 13v-2a9 9 0 0 1 18 0v5a4 4 0 0 1-4 4h-3"/>
            <path d="M5 11h1a1 1 0 0 1 1 1v4a1 1 0 0 1-1 1H5a2 2 0 0 1-2-2v-2a2 2 0 0 1 2-2Zm14 0h-1a1 1 0 0 0-1 1v4a1 1 0 0 0 1 1h1a2 2 0 0 0 2-2v-2a2 2 0 0 0-2-2Z"/>
          </svg>
        </span>
        <h2>Your support number</h2>
      </div>
      <div class="identity">
        {#if store.grouped}
          <button class="number" onclick={copyNumber} aria-label={`Copy support number ${store.grouped}`}>
            <span class="digits">{store.grouped}</span>
            <span class="copy">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
                {#if copied}<path d="m5 12 4 4L19 6"/>{:else}<rect x="8" y="8" width="12" height="12" rx="2"/><path d="M16 4H6a2 2 0 0 0-2 2v10"/>{/if}
              </svg>
              {copied ? "Copied" : "Copy"}
            </span>
          </button>
          <span class="sr-only" role="status">{copied ? "Support number copied" : ""}</span>
        {:else}
          <div class="starting" role="status">Getting your number…</div>
        {/if}
      </div>
      {#if store.grouped}
        <p>Read this number to your CEC technician. Only approve a request if you recognize their name.</p>
      {:else}
        <p>Keep this window open while CEC Support connects.</p>
      {/if}
    </div>
  {/if}
  <ContactCard />
</section>

<style>
  .start {
    container-type: inline-size;
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: var(--spotlight-height);
    border: 1px solid color-mix(in oklab, var(--accent) 40%, var(--line));
    border-radius: var(--r-lg);
    background: radial-gradient(ellipse at 100% 78%, #6425685e, transparent 60%),
      linear-gradient(125deg, #3d1837, #21142d 56%, #1a162f);
    overflow: hidden;
  }
  .spotlight {
    display: flex;
    flex: 1;
    flex-direction: column;
    justify-content: center;
    gap: 0.78rem;
    isolation: isolate;
    position: relative;
    padding: 1.1rem clamp(1rem, 4.7cqi, 1.55rem);
    overflow: hidden;
  }
  .signal {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    pointer-events: none;
    z-index: -1;
  }
  .title { display: flex; align-items: center; gap: 0.57rem; }
  .title h2 { margin: 0; font-size: 1.08rem; line-height: 1.35; font-weight: 600; }
  .icon { display: flex; color: var(--accent-ink); }
  .icon svg { width: 1.32rem; height: 1.32rem; }
  .number {
    display: flex;
    align-items: center;
    gap: clamp(0.5rem, 3.6cqi, 1.3rem);
    padding: 0;
    max-width: 100%;
    text-align: left;
    background: transparent;
    border: 0;
    border-radius: var(--r-sm);
    color: var(--ink);
  }
  .digits {
    /* Reserve space for the longer “Copied” state at every width. */
    font: 700 clamp(1.6rem, 14cqi - 1rem, 4.2rem) / 1.1 var(--font);
    font-variant-numeric: tabular-nums;
    white-space: nowrap;
    letter-spacing: -0.012em;
    word-spacing: 0.06em;
  }
  .copy {
    flex: none;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 0.35rem;
    padding: 0.46rem 0.63rem;
    border: 1px solid #fb8ac966;
    border-radius: var(--r-sm);
    background: #43203f;
    color: var(--ink);
    font-size: 0.81rem;
    line-height: 1.3;
    font-weight: 600;
  }
  .copy svg { width: 1rem; height: 1rem; }
  .number:hover .copy { border-color: var(--accent-ink); background: #692954; }
  .number:focus-visible { outline: 2px solid var(--accent-ink); outline-offset: 4px; }
  .starting { color: var(--ink-soft); font-size: 1.35rem; padding-block: 0.45rem; }
  .sr-only {
    position: absolute;
    width: 1px;
    height: 1px;
    overflow: hidden;
    clip-path: inset(50%);
  }
  p { max-width: 45ch; margin: 0; color: #e0cfdf; font-size: 0.89rem; line-height: 1.46; text-wrap: pretty; }
  .chat-open { min-height: 0; border-color: var(--line-strong); background: var(--surface); }
  .chat-open :global(.chat) {
    max-width: none;
    /* Stop growing at the normal window height so App's grow-to-fit
       resize doesn't itself make the conversation taller. */
    height: clamp(13rem, 46vh, 19rem);
    border: 0;
    box-shadow: none;
    border-radius: var(--r-lg) var(--r-lg) 0 0;
  }
  @container (max-width: 26rem) {
    .digits { font-size: calc(14cqi - 0.9rem); }
    .number { gap: 0.72rem; }
    .copy { padding-inline: 0.45rem; }
  }
  @container (max-width: 22rem) {
    .copy { font-size: 0; gap: 0; }
    .copy svg { width: 1.1rem; height: 1.1rem; }
  }
</style>
