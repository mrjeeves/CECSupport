<script lang="ts">
  import { onMount } from "svelte";
  import {
    downloadToolboxLog,
    onToolboxProgress,
    runToolboxAction,
    startToolboxSession,
    type LinuxToolboxTool,
    type ToolboxAction,
    type ToolboxSession,
    type ToolboxProgress,
  } from "../tauri";

  type Tool = {
    id: ToolboxAction;
    title: string;
    description: string;
    cta?: "Run" | "Open";
    persistent?: boolean;
  };

  type Job = {
    id: string;
    action: ToolboxAction;
    title: string;
    output: string;
    started: number;
    status: "running" | "complete" | "failed";
    persistent: boolean;
  };

  type ActivitySession = {
    id: string;
    startedAt: string;
    jobs: Job[];
    current: boolean;
  };

  const repairs: Tool[] = [
    { id: "sfc", title: "System File Checker", description: "Scan Windows system files and replace damaged copies.", persistent: true },
    { id: "dism", title: "Repair Windows image", description: "Check and repair the component store SFC relies on.", persistent: true },
    { id: "chkdsk", title: "Scan system drive", description: "Run the online, non-rebooting disk check.", persistent: true },
    { id: "flush_dns", title: "Flush DNS cache", description: "Clear stale local name-resolution entries.", persistent: true },
    { id: "disk_cleanup", title: "Disk Cleanup", description: "Open Windows Disk Cleanup to safely review removable files.", cta: "Open" },
  ];

  const consoles: Tool[] = [
    { id: "event_viewer", title: "Event Viewer", description: "Open Windows logs and recent errors." },
    { id: "device_manager", title: "Device Manager", description: "Inspect hardware and driver state." },
    { id: "services", title: "Services", description: "Inspect Windows background services." },
    { id: "system_information", title: "System Information", description: "Open the detailed hardware and OS summary." },
    { id: "task_manager", title: "Task Manager", description: "Open process and performance diagnostics." },
    { id: "windows_settings", title: "Windows Settings", description: "Open the main Windows Settings app." },
  ];

  const advancedTools: Tool[] = [
    { id: "control_panel", title: "Control Panel", description: "Open the original Windows Control Panel." },
    { id: "crucible_tests", title: "Crucible Tests", description: "Open the interactive administrator stress-test console." },
    { id: "registry_editor", title: "Registry Editor", description: "Inspect and edit the Windows registry." },
    { id: "disk_management", title: "Disk Management", description: "Manage disks, partitions, and drive letters." },
    { id: "computer_management", title: "Computer Management", description: "Open the combined Windows management console." },
    { id: "system_configuration", title: "System Configuration", description: "Change boot and service troubleshooting options." },
    { id: "windows_features", title: "Windows Features", description: "Turn optional Windows components on or off." },
    { id: "resource_monitor", title: "Resource Monitor", description: "Inspect detailed CPU, memory, disk, and network activity." },
    { id: "reliability_monitor", title: "Reliability Monitor", description: "Review the stability timeline, failures, and application crashes." },
  ];

  let platform = $state("");
  let linuxTools = $state<LinuxToolboxTool[]>([]);
  const isLinux = $derived(platform === "linux");
  const checks = $derived(isLinux ? linuxTools.filter((tool) => tool.group === "check") : repairs);
  const diagnostics = $derived(isLinux ? linuxTools.filter((tool) => tool.group === "diagnostic") : consoles);
  const advancedAvailable = $derived(isLinux ? linuxTools.filter((tool) => tool.group === "advanced") : advancedTools);
  let advanced = $state(false);
  let sessions = $state<ActivitySession[]>([]);
  let currentSessionId = $state("");
  let sessionError = $state("");
  let downloadNotice = $state("");
  let downloading = $state<string | null>(null);
  let now = $state(Date.now());
  let runSequence = 0;
  let progressReady: Promise<void> = Promise.resolve();
  let sessionReady: Promise<void> = Promise.resolve();
  const fadeTimers = new Map<string, number>();
  const MAX_PROGRESS_CHARS = 24_000;
  const TRANSIENT_VISIBLE_MS = 6_000;

  function allJobs(): Job[] {
    return sessions.flatMap((session) => session.jobs);
  }

  function visibleSessions(): ActivitySession[] {
    return sessions.filter((session) => session.jobs.length > 0);
  }

  function storedJobs(session: ActivitySession): Job[] {
    return session.jobs.filter((job) => job.persistent && job.status !== "running");
  }

  function hasStoredOutput(): boolean {
    return sessions.some((session) => storedJobs(session).length > 0);
  }

  function historySession(session: ToolboxSession, currentId: string): ActivitySession {
    return {
      id: session.id,
      startedAt: session.startedAt,
      current: session.id === currentId,
      jobs: [...session.entries].reverse().map((entry) => ({
        id: entry.id,
        action: entry.action,
        title: entry.label,
        output: entry.output,
        started: Date.parse(entry.startedAt) || Date.now(),
        status: entry.status,
        persistent: true,
      })),
    };
  }

  function running(action: ToolboxAction): boolean {
    return allJobs().some((job) => job.action === action && job.status === "running");
  }

  function appendOutput(current: string, chunk: string): string {
    const combined = current ? `${current}\n${chunk}` : chunk;
    if (combined.length <= MAX_PROGRESS_CHARS) return combined;
    return `... earlier output trimmed ...\n${combined.slice(-MAX_PROGRESS_CHARS)}`;
  }

  function updateJob(id: string, update: (job: Job) => Job): void {
    sessions = sessions.map((session) => ({
      ...session,
      jobs: session.jobs.map((job) => (job.id === id ? update(job) : job)),
    }));
  }

  function removeJob(id: string): void {
    sessions = sessions.map((session) => ({
      ...session,
      jobs: session.jobs.filter((job) => job.id !== id),
    }));
    const timer = fadeTimers.get(id);
    if (timer !== undefined) window.clearTimeout(timer);
    fadeTimers.delete(id);
  }

  function fadeTransientJob(id: string): void {
    const prior = fadeTimers.get(id);
    if (prior !== undefined) window.clearTimeout(prior);
    fadeTimers.set(id, window.setTimeout(() => removeJob(id), TRANSIENT_VISIBLE_MS));
  }

  function followOutput(node: HTMLElement, _value: string) {
    const scrollToEnd = () => {
      node.scrollTop = node.scrollHeight;
    };
    requestAnimationFrame(scrollToEnd);
    return {
      update(_next: string) {
        requestAnimationFrame(scrollToEnd);
      },
    };
  }

  function receiveProgress(progress: ToolboxProgress): void {
    updateJob(progress.runId, (job) => ({
      ...job,
      output: appendOutput(
        job.output,
        progress.stream === "stderr" ? `Warning: ${progress.chunk}` : progress.chunk,
      ),
    }));
  }

  function elapsed(job: Job): string {
    const seconds = Math.max(0, Math.floor((now - job.started) / 1000));
    if (seconds < 60) return `${seconds}s`;
    return `${Math.floor(seconds / 60)}m ${seconds % 60}s`;
  }

  function sessionTitle(session: ActivitySession): string {
    if (session.current) return "This session";
    return "Earlier session";
  }

  async function downloadLog(sessionId?: string): Promise<void> {
    const key = sessionId ?? "all";
    if (downloading) return;
    downloading = key;
    downloadNotice = "";
    try {
      const result = await downloadToolboxLog(sessionId);
      downloadNotice = `Saved ${result.filename} to ${result.path}`;
    } catch (error) {
      downloadNotice = error instanceof Error ? error.message : String(error);
    } finally {
      downloading = null;
    }
  }

  onMount(() => {
    let disposed = false;
    let stopProgress: (() => void) | null = null;
    sessionReady = startToolboxSession()
      .then((history) => {
        platform = history.platform;
        linuxTools = history.linuxTools;
        currentSessionId = history.currentSessionId;
        sessions = history.sessions.map((session) => historySession(session, currentSessionId));
      })
      .catch((error) => {
        sessionError = error instanceof Error ? error.message : String(error);
      });
    progressReady = onToolboxProgress(receiveProgress)
      .then((stop) => {
        if (disposed) stop();
        else stopProgress = stop;
      })
      .catch(() => {});
    const ticker = window.setInterval(() => (now = Date.now()), 1000);
    return () => {
      disposed = true;
      stopProgress?.();
      for (const timer of fadeTimers.values()) window.clearTimeout(timer);
      fadeTimers.clear();
      window.clearInterval(ticker);
    };
  });

  async function run(tool: Tool): Promise<void> {
    await sessionReady;
    if (!currentSessionId || running(tool.id)) return;
    const runId = `${tool.id}-${Date.now()}-${++runSequence}`;
    sessions = sessions.map((session) => session.id === currentSessionId
      ? {
          ...session,
          jobs: [
            {
              id: runId,
              action: tool.id,
              title: tool.title,
              output: "",
              started: Date.now(),
              status: "running",
              persistent: tool.persistent ?? false,
            },
            ...session.jobs,
          ],
        }
      : session);
    await progressReady;
    try {
      const result = await runToolboxAction(tool.id, runId, currentSessionId);
      updateJob(runId, (job) => ({
        ...job,
        status: "complete",
        output: job.output || result.output || `${tool.title} completed.`,
        persistent: result.persistent,
      }));
      if (!result.persistent) fadeTransientJob(runId);
    } catch (error) {
      const detail = error instanceof Error ? error.message : String(error);
      updateJob(runId, (job) => ({
        ...job,
        status: "failed",
        output: detail || job.output,
        persistent: true,
      }));
    }
  }
</script>

{#snippet toolGrid(tools: Tool[], variant: "repair" | "diagnostic" | "advanced")}
  <div class="grid">
    {#each tools as tool (tool.id)}
      {@const cta = tool.cta ?? (variant === "repair" ? "Run" : "Open")}
      <button
        class="tool"
        class:repair={variant === "repair"}
        class:advanced-tool={variant === "advanced"}
        disabled={running(tool.id)}
        onclick={() => void run(tool)}
      >
        <span class="tool-icon" aria-hidden="true">{variant === "advanced" ? "!" : variant === "repair" || cta === "Run" ? "✓" : "↗"}</span>
        <span class="tool-copy">
          <strong>{tool.title}</strong>
          <small>{tool.description}</small>
        </span>
        <span class="run-label">{running(tool.id) ? "Running…" : cta}</span>
      </button>
    {/each}
  </div>
{/snippet}

<div class="toolbox-shell">
  <header>
    <span class="header-mark" aria-hidden="true">
      <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
        <path d="M14.7 6.3a4 4 0 0 0-5 5L3 18l3 3 6.7-6.7a4 4 0 0 0 5-5l-2.4 2.4-3-3 2.4-2.4z" />
      </svg>
    </span>
    <span>
      <h1>Toolbox</h1>
      <p>Run system checks and open local diagnostic tools.</p>
    </span>
  </header>

  <div class="toolbox-workspace" class:has-progress={visibleSessions().length > 0 || !!sessionError}>
    <main>
      {#if platform === "windows" || isLinux}
        {#if checks.length > 0}
          <section aria-labelledby="repair-title">
            <div class="section-heading">
              <h2 id="repair-title">Check & repair</h2>
              {#if !isLinux}<span>Safe checks and Windows cleanup tools</span>{/if}
            </div>
            {@render toolGrid(checks, "repair")}
          </section>
        {/if}

        {#if diagnostics.length > 0}
          <section aria-labelledby="console-title">
            <div class="section-heading">
              <h2 id="console-title">{isLinux ? "Linux diagnostics" : "Windows tools"}</h2>
              {#if !isLinux}<span>Open familiar diagnostics directly</span>{/if}
            </div>
            {@render toolGrid(diagnostics, "diagnostic")}
          </section>
        {/if}

        {#if advanced && advancedAvailable.length > 0}
          <section class="advanced" aria-labelledby="advanced-title">
            <div class="section-heading">
              <h2 id="advanced-title">{isLinux ? "Advanced Linux tools" : "Advanced Windows tools"}</h2>
              {#if !isLinux}<span>These tools can change system configuration</span>{/if}
            </div>
            {@render toolGrid(advancedAvailable, "advanced")}
          </section>
        {/if}

        {#if advancedAvailable.length > 0}
          <div class="mode-row">
            <div class="mode-group" role="group" aria-label="Toolbox mode">
              <button
                class:active={advanced}
                aria-pressed={advanced}
                onclick={() => (advanced = !advanced)}
              >{advanced ? "Hide Advanced" : "Show Advanced"}</button>
            </div>
          </div>
        {/if}
      {:else if platform}
        <p>The Toolbox is available on Windows and Linux.</p>
      {:else if !sessionError}
        <p role="status">Loading tools…</p>
      {/if}
    </main>

    {#if visibleSessions().length || sessionError}
      <aside class="progress-panel" aria-label="Toolbox activity">
        <div class="progress-heading">
          <span>
            <h2>Activity</h2>
            <small>{downloadNotice || "Toolbox history and live output"}</small>
          </span>
          <span class="progress-actions">
            {#if hasStoredOutput()}
              <button
                class="download-button"
                disabled={downloading !== null}
                onclick={() => void downloadLog()}
              >{downloading === "all" ? "Saving…" : "Download all"}</button>
            {/if}
            <span class="job-count">{allJobs().length}</span>
          </span>
        </div>
        <div class="progress-list" aria-label="Toolbox task progress" aria-live="polite">
          {#if sessionError}
            <article class="status failed">
              <span class="status-dot" aria-hidden="true"></span>
              <div class="status-body">
                <div class="status-head"><strong>Toolbox history unavailable</strong></div>
                <pre>{sessionError}</pre>
              </div>
            </article>
          {/if}
          {#each visibleSessions() as session (session.id)}
            <section class="activity-session" aria-label={sessionTitle(session)}>
              <div class="session-heading">
                <span>
                  <strong>{sessionTitle(session)}</strong>
                  <small>{session.startedAt ? new Date(session.startedAt).toLocaleString() : ""}</small>
                </span>
                {#if storedJobs(session).length}
                  <button
                    class="download-button"
                    disabled={downloading !== null}
                    onclick={() => void downloadLog(session.id)}
                  >{downloading === session.id ? "Saving…" : "Download .log"}</button>
                {/if}
              </div>
              {#each session.jobs as job (job.id)}
                <article
                  class="status"
                  class:running={job.status === "running"}
                  class:failed={job.status === "failed"}
                  class:transient-complete={!job.persistent && job.status !== "running"}
                >
                  <span class="status-dot" aria-hidden="true"></span>
                  <div class="status-body">
                    <div class="status-head">
                      <strong>{job.title}</strong>
                      <span>{job.status === "running" ? `Running · ${elapsed(job)}` : job.status === "failed" ? "Failed" : "Complete"}</span>
                    </div>
                    <pre use:followOutput={`${job.status}:${job.output}`}>{job.output || `${job.title} is starting…`}</pre>
                  </div>
                </article>
              {/each}
            </section>
          {/each}
        </div>
      </aside>
    {/if}
  </div>
</div>

<style>
  .toolbox-shell {
    height: calc(100vh - var(--title-inset, 0px));
    height: calc(100dvh - var(--title-inset, 0px));
    display: grid;
    grid-template-rows: auto minmax(0, 1fr);
    overflow: hidden;
    background:
      radial-gradient(circle at 12% -8%, color-mix(in oklch, var(--accent) 12%, transparent), transparent 30rem),
      var(--bg);
  }
  header {
    display: flex;
    align-items: center;
    gap: 0.72rem;
    padding: 0.72rem 1rem;
    border-bottom: 1px solid var(--line);
    background: color-mix(in oklch, var(--surface) 94%, transparent);
  }
  .header-mark {
    width: 2.35rem;
    height: 2.35rem;
    display: grid;
    place-items: center;
    border-radius: 0.8rem;
    color: var(--accent-ink);
    background: var(--accent-soft);
    border: 1px solid color-mix(in oklch, var(--accent) 40%, var(--line));
  }
  .header-mark svg { width: 1.3rem; height: 1.3rem; }
  h1 { margin: 0; font-size: 1.15rem; }
  header p { margin: 0.1rem 0 0; color: var(--ink-soft); font-size: 0.78rem; }
  .toolbox-workspace {
    min-width: 0;
    min-height: 0;
    display: grid;
    grid-template-columns: minmax(0, 1fr);
    overflow: hidden;
    transition: grid-template-columns 160ms ease-out;
  }
  .toolbox-workspace.has-progress {
    grid-template-columns: minmax(0, 1fr) clamp(20rem, 32vw, 25rem);
  }
  main {
    min-width: 0;
    width: min(100%, 76rem);
    height: 100%;
    box-sizing: border-box;
    margin: 0 auto;
    padding: 0.85rem 1rem;
    display: grid;
    align-content: start;
    gap: 0.9rem;
    overflow-y: auto;
    overscroll-behavior: contain;
  }
  section { display: grid; gap: 0.48rem; }
  .mode-row {
    display: flex;
    justify-content: flex-end;
    padding-top: 0.55rem;
    border-top: 1px solid var(--line);
  }
  .mode-group {
    display: inline-flex;
    padding: 0.22rem;
    border: 1px solid var(--line);
    border-radius: 0.72rem;
    background: var(--surface);
    box-shadow: var(--shadow-sm);
  }
  .mode-group button {
    min-width: 8.3rem;
    padding: 0.48rem 0.74rem;
    border: 1px solid transparent;
    border-radius: 0.52rem;
    color: var(--ink-soft);
    background: transparent;
    font: inherit;
    font-size: 0.76rem;
    font-weight: 750;
  }
  .mode-group button:hover { color: var(--ink); background: var(--surface-2); }
  .mode-group button.active {
    color: var(--danger);
    border-color: color-mix(in oklch, var(--danger) 35%, var(--line));
    background: color-mix(in oklch, var(--danger) 10%, var(--surface));
  }
  .section-heading {
    display: flex;
    align-items: baseline;
    justify-content: space-between;
    gap: 1rem;
    padding: 0 0.15rem;
  }
  h2 { margin: 0; font-size: 0.88rem; text-transform: uppercase; letter-spacing: 0.055em; }
  .section-heading span { color: var(--ink-faint); font-size: 0.7rem; }
  .grid { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 0.52rem; }
  .tool {
    min-width: 0;
    min-height: 4.35rem;
    padding: 0.65rem;
    display: grid;
    grid-template-columns: auto minmax(0, 1fr) auto;
    align-items: center;
    gap: 0.58rem;
    text-align: left;
    color: var(--ink);
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: var(--r-md);
    box-shadow: var(--shadow-sm);
    transition: transform 0.08s ease, border-color 0.12s ease, background 0.12s ease;
  }
  .tool:hover:not(:disabled) { background: var(--surface-2); border-color: var(--line-strong); transform: translateY(-1px); }
  .tool:active:not(:disabled) { transform: translateY(1px); }
  .tool:disabled { cursor: default; opacity: 0.58; }
  .tool-icon {
    width: 1.8rem;
    height: 1.8rem;
    display: grid;
    place-items: center;
    border-radius: 0.6rem;
    background: var(--surface-2);
    color: var(--ink-soft);
    font-weight: 800;
  }
  .repair .tool-icon { color: var(--ok); background: var(--ok-soft); }
  .advanced { padding-top: 0.2rem; border-top: 1px solid var(--line); }
  .advanced-tool .tool-icon {
    color: var(--danger);
    background: color-mix(in oklch, var(--danger) 12%, var(--surface-2));
  }
  .tool-copy { min-width: 0; display: grid; gap: 0.14rem; }
  .tool-copy strong { font-size: 0.84rem; }
  .tool-copy small { color: var(--ink-soft); line-height: 1.28; font-size: 0.68rem; }
  .run-label { color: var(--accent-ink); font-size: 0.7rem; font-weight: 700; }
  .progress-panel {
    min-width: 0;
    min-height: 0;
    padding: 0.85rem;
    display: grid;
    grid-template-rows: auto minmax(0, 1fr);
    gap: 0.72rem;
    overflow: hidden;
    border-left: 1px solid var(--line);
    background: color-mix(in oklch, var(--surface) 96%, var(--accent));
    box-shadow: -0.8rem 0 2rem color-mix(in oklch, var(--ink) 8%, transparent);
    animation: panel-in 160ms ease-out;
  }
  .progress-heading {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 0.75rem;
    padding: 0.05rem 0.1rem 0.62rem;
    border-bottom: 1px solid var(--line);
  }
  .progress-heading > span:first-child { min-width: 0; display: grid; gap: 0.12rem; }
  .progress-heading small { color: var(--ink-faint); font-size: 0.7rem; overflow-wrap: anywhere; }
  .progress-actions { display: flex; align-items: center; gap: 0.42rem; flex-shrink: 0; }
  .download-button {
    padding: 0.38rem 0.52rem;
    border: 1px solid var(--line);
    border-radius: 0.5rem;
    color: var(--accent-ink);
    background: var(--surface);
    font: inherit;
    font-size: 0.66rem;
    font-weight: 750;
  }
  .download-button:hover:not(:disabled) { border-color: var(--line-strong); background: var(--surface-2); }
  .download-button:disabled { color: var(--ink-faint); cursor: default; opacity: 0.62; }
  .job-count {
    min-width: 1.6rem;
    height: 1.6rem;
    padding: 0 0.35rem;
    display: grid;
    place-items: center;
    box-sizing: border-box;
    border-radius: 999px;
    color: var(--accent-ink);
    background: var(--accent-soft);
    font-size: 0.7rem;
    font-weight: 800;
  }
  .progress-list {
    min-height: 0;
    display: grid;
    align-content: start;
    gap: 0.58rem;
    overflow-y: auto;
    overscroll-behavior: contain;
    padding: 0.05rem 0.2rem 0.4rem 0.05rem;
    scrollbar-gutter: stable;
  }
  .activity-session {
    padding: 0.12rem 0 0.7rem;
    border-bottom: 1px solid var(--line);
  }
  .activity-session:last-child { border-bottom: 0; }
  .session-heading {
    min-width: 0;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 0.7rem;
    padding: 0 0.1rem 0.08rem;
  }
  .session-heading > span { min-width: 0; display: grid; gap: 0.08rem; }
  .session-heading strong { font-size: 0.76rem; }
  .session-heading small { color: var(--ink-faint); font-size: 0.66rem; }
  .status {
    display: grid;
    grid-template-columns: auto minmax(0, 1fr);
    align-items: start;
    gap: 0.7rem;
    padding: 0.68rem 0.8rem;
    border: 1px solid color-mix(in oklch, var(--ok) 45%, var(--line));
    border-radius: var(--r-md);
    background: color-mix(in oklch, var(--surface) 96%, var(--ok));
    box-shadow: var(--shadow-md);
  }
  .status.failed { border-color: color-mix(in oklch, var(--danger) 48%, var(--line)); }
  .status-dot { width: 0.55rem; height: 0.55rem; margin-top: 0.35rem; border-radius: 50%; background: var(--ok); }
  .status.running .status-dot { background: var(--accent); animation: progress-pulse 1.1s ease-in-out infinite; }
  .failed .status-dot { background: var(--danger); }
  .status-body { min-width: 0; display: grid; gap: 0.3rem; }
  .status-head { display: flex; justify-content: space-between; gap: 0.8rem; font-size: 0.77rem; }
  .status-head span { color: var(--ink-faint); font-size: 0.7rem; white-space: nowrap; }
  pre {
    margin: 0;
    max-height: clamp(9rem, 26vh, 15rem);
    padding: 0.62rem 0.7rem;
    box-sizing: border-box;
    overflow: auto;
    overscroll-behavior: contain;
    white-space: pre-wrap;
    overflow-wrap: anywhere;
    border: 1px solid var(--line);
    border-radius: 0.55rem;
    background: var(--bg);
    font: 0.72rem/1.52 var(--mono);
    color: var(--ink-soft);
    scrollbar-gutter: stable;
  }
  .transient-complete { animation: transient-fade 6s ease forwards; }
  @keyframes panel-in { from { opacity: 0; transform: translateX(1rem); } }
  @keyframes progress-pulse { 50% { opacity: 0.38; transform: scale(0.78); } }
  @keyframes transient-fade {
    0%, 62% { opacity: 1; transform: translateX(0); }
    100% { opacity: 0; transform: translateX(0.5rem); }
  }
  @media (max-width: 1100px) {
    .toolbox-workspace.has-progress .grid { grid-template-columns: repeat(2, minmax(0, 1fr)); }
  }
  @media (max-width: 850px) {
    .grid { grid-template-columns: repeat(2, minmax(0, 1fr)); }
    .toolbox-workspace.has-progress {
      grid-template-columns: minmax(0, 1fr) minmax(17rem, 42vw);
    }
    .toolbox-workspace.has-progress .grid { grid-template-columns: 1fr; }
  }
  @media (max-width: 620px) {
    .grid { grid-template-columns: 1fr; }
    .section-heading { align-items: flex-start; flex-direction: column; gap: 0.2rem; }
  }
</style>
