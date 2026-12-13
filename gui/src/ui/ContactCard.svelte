<script lang="ts">
  import { openTiktok } from "../tauri";
</script>

<div class="contact" aria-label="CEC contact information">
  <div class="phone">
    <svg viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round" aria-hidden="true">
      <path d="M7 3H4a2 2 0 0 0-2 2c.8 9.3 7.7 16.2 17 17a2 2 0 0 0 2-2v-3l-5-2.5-2.5 2a16 16 0 0 1-6-6l2-2.5Z"/>
    </svg>
    <span>Call CEC</span>
    <strong>713.309.6361</strong>
  </div>
  <button onclick={() => openTiktok()} aria-label="Watch CEC on TikTok" title="tiktok.com/@criticalerrorcomputing">
    Watch on TikTok <span aria-hidden="true">↗</span>
  </button>
</div>

<style>
  .contact {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 0.35rem 0.85rem;
    padding: 0.6rem clamp(1rem, 4.7cqi, 1.55rem);
    border-top: 1px solid var(--line);
    border-radius: 0 0 var(--r-lg) var(--r-lg);
    background: color-mix(in oklab, var(--bg) 37%, transparent);
  }
  .phone { display: flex; align-items: center; gap: 0.45rem; }
  .phone svg { color: var(--accent-ink); }
  .phone span { color: var(--ink-soft); font-size: 0.78rem; }
  .phone strong { color: var(--ink); font-size: 0.91rem; font-variant-numeric: tabular-nums; }
  button {
    padding: 0.22rem 0;
    border: 0;
    background: transparent;
    color: var(--accent-ink);
    font-size: 0.78rem;
  }
  button:hover { text-decoration: underline; }
  button span { margin-left: 0.15rem; }
</style>
