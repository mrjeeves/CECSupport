# Critical Support for Windows

This local branch starts from [CECSupport 0.3.9](https://github.com/mrjeeves/CECSupport/tree/4e1ef02e27dd4ee3fa56b9e5d3122dca20c716c1). Critical Support is the new display name. Keep the existing bundle ID, executable, service key, login item, state directories and signing configuration so the client can still locate its settings and manage existing installations.

## Preview

This offline layout preview shows the native drawer rendered beside the built-in demo page. Only Critical Support is present in the fixture. The support number, access list and device information are sample data.

![Critical Support beside the Applications drawer showing Install and Learn more for CriticalRGB and Critical Backgrounds](critical-support-demo.png)

## Desktop wrapper

The x64 MSVC build compiles the same CEC Dock code as CriticalRGB and Critical Backgrounds. The main Tauri window owns product ID 4. The native adapter in `gui/src-tauri/src/dock.rs` fits WebView2 to the SDK content rectangle. The frontend reserves space for the handle only while the main window is standalone. A separate Toolbox, Performance popout or technician session does not register as an app. Only the fixed product title, icon, workspace geometry and update state are used for docking.

The left Applications drawer uses the shared generated product list and updater helpers in `gui/src-tauri/dock`. Keep those files synchronized with the workspace SDK. `Support.cpp` supplies the current host row locally. Windows setup actions for the other products are enabled only from the expected installed host path under Local AppData. The native drawer reads Windows Installer inventory, so an installed product can become selectable before it has ever run. The self-updater reports staging, apply and restart status through the existing signed Support update flow.

## Development checks

From the GUI folder, run `pnpm check`, `pnpm test` and `pnpm build`. The native test uses hidden windows in a private layout domain. It saves the painted drawer in the build folder and tests both directions of tab switching without starting the client or installing software.

```powershell
cmake -S tests -B src-tauri/target/dock-test -G "Visual Studio 17 2022" -A x64
cmake --build src-tauri/target/dock-test --config Release
ctest --test-dir src-tauri/target/dock-test -C Release --output-on-failure
```

For a compile-only check from `gui/src-tauri`, set `CEC_SKIP_SIDECAR=1` and `CEC_SKIP_VC_REDIST=1` for the build process and run `cargo build --locked --bin cec-support --features tauri/custom-protocol`. Never distribute this development build. It omits the bundled support services and installer prerequisites. The build stages a hash-checked Windows Node runtime for the existing drawer helper.

## Release work remaining

A signed Support installer and a verified package entry are needed before the other apps or the AMS catalog can offer Critical Support. The existing registry uses MSI identity and the upstream Support client uses NSIS. Validate the NSIS upgrade path from the old display name, the installed executable path, detection before first launch, the bundled runtime, the signed update cycle and tab restoration in an isolated Windows environment. The service bootstrap and customer approval workflow need their normal release checks. No local test authorizes a release or a customer connection.
