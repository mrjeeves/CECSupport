# Critical Docking System for Windows

This directory contains the Windows x64 source for CDS generation 5. It builds independently of the Support client. Adding this directory does not link a library into Support, change its installer, or enable a new update channel.

## Build

Run these commands from this directory in PowerShell with CMake 3.20 or later, Visual Studio 2022 Desktop development with C++ and a Windows SDK.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCEC_DOCK_TEST=ON
cmake --build build --config Release --parallel 3
Get-FileHash build/Release/CECWorkspace.dll -Algorithm SHA256
ctest --test-dir build -C Release --output-on-failure --timeout 120
```

The released workspace hash is `431f70f46ef23dc3249335b2e90e7d9868ba04a9aed66f29991827b40a745a02`. A different compiler or Windows SDK can produce a different hash. The build generates `build/pin/Release/WorkspacePin.h` from the result. A local build does not authorize distributing a new hash under an existing generation. Keep the original file bytes, including the line endings of embedded resources and shared update scripts.

The optional tests use hidden Windows fixtures. Run them in an interactive Windows session with access to a private desktop. No installed CEC products are required. The following offline checks use Node.js 24 and its built-in modules.

```powershell
New-Item -ItemType Directory -Force work | Out-Null
node marketplace/generate.cjs --check
node test/workspace-hosts.cjs
node --test test/catalog.cjs test/marketplace.cjs
```

## Review guide

- [CECDock.cpp](CECDock.cpp) implements grouping, switching, dragging, resize hit testing, the frame and the Applications drawer. Each app keeps its own top-level window. The active window draws navigation.
- [Connector.cpp](Connector.cpp) selects a verified workspace. [Workspace.cmake](Workspace.cmake) builds the shared DLL and the connector object. [WorkspacePin.cmake](WorkspacePin.cmake) generates the path and hash pin.
- [workspace-hosts.cjs](workspace-hosts.cjs) defines the workspace-only IDs. Support uses ID 4 for the main window. Technician sessions, customer approvals, Toolbox and Performance windows remain independent. Support owns its update, consent and restart behavior.
- A participating host calls `CecDockAttach` before showing the main window. On every layout change, read `CecDockArea` in physical pixels. Apply both the left and top offsets when both strips are present. Use the remaining rectangle for content. The header and footer helpers take the current DPI. Keep the standalone layout available if attachment fails.
- [CECMarketplace.h](CECMarketplace.h) and [CECCatalog.h](CECCatalog.h) separate display data from installer bindings. [CECProducts.inc](CECProducts.inc) is generated from the [registered product list](marketplace/feed.cjs). Support has no entry in that installer list.
- [package-shared.cjs](package-shared.cjs), [update-client.cjs](update-client.cjs) and [marketplace](marketplace/) contain the shared packaging and updater code for registered suite apps. The signature and verification key are public. This source distribution contains no signing keys, runtime binaries or published installers.
- [settings](settings/) contains the common styles. The workspace embeds the resources in [fonts](fonts/). The three font files are distributed with their [SIL Open Font License](fonts/FONT-LICENSE.txt).
