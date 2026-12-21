# Critical Support for Windows

This integration starts from [CECSupport 0.3.9](https://github.com/mrjeeves/CECSupport/tree/4e1ef02e27dd4ee3fa56b9e5d3122dca20c716c1). Critical Support is the display name in the UI. The package product name remains CEC Support. Keep the existing bundle ID, executable, service key, login item, state directories and signing configuration so the client can still locate its settings and manage existing installations.

## Preview

This offline layout preview shows the native drawer rendered beside the built-in demo page. Only Critical Support is present in the fixture. The support number, access list and device information are sample data.

![Critical Support beside the Applications drawer showing Install and Learn more for CriticalRGB and Critical Backgrounds](critical-support-demo.png)

## Desktop wrapper

The default Windows x64 MSVC build compiles the dock into the host. The main Tauri window owns product ID 4. The native adapter in `gui/src-tauri/src/dock.rs` fits WebView2 to the SDK content rectangle. The frontend reserves space for the handle only while the main window is standalone. A separate Toolbox, Performance popout or technician session does not register as an app. Only the fixed product title, icon, workspace geometry and update state are used for docking.

A 38 px footer shows the version and the existing performance monitor readings. Selecting it opens the Performance popout. The main window uses native visibility for the WebView2 memory target. The approval, tray and second-launch paths ask Windows to reveal a parked tab before requesting focus. Customer approval remains mandatory.

The default left Applications drawer uses the shared generated product list and updater helpers in `gui/src-tauri/dock`. Keep those files synchronized with the workspace SDK. `Support.cpp` supplies the current host row locally. Windows setup actions for the other products are enabled only from the expected installed host path under Local AppData. The native drawer reads Windows Installer inventory, so an installed product can become selectable before it has ever run. The self-updater reports staging, apply and restart status through the existing signed Support update flow.

## Optional shared workspace for Windows x64

Use `pnpm tauri build --features shared-workspace --config src-tauri/tauri.shared.conf.json` from `gui` for a review build. Use both switches together. The feature selects the connector and skips Node staging. The configuration removes the drawer helper and runtime resources from the bundle. This mode supports visual docking only. It does not offer installation of other apps.

The connector reads the versioned path and SHA-256 in `dock/WorkspacePin.h` under `gui/src-tauri`. A compatible CEC package must already have installed that exact workspace image in the sibling CEC Shared directory. Support neither installs nor removes the image. If it is missing or fails verification at startup, Support opens independently. Update the path and digest together after verifying a new shared image. Keep this mode out of distribution until installation, upgrades and removal have been tested together.

## Development checks

From the GUI folder, run `pnpm check`, `pnpm test` and `pnpm build`. The native test uses hidden windows in a private layout domain. It saves the painted drawer in the build folder and tests both directions of tab switching without starting the client or installing software.

```powershell
cmake -S tests -B src-tauri/target/dock-test -G "Visual Studio 17 2022" -A x64
cmake --build src-tauri/target/dock-test --config Release
ctest --test-dir src-tauri/target/dock-test -C Release --output-on-failure
```

For a compile-only check from `gui/src-tauri`, set `CEC_SKIP_SIDECAR=1` and `CEC_SKIP_VC_REDIST=1` for the build process and run `cargo build --locked --bin cec-support --features tauri/custom-protocol`. Never distribute this development build. It omits the bundled support services and installer prerequisites. The default build stages a hash-checked Windows Node runtime for the drawer. To check both configurations without packaging, run `cargo check --locked --bin cec-support` with and without `--features shared-workspace`. The hidden native fixture exercises the embedded dock, not the Tauri approval UI or the optional connector.

## Release work remaining

A signed Support installer and a verified package entry are needed before the other apps or the AMS catalog can offer Critical Support. The existing registry uses MSI identity and the upstream Support client uses NSIS. Verify that the signed Windows update ZIP delivers the resources required by the selected mode. Validate the NSIS upgrade path from 0.3.9, the installed executable path, detection before first launch, the bundled runtime, the signed update cycle and tab restoration in an isolated Windows environment. The service bootstrap and customer approval workflow need their normal release checks. No local test authorizes a release or a customer connection.
