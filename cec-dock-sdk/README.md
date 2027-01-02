# Critical Docking System for Windows

This directory contains the Windows x64 source for the CDS generation 6 review build. It builds independently of the Support client. Adding this directory does not link a library into Support, change its installer, or enable a new update channel.

## Build

Run these commands from this directory in PowerShell with CMake 3.20 or later, Visual Studio 2022 Desktop development with C++ and a Windows SDK.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCEC_DOCK_TEST=ON
cmake --build build --config Release --parallel 3
Get-FileHash build/Release/CECWorkspace.dll -Algorithm SHA256
ctest --test-dir build -C Release --output-on-failure --timeout 120
```

This build changes the workspace DLL. The [generation 5 source](https://github.com/criticalerrorgamesdev/CECSupport/tree/d9e31945fa10941a4bb1764fd10c5e14e28dba86/cec-dock-sdk) reproduces the previous release. The build generates `build/pin/Release/WorkspacePin.h` from the local DLL. The public generation 5 receipt in `package-shared.cjs` intentionally rejects this new image. Distribution requires a matching signed generation 6 receipt. Keep the original file bytes, including line endings of embedded resources and shared update scripts.

The optional tests use hidden Windows fixtures. Run them in an interactive Windows session with access to a private desktop. No installed CEC products are required. The following offline checks use Node.js 24 and its built-in modules.

```powershell
New-Item -ItemType Directory -Force work | Out-Null
node marketplace/generate.cjs --check
node test/workspace-hosts.cjs
node test/workspace-session.cjs
node --test test/catalog.cjs test/marketplace.cjs
```

## Shared update indicators

The host that owns an offer publishes its stage and a one-use action token on its window. Each visible frame reads those owners by product ID. The sidebar, compact rail, top tabs, Applications drawer and **Update all** use the same eligibility rules. Selecting another app rebuilds the frame before the switch. The frame does not persist update decisions or run a second feed check.

An installed shortcut can show an offer from a running standalone owner. An installation alone cannot supply an offer. A queued or busy owner shows progress and leaves the actionable count. The batch button appears in the drawer and expanded sidebar when at least two distinct apps can act. Changing the offer, moving its owner to another group or closing it invalidates a pending click. Consent, channel choice and restart checks stay with the owning app.

Run `ctest --test-dir build -C Release -R "tray-(shared-updates|update-all)" --output-on-failure` for the focused regression tests. They use inert callbacks and hidden windows.

## Opening an installed companion

A registered host can use two optional connector exports after `CecDockAttach` and `CecMarketplaceAttach`. Call them on the UI thread that owns the attached main window. Pass a numeric ID from the [compiled registry](CECProducts.inc). A catalog listing alone cannot authorize a launch.

| Call | Result |
| --- | --- |
| `int WINAPI CecMarketplaceInGroup(HWND root, DWORD productId)` | Returns 1 for a live group member, 0 for an absent member, and −1 when the query is unavailable or the ID is unknown. It does not report installation status. |
| `BOOL WINAPI CecMarketplaceOpenInstalled(HWND root, DWORD productId)` | Returns true if CDS accepted the selection or launch request. A new process may still fail to join. |

Use the open call only in response to an explicit user action in the foreground app. For example, Studio can ask CDS to select Sound using product ID 5. A live peer follows the drawer's switching path. An installed app that is closed uses the same fixed executable path, startup claim and timeout cleanup as a drawer click. The call refuses a missing product, self-selection, an inactive host or a conflicting operation. It cannot initiate setup, approve an update, pass profile data or operate another app's controls.

When an export is absent, the connector returns false for opening and −1 for membership. Hosts loading symbols dynamically should handle a missing symbol the same way. Keep the current surface available and show the path through **Applications** if navigation fails.

Run `ctest --test-dir build -C Release -R tray-companions --output-on-failure` for the hidden navigation tests. The [session fixture](test/workspace-session.cjs) also checks older workspaces with temporary test keys, using an isolated build and simulated registrations.

## Review guide

- [CECDock.cpp](CECDock.cpp) implements grouping, switching, dragging, resize hit testing, the frame and the Applications drawer. Each app keeps its own top-level window. The active window draws navigation.
- [Connector.cpp](Connector.cpp) selects a verified workspace. [Workspace.cmake](Workspace.cmake) builds the shared DLL and the connector object. [WorkspacePin.cmake](WorkspacePin.cmake) generates the path and hash pin.
- [workspace-hosts.cjs](workspace-hosts.cjs) defines the workspace-only IDs. Support uses ID 4 for the main window. Technician sessions, customer approvals, Toolbox and Performance windows remain independent. Support owns its update, consent and restart behavior.
- A participating host calls `CecDockAttach` before showing the main window. On every layout change, read `CecDockArea` in physical pixels. Apply both the left and top offsets when both strips are present. Use the remaining rectangle for content. The header and footer helpers take the current DPI. Keep the standalone layout available if attachment fails.
- [CECMarketplace.h](CECMarketplace.h) and [CECCatalog.h](CECCatalog.h) separate display data from installer bindings. [CECProducts.inc](CECProducts.inc) is generated from the [registered product list](marketplace/feed.cjs). Support has no entry in that installer list.
- [package-shared.cjs](package-shared.cjs), [update-client.cjs](update-client.cjs) and [marketplace](marketplace/) contain the shared packaging and updater code for registered suite apps. The signature and verification key are public. This source distribution contains no signing keys, runtime binaries or published installers.
- [settings](settings/) contains the common styles. The workspace embeds the resources in [fonts](fonts/). The three font files are distributed with their [SIL Open Font License](fonts/FONT-LICENSE.txt).

### Embedded Support host

Windows x64 Support can pin this directory as a Cargo build dependency.
`cec_dock_sdk::compile_support()` links the frame and returns the resource
script for Tauri. Only this build enables `CEC_EMBEDDED_SUPPORT`. The main
window attaches as ID 4 and calls `CecMarketplaceAttach`. This gives Support
the Applications drawer without registering it as an MSI or binding its updater.
Support does not deploy a shared DLL or register a receipt.

Install starts the same Support executable with `prepare-workspace-setup`
and a registered product key. The host runs the embedded `drawer.cjs` over
stdin with the pinned Node runtime and forwards its progress. The existing
signed feed, setup checks, package lock and visible Windows setup still apply.
The helper cannot select a URL or launch setup. The hidden `support-drawer`
test simulates requests in five layouts without installing software.

The `tray-isolated-placement` test also switches to a parked window that a
host has already shown at its normal size. During a maximized switch the
outgoing frame should remain visible until the incoming window is ready.
