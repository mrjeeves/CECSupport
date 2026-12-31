# Optional branded Windows setup

![Windows setup](preview.png)

This x64 launcher embeds one unmodified Tauri NSIS installer. It shows the app version, prerequisites and default per-user folder before installation. It leaves the existing release workflow, updater downloads, service hooks and uninstall paths in place. The product name and icon come from the GUI project. The background in `flux.png` is AI-generated artwork.

## Build and verify

The launcher shows the main window title, **Critical Support**. Windows still uses the **CEC Support** package name for installer verification, the installation folder and the uninstall entry. This keeps upgrades on the existing installation.

Use PowerShell 7 on x64 Windows with .NET Framework 4.8. From the repository root, after the Windows Tauri bundle step, use a clean build directory and a trusted NSIS file from the same release.

```powershell
$files = @(Get-ChildItem 'gui/src-tauri/target/x86_64-pc-windows-msvc/release/bundle/nsis/*_x64-setup.exe')
if ($files.Count -ne 1) { throw 'Expected exactly one x64 setup' }
./scripts/windows-setup/build.ps1 -Installer $files[0].FullName -OutputDir ./dist-bin
```

The builder checks the NSIS filename, product and version, then compiles with the system C# compiler. It runs the resulting EXE with `--verify-package` hidden. This mode renders setup, progress, retry and completion offscreen and checks the extracted payload against the embedded SHA-256 without starting NSIS. The build prints the staging directory containing the PNGs. Check that a bundle from a different product or version fails before compilation.

Only distribute the top-level `cec-support-<version>-x64-branded.exe` and its `.sha256` alongside the original NSIS download. Exclude all staging directories. The builder does not sign or publish. If signing the launcher, regenerate the checksum afterwards. An embedded digest detects corruption but cannot authenticate the publisher.

## Behavior and remaining checks

Selecting Install extracts to a temporary folder under the current user's local app data. Setup checks for a running app and a later installed version, verifies the embedded file and starts NSIS with `/S`. Existing runtime or elevation prompts can still appear. Completion checks the current user's uninstall entry, version and app executable. The wrapper does not request elevation itself, start the app or collect analytics.

Before adding this optional download to releases, exercise clean install, upgrade, cancel, already running, downgrade and uninstall in a disposable Windows VM. Check service provisioning with administrator approval accepted and declined. Confirm that installation alone grants no session access. Keep the original NSIS installer for custom options and troubleshooting.
