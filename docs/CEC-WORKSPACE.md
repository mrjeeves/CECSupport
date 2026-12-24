# Critical Support and the Windows workspace

Only the main Windows x64 window participates, using product ID 4. Drag the grip to the left or top of another participating window to create a sidebar or tabs. Drag an entry away to detach it. The footer shows the version and existing performance readings. A dash means a reading is unavailable.

The application links the small connector in `gui/src-tauri/dock`. It verifies the SHA-256 of the sibling `CEC Shared` workspace DLL against `WorkspacePin.h` before loading it. It tries the [Critical Backgrounds 0.3.38](https://github.com/criticalerrorcomputing-cloud/CEC-Drift/releases/tag/v0.3.38) workspace first and checks the [0.3.36](https://github.com/criticalerrorcomputing-cloud/CEC-Drift/releases/tag/v0.3.36) location only when the newer file is absent. A failed verification or no matching file leaves the window standalone. Keep the folder and hash together when updating each pin.

In a group, choose **Install apps** from the Support header to switch to an existing suite tab with the Applications drawer. Use the download arrow beside an available app. Both pinned workspaces accept Support as a tab but provide their installer drawer only to registered suite products like Critical Backgrounds and CriticalRGB. A standalone Support window has no installer drawer.

The command selects a parked catalog host in the same workspace group using the normal tab selection messages. The other app handles product selection, verification and setup. The webview cannot supply an installer, command, path, or target window. Critical Support keeps its own updater and restart decisions. The installer and self-update archive require no bundled Node runtime or marketplace helper for this integration.

Critical Support is the display name. The package name remains CEC Support to preserve existing Windows and Linux package identities. The service key, executable, login item and settings paths stay unchanged. The approval, tray and second-launch handlers request a native reveal of a parked tab. Approval still belongs to the customer. Toolbox, Performance and technician windows stay separate.

Grouped windows use one native outline, 6 DIP resize edges and the monitor work area when maximized. The WebView uses physical frame metrics converted once at the display scale. Its container stays below the native controls and clips their pixels so the grip can receive clicks. The shared 38 DIP footer stays outside the scrolling body and blends into the sidebar.

## Local checks

Debug previews skip automatic desktop updates, installed component repairs and version upgrades of an existing AMS node. Use a separate `CEC_SUPPORT_HOME` for preview settings. Only set `CEC_SUPPORT_AUTOUPDATE=1` in an isolated update test where changing those components is intended.

Run these commands from `gui` with the project dependencies, CMake and Visual Studio 2022 installed.

```powershell
pnpm check
pnpm build
node --test tests/dock-sdk.test.mjs
cmake -S tests -B src-tauri/target/dock-test -G "Visual Studio 17 2022" -A x64
cmake --build src-tauri/target/dock-test --config Release
ctest --test-dir src-tauri/target/dock-test -C Release --output-on-failure
```

With matching CEC Dock SDK sources available, add `-DCEC_DOCK_SDK=<absolute-path>` to the configure command to include the hidden two-window test. Its local fixture simulates tab selection, reveal notifications, cancellation and restart in three navigation modes. It never starts the desktop services or calls an installer.

Before shipping, verify the packaged app with and without the pinned component, in-place upgrades, repair and removal on an isolated Windows machine. Check first-frame restoration after a real restart, incoming approval visibility, tray Show, second launch, WebView memory behavior and Linux package continuity. The hidden fixture cannot establish those results.
