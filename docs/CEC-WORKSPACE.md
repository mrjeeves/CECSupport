# Critical Support and the Windows workspace

Only the main Windows x64 window participates, using product ID 4. Drag the grip to the left or top of another participating window to create a sidebar or tabs. Drag an entry away to detach it. The footer shows the version and existing performance readings. A dash means a reading is unavailable.

Click the grip to open **Applications**. Select a running app to switch to it, or choose **Install** on a missing product. In the sidebar, the download arrow opens the same install flow. Support can be the first suite application on the PC.

The Windows build embeds the native workspace, its fonts and its signed-feed verifier from the SDK revision pinned in `gui/src-tauri/Cargo.toml`. It leaves the shared DLL and its registration alone. Support keeps its own updater and restart decisions. The drawer offers the six products registered by the SDK. The WebView cannot supply an installer, command or URL.

An Install click starts a preparation process in the same Support executable. It checks the SHA-256 of the suite's Node 24.18.0 runtime. If absent, it downloads the pinned x64 runtime from nodejs.org to a per-user Support cache. An unexpected digest stops preparation. The helper verifies the product feed and setup file. The native drawer checks the package again, holds the file open and launches the normal interactive setup. No runtime runs in the background for the drawer.

Critical Support is the display name. The package name remains CEC Support to preserve existing Windows and Linux package identities. The service key, executable, login item and settings paths stay unchanged. The approval, tray and second-launch handlers request a native reveal of a parked tab. Approval still belongs to the customer. Toolbox, Performance and technician windows stay separate.

Grouped windows use one native outline, 6 DIP resize edges and the monitor work area when maximized. The WebView uses physical frame metrics converted once at the display scale. The shared 38 DIP footer stays outside the scrolling body and blends into the sidebar.

## Local checks

Run these commands from `gui` with the project dependencies, CMake and Visual Studio 2022 installed.

```powershell
pnpm check
pnpm build
node --test tests/dock-sdk.test.mjs
$packages = (cargo metadata --manifest-path src-tauri/Cargo.toml --format-version 1 --locked | ConvertFrom-Json).packages
$sdk = Split-Path ($packages | Where-Object name -eq 'cec-dock-sdk').manifest_path
cmake -S tests -B src-tauri/target/dock-test -G "Visual Studio 17 2022" -A x64 "-DCEC_DOCK_SDK=$sdk"
cmake --build src-tauri/target/dock-test --config Release
ctest --test-dir src-tauri/target/dock-test -C Release --output-on-failure
```

The hidden windows simulate selection, reveal notifications, cancellation, restart and drawer actions. The tests never start desktop services or call an installer.

For a network smoke test on Windows, run `cargo test --locked --manifest-path src-tauri/Cargo.toml drawer::tests::prepares_from_an_empty_machine -- --ignored --nocapture`. It downloads the pinned runtime and signed CriticalRGB setup into a temporary directory, checks preparation twice and removes the temporary files without opening Setup.

Before shipping, verify first-app setup, in-place upgrades, repair and removal on an isolated Windows machine. Check first-frame restoration after a real restart, incoming approval visibility, tray Show, second launch, WebView memory behavior and Linux package continuity.
