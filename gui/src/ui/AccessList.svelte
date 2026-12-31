<script lang="ts">
  import { store } from "../store.svelte";
  import { grantScope } from "../types";
  import type { AccessRow, ApprovalScope, Grant } from "../types";

  const scopeLabel: Record<ApprovalScope, string> = {
    once: "This session only",
    three_hours: "Auto-approve for 3 hours",
    forever: "Auto-approve",
  };

  // The old footer paragraph, now behind the ? next to the title — hover for
  // the tooltip, tap to pin it open (touch has no hover).
  const HELP_TEXT =
    "Tap Chat to message a technician. Forget disconnects them and removes " +
    "their access right away. They'll have to ask you again next time.";
  let helpOpen = $state(false);
  // Put live connections above saved access, even when a session precedes its grant.
  const rows = $derived(store.accessRows.sort((a, b) => Number(!!b.live) - Number(!!a.live)));

  function remaining(g: Grant): string | null {
    if (g.expires_at == null) return null;
    const s = g.expires_at - store.now;
    if (s <= 0) return "expiring…";
    const h = Math.floor(s / 3600);
    const m = Math.floor((s % 3600) / 60);
    if (h > 0) return `${h}h ${m}m left`;
    if (m > 0) return `${m}m left`;
    return `${s}s left`;
  }

  function access(r: AccessRow): string {
    const control = r.grant ? r.grant.control : (r.live?.want_control ?? false);
    return control ? "View and control" : "View only";
  }

  type DotState = "live" | "connecting" | "off";
  function dotState(r: AccessRow): DotState {
    if (r.live?.state === "active") return "live";
    if (r.live?.state === "connecting") return "connecting";
    return "off";
  }
  const dotTitle: Record<DotState, string> = {
    live: "Connected right now",
    connecting: "Connecting…",
    off: "Not connected",
  };
</script>

<section class="access card" aria-labelledby="access-heading">
  <header class="head">
    <svg width="21" height="21" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <path d="M12 2 4 5v6c0 5 3.5 9 8 11 4.5-2 8-6 8-11V5Z"/><path d="m8.5 12 2.5 2.5 4.5-5"/>
    </svg>
    <h2 id="access-heading">Support access</h2>
    {#if rows.length > 0}
      <button
        class="help"
        title={HELP_TEXT}
        aria-label="How this list works"
        aria-expanded={helpOpen}
        onclick={() => (helpOpen = !helpOpen)}
      >?</button>
    {/if}
  </header>
  {#if rows.length > 0}
    {#if helpOpen}
      <p class="help-pop">{HELP_TEXT}</p>
    {/if}
    <ul>
      {#each rows as r (r.key)}
        {@const dot = dotState(r)}
        <li>
          <div class="info">
            <div class="who">
              <span class="dot {dot}" role="img" title={dotTitle[dot]} aria-label={dotTitle[dot]}></span>
              <span class="agent-name">{r.agent_name}</span>
            </div>
            <span class="meta">
              {r.grant ? scopeLabel[grantScope(r.grant)] : scopeLabel.once} · {access(r)}
              {#if r.grant && remaining(r.grant)}
                <span class="chip warn">{remaining(r.grant)}</span>
              {/if}
            </span>
            {#if r.viewing?.screen && store.activeChatPeer !== r.key}
              <span class="chip ok viewing">
                {r.viewing.control ? "Controlling your screen" : "Viewing your screen"}
              </span>
            {/if}
          </div>
          <div class="side">
            {#if store.activeChatPeer !== r.key}
              <button
                class="btn small chat"
                onclick={() => store.openChat(r.technician)}
                title={`Chat with ${r.agent_name}`}
              >
                <svg class="chat-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
                  <path d="M21 11.5a8.38 8.38 0 0 1-.9 3.8 8.5 8.5 0 0 1-7.6 4.7 8.38 8.38 0 0 1-3.8-.9L3 21l1.9-5.7a8.38 8.38 0 0 1-.9-3.8 8.5 8.5 0 0 1 4.7-7.6 8.38 8.38 0 0 1 3.8-.9h.5a8.48 8.48 0 0 1 8 8v.5z" />
                </svg>
                Chat
                {#if store.chatUnreadFor(r.technician) > 0}
                  <span class="unread" aria-label={`${store.chatUnreadFor(r.technician)} unread`}>
                    {store.chatUnreadFor(r.technician)}
                  </span>
                {/if}
              </button>
            {/if}
            <button class="btn small danger" title="Disconnect and remove permission to reconnect" onclick={() => void store.forget(r.technician)}>
              {r.live ? "Disconnect & forget" : "Forget"}
            </button>
          </div>
        </li>
      {/each}
    </ul>
  {:else}
    <p class="empty">{store.online ? "No active sessions or saved approvals listed." : "Waiting for Critical Support to connect…"}</p>
  {/if}
</section>

<style>
  .access {
    width: 100%;
    padding: 1rem 1.13rem;
  }
  .empty { margin: 0; color: var(--ink-soft); font-size: 0.86rem; }
  .head {
    display: flex;
    align-items: center;
    gap: 0.5rem;
    margin: 0 0 0.5rem;
  }
  .head svg { color: #87dfc6; }
  h2 {
    margin: 0;
    line-height: 1.35;
    font-size: 1rem;
    flex: 1 1 auto;
  }
  /* The ? — a small round button that carries the old footer text as its
     tooltip, and pins it open on tap. */
  .help {
    flex: 0 0 auto;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    width: 1.5rem;
    height: 1.5rem;
    padding: 0;
    font-size: 0.85rem;
    font-weight: 700;
    color: var(--ink-soft);
    background: transparent;
    border: 1px solid var(--line);
    border-radius: var(--r-pill);
    cursor: pointer;
  }
  .help:hover,
  .help[aria-expanded="true"] {
    color: var(--ink);
    border-color: var(--line-strong);
    background: var(--surface-2);
  }
  .help-pop {
    margin: 0 0 0.7rem;
    padding: 0.55rem 0.7rem;
    font-size: 0.82rem;
    line-height: 1.45;
    color: var(--ink-soft);
    background: var(--surface-2);
    border: 1px solid var(--line);
    border-radius: var(--r-md);
  }
  ul {
    list-style: none;
    margin: 0;
    padding: 0;
    display: flex;
    flex-direction: column;
    gap: 0.5rem;
  }
  li {
    display: flex;
    align-items: center;
    gap: 0.55rem;
    padding-top: 0.55rem;
    border-top: 1px solid var(--line);
  }
  .info {
    flex: 1 1 auto;
    display: flex;
    flex-direction: column;
    gap: 0.3rem;
    min-width: 0;
  }
  .who {
    display: flex;
    align-items: center;
    gap: 0.55rem;
    min-width: 0;
  }
  .agent-name {
    font-weight: 600;
    font-size: 0.98rem;
    color: var(--ink);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  /* An actual button that says Chat — the speech bubble alone was invisible. */
  .btn.chat {
    flex: 0 0 auto;
    gap: 0.35rem;
    padding: 0.25rem 0.6rem;
    font-size: 0.8rem;
  }
  .chat-ico {
    width: 0.85rem;
    height: 0.85rem;
  }
  .unread {
    flex: 0 0 auto;
    min-width: 1.1rem;
    height: 1.1rem;
    padding: 0 0.3rem;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    font-size: 0.7rem;
    font-weight: 700;
    line-height: 1;
    color: var(--bg);
    background: var(--accent-ink);
    border-radius: var(--r-pill);
  }
  .meta {
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 0.4rem;
    font-size: 0.85rem;
    color: var(--ink-soft);
  }
  /* A chat can outlive screen sharing. Only the viewing event confirms it. */
  .chip.viewing {
    align-self: flex-start;
  }
  .side {
    flex: 0 0 auto;
    display: flex;
    align-items: center;
    gap: 0.4rem;
  }
  .side .btn { padding: 0.38rem 0.58rem; font-size: 0.79rem; }
  .side .danger { color: #ff9caa; }
  @container overview (max-width: 51rem) {
    .side { flex-direction: column; max-width: 7rem; }
  }
  .dot {
    flex: none;
    width: 0.5rem;
    height: 0.5rem;
    border-radius: 50%;
    background: transparent;
    border: 1px solid var(--line-strong);
  }
  .dot.live {
    background: var(--ok);
    border-color: var(--ok);
    box-shadow: 0 0 0 3px var(--ok-soft);
  }
  .dot.connecting {
    background: var(--warn);
    border-color: var(--warn);
    box-shadow: 0 0 0 3px var(--warn-soft);
    animation: connecting-pulse 1.4s ease-in-out infinite;
  }
  @keyframes connecting-pulse {
    50% {
      opacity: 0.45;
    }
  }
  @media (prefers-reduced-motion: reduce) {
    .dot.connecting {
      animation: none;
    }
  }
</style>
