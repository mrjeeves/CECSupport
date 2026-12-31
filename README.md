# Critical Support

[Windows docking, tabs and local build checks](docs/CEC-WORKSPACE.md)

**Remote help by support number from Critical Error Computing** — a tiny, calm app a
customer runs so a CEC technician can view and control their screen to fix
things, like AnyDesk, but over a private peer-to-peer mesh with **no central
server** holding a directory or the session, and with access the customer
grants and can revoke at any time.

This repo is the **customer-facing client** for Windows and Linux. Get the
desktop installers and Linux terminal commands on the
[Critical Support download page](https://support.cec.direct/#download). The remote-control
engine, the technician's app, and the shared CEC crates live in
[AllMyStuff](https://github.com/mrjeeves/AllMyStuff); the peer-to-peer substrate
is [MyOwnMesh](https://github.com/mrjeeves/MyOwnMesh). See
[`ARCHITECTURE.md`](ARCHITECTURE.md) and [`docs/`](docs/) for the full picture.
Linux build targets, release order, and desktop runtime checks are in
[`docs/LINUX-SUPPORT.md`](docs/LINUX-SUPPORT.md).

## What the customer sees

1. **Their support number.** The start screen prominently shows the nine-digit
   number with one-tap copy. Share it with a technician, who enters it in
   AllMyStuff to request a connection.
2. **Reachable while running.** The app announces in the Silent support directory
   and hosts its isolated session room. Discovery never grants screen or input
   access; the customer must approve the incoming request.
3. **KVM support.** An attached KVM shows its own support number and incoming
   requests in its card. Approve a named technician for three hours or decline.
   The same decision is available in the KVM web UI and AllMyStuff.
4. **Approve or deny.** When a technician dials in, a modal appears:
   "**‹Agent Name› is trying to connect to your computer**", with the 6-digit
   verification code to check against what the technician reads out, and three
   choices — **Approve Once**, **Auto-Approve for 3 hours**, **Auto-Approve
   Forever** — plus **Deny**. The app brings its window to the foreground once
   for each new request so the customer sees that a decision is waiting, but it
   does not repeatedly steal focus. (These map to `ApprovalScope::Once` /
   `ThreeHours` / `Forever` in `allmystuff-cec-consent`.)
5. **While connected**, the "Who can connect to your computer" list carries the
   live state: each technician row shows a status dot (connected / connecting /
   not connected) and, while a session is active, a green "Viewing your screen"
   (or "Controlling your screen") chip that pulses gently next to the grant's
   countdown. Each row has one kill-switch — **Forget** — which disconnects any
   live session *and* revokes standing access in the same tap, immediately.
6. **Tabbed Settings.** General holds the friendly computer name and the
   **Use system title bars** option. Critical Support, Toolbox and Performance put
   window controls in their headers by default. To restore separate title bars,
   select that option, then quit and reopen Critical Support. Startup controls
   the grant-scoped autostart policy (`while_granted`, `always`, or `off`) and
   background-window behavior. Updates shows the running and pinned versions
   of Critical Support, AllMyStuff Serve, MyOwnMesh Serve, AMSTerm, Crucible, and any
   installed service payload. Every row has its own Update or Repair action, so
   an older shared backend cannot hide behind a current GUI version.
7. **Toolbox.** Run local checks and repairs, open desktop diagnostics, and
   review results. On Windows, Toolbox can request administrator access for
   individual tools or **Fix All**. On Linux, the Toolbox shows the available
   system, storage, networking, and desktop tools.

Critical Support is **customer-only**. Technicians use AllMyStuff to dial
the support number. PINs and recovery files are never part of that exchange.

## Security and recovery

Open **Security & PINs** on Overview or **Settings → Security → Open Security**.
Critical Support includes the AllMyStuff Security window. It works without
installing the full AllMyStuff desktop app.

* **Device or Fleet PIN** protects Security and can also lock the app after
  inactivity. A standalone device uses its own settings until it joins a fleet.
  Review the lock setting before enabling it across a fleet. Services keep running.
* **Owner PIN** lets enrolled owners set approval rules, review requests and
  issue authenticator codes. Keep Security open to receive approval requests.
  A protected KVM claim or removal opens the authenticator before dispatch.
  Requests expire after two minutes. A separate technician request still
  needs the usual consent.
* **Manager PIN** is registered on one manager device for actions owners delegate.
  Limited devices do not gain management rights.

Support and AllMyStuff use the same node and fleet policy. Each app profile
keeps its own protected enrollment data. If the same device was enrolled
through another app, use that app to sign or arrange a new enrollment with
another owner. Keep an enrolled owner available throughout any change.

When setting a Device, Fleet or Owner PIN, choose **Continue to recovery file**.
For an optional second copy, check **Prepare an encrypted email backup after saving**.
Choose a new JSON filename in the save dialog. Support verifies the saved
file before activating the PIN. Cancelling leaves the previous settings intact.
Check the saved lock setting separately from the PIN status.

If you chose an email backup, use a separate passphrase
and keep it in a password manager. Open the saved draft in your mail app,
address it to yourself and send it. If drafts open read-only, attach the
encrypted ZIP manually. Support never sends mail. Extract the JSON with an
AES-compatible ZIP tool before recovery. Owner recovery requires an enrolled
owner device. Never share a recovery file, PIN or backup passphrase with a
technician.

## Hybrid post-quantum key exchange

This branch uses [AllMyStuff v0.6.30](https://github.com/mrjeeves/AllMyStuff/tree/v0.6.30)
and [MyOwnMesh v0.4.14](https://github.com/mrjeeves/MyOwnMesh/tree/v0.4.14).
On compatible desktop connections, MyOwnMesh combines X25519 and ML-KEM-768
in a TLS 1.3 handshake on the ordered WebRTC data channel. This helps protect
support messages against someone recording encrypted traffic now and trying
to decrypt it years later.

Check **Settings → Updates → MyOwnMesh Serve** on the customer computer.
**Current** shows the running version. **Pinned** shows the version this
build requests. Both endpoints need compatible runtimes. The version alone
cannot confirm which handshake a particular connection used.

Older peers can still connect using classical key exchange. Screen video
and audio use separate encryption. The [handshake](https://github.com/mrjeeves/MyOwnMesh/blob/v0.4.14/crates/myownmesh-protocol/src/hybrid.rs)
doesn't change support approvals or what a technician can access.

## How it's built (reuse, don't clobber)

The client is a thin shell over the **AllMyStuff node engine**, embedded in "CEC
client (customer) mode" and driven over the node control socket — exactly how
AllMyStuff's own GUI is a thin client of its node. It reuses three things from
AllMyStuff (git dependencies):

- `allmystuff-node` — the node engine + control socket.
- `allmystuff-cec-protocol` — the CEC wire contract, `SupportId`,
  `HELP_NETWORK_ID` (the shared support area), `ApprovalScope`.
- `allmystuff-cec-consent` — the three-choice consent store.

Plus its **own** OS-service installer, `crates/cec-support-service` (in this
repo), under its own service identity so installing the background service never
touches an AllMyStuff install on the same machine.

The client rides the **same per-machine stack** an AllMyStuff install runs —
one `myownmesh` daemon, one `allmystuff-serve`, shared control sockets, one
machine identity. It reuses a running node or brings the stack up itself, so it
works solo or side by side with AllMyStuff; per-session privacy comes from the
shared area being Silent and hub-mediated plus the customer's per-frame consent,
not from siloing the apps.

Native drive mapping follows that same split. The technician starts it from
the remote-control console in AllMyStuff; the authorized customer node supplies
or receives the selected folder through the shared node engine, and Windows
mounts it as a real drive letter. Critical Support deliberately has no second drive
browser or fake in-app mount surface: consent and connection state stay in this
customer UI, while the actual mapping lives in the node and the technician's
active console.

Clipboard and file-drop behavior follows the same versioned engine boundary:
the technician's AllMyStuff console owns the interaction, and the customer's
pinned AllMyStuff node receives the authenticated clipboard route. Text,
images, copied files, and drag-to-remote transfer are available when both ends
run an engine version that supports them; the Updates component table makes
that prerequisite visible and can request the pinned node update in place.

## Toolbox and privilege boundary

Open Toolbox normally. If a Windows scan or repair needs additional access,
choose **Request administrator access** and approve the Windows prompt.
This installs or repairs the Critical Support background service, which starts
with Windows. Toolbox checks the connection and continues the selected
action. Cancelling leaves it unstarted. When **Fix All** has checks it can
run without administrator access, you can choose **Run available checks only**.

If AllMyStuff is already providing the connection without administrator
access, quit AllMyStuff on that PC and choose **Try again** in Toolbox.
Critical Support leaves the other app's connection under its control.

The local AMS node selects commands from a fixed list and enforces access
for each action. Linux checks run as the signed-in user.

The AMS Toolbox requires the protected AllMyStuff Always On installation for
**Crucible Tests**. The Crucible row in Updates repairs the separate bundled
payload used by the legacy Toolbox.

## Installation

### Linux

We recommend the [terminal installer](https://support.cec.direct/#terminal-install)
for x86-64 and ARM64 desktops. Run this as your desktop user.

```sh
curl -fsSL https://support.cec.direct/install.sh | sh
```

The [installer script](https://support.cec.direct/install.sh) detects the
architecture and verifies the latest package's SHA-256 checksum. It uses APT
on Debian and Ubuntu. Elsewhere it installs a per-user AppImage, which needs
FUSE. Repeat the command to update.
See [Linux requirements and runtime checks](docs/LINUX-SUPPORT.md).

### Windows

For an optional branded Windows x64 setup, see the
[preview and build instructions](scripts/windows-setup/README.md).

Critical Support installs like any other app: the customer downloads the **installer
(`setup.exe`)** from [support.cec.direct](https://support.cec.direct) and
double-clicks it. **No terminal, no separate downloads, nothing to piece
together.** The supported Windows installer is the Tauri NSIS `setup.exe`,
whose hooks provision the privileged host. It ships the `allmystuff-serve` node
and the `myownmesh` daemon **inside it** as sidecars (`externalBin` in
`tauri.conf.json`) — one package with
everything the client needs.

**Reuse, don't clobber** happens at *runtime*, not install time: when the client
comes up it reuses an already-installed AllMyStuff node/daemon if one is present
and new enough, and falls back to its own bundled copies otherwise. The release
build stages the pinned versions into the bundle — the versions pinned in
`.myownmesh-rev` / `.allmystuff-rev`, which match the `tag = "…"` git deps in
`gui/src-tauri/Cargo.toml`.

## The node-control contract the client drives

The CEC session lifecycle uses these commands on the node's control socket (a
sibling agent implements them on the AllMyStuff node):

| Command | Args | Result |
|---|---|---|
| `cec_status` | `{}` | `{ number, network_id, role }` |
| `cec_online` | `{}` | `{ number }` (join the shared support area at bring-up) |
| `cec_pending` | `{}` | `[{ tech, agent_name, want_control, session_id, verification_code }]` |
| `cec_approve` | `{ tech, scope, session_id, want_control }` | — (`scope` ∈ `once`\|`three_hours`\|`forever`) |
| `cec_deny` | `{ tech, session_id }` | — |
| `cec_revoke` | `{ tech }` | — |
| `cec_grants` | `{}` | active grants |
| `cec_forget_node` | `{ node }` | — |
| `cec_set_label` | `{ label }` | — (friendly-name helper, beyond the core dial/approve contract) |

Events re-emitted onto the Tauri bus for the UI:
`cec://request { tech, agent_name, want_control, session_id, verification_code }`
(drives the modal), `cec://session { session_id, state }` (the access list's
live dot + "viewing your screen" chip), and `cec://grants { grants }` (the
access list).

The background service is handled by `cec-support-service` directly (not the
node), via the `service_*` Tauri commands.

Component reconciliation also uses the shared node contract: `node_version`
and `mesh_status` report what is actually running, while `request_update`
asks the existing AllMyStuff node to reach at least Critical Support's pin. That is
deliberately a request to the owning process rather than Critical Support silently
replacing another app's live backend.

## Repository layout

```
CECSupport/
├── Justfile                        one-command ops (`just setup` / `dev` / `check` / `release`)
├── Cargo.toml                      light root workspace (service, updater, Wi-Fi)
├── crates/cec-support-service/     the client's OWN OS-service installer
├── gui/                            Tauri + Svelte 5 client (its own workspace)
│   ├── package.json, vite.config.ts, tsconfig.json, svelte.config.js
│   ├── src/                        App.svelte, tabbed Settings, Toolbox window, store, components
│   └── src-tauri/                  Cargo.toml (pinned git deps), main.rs, tauri.conf.json
├── scripts/bump-version.sh         version bump used by `just release`
├── .allmystuff-rev / .myownmesh-rev / .crucible-rev   pinned bundled components
├── .github/workflows/             CI checks + Windows/Linux release bundles
├── ARCHITECTURE.md · docs/         design + roadmap
```

## Build & run

The `Justfile` wraps all of this — the same recipe set as AllMyStuff, minus the
node-workspace bits it doesn't have. Install [`just`](https://just.systems) and:

```sh
just setup     # front-end deps (+ the Tauri prerequisites to install)
just dev       # run the app with hot reload
just check     # light Rust workspace + GUI frontend checks
just release 0.2.0   # bump versions, commit, push, tag
```

The individual commands, if you'd rather not use `just`:

**Frontend:**

```sh
cd gui
pnpm install
pnpm test      # consent-flow regressions against the compiled Svelte store
pnpm check     # svelte-check — 0 errors
pnpm build     # vite production build → gui/dist
pnpm dev       # browser preview (degrades gracefully with a demo, no backend)
```

**Light Rust workspace:**

```sh
cargo test --workspace   # service, updater, and Wi-Fi crates
```

**The full desktop app** (`gui/src-tauri`) needs the published AllMyStuff pin
and the Tauri/media toolchain. On Windows, put native Perl (such as Strawberry
Perl) on the build PATH for SQLCipher's bundled OpenSSL build. On Ubuntu,
`just linux-deps` installs the native
build packages used by the Linux pipeline; Rust, Node 22, and the pinned pnpm
version must also be installed. Then:

```sh
just dev             # development app
just gui-backend     # backend fmt, clippy, and tests
just gui-build       # bundle with required, verified sidecars
```

The single `cec-support` binary is both the app and its CLI:

```sh
cec-support                   # open the app (what a customer runs)
cec-support run --service     # headless agent — what the OS service runs
cec-support service install   # keep it connected across reboots
cec-support id                # print this computer's support number
cec-support --version
```

## Build coverage

| Piece | Validation | Requirements |
|---|---|---|
| `gui/` frontend | Tests, typecheck, and production build in CI | Node + pnpm |
| Root Rust workspace | Format, clippy, and tests on Linux, macOS, Windows | Rust; no webview/media stack |
| Linux desktop backend and bundles | Native CI/release jobs on x86_64 and aarch64 | Published, matching AllMyStuff pin/lock and Linux native dependencies |

Compilation and bundle creation do not exercise a desktop session, capture,
input injection, or consent. See the [Linux acceptance checklist](docs/LINUX-SUPPORT.md#runtime-acceptance)
for the remaining support gate.

## License

MIT — see [`LICENSE`](LICENSE).
