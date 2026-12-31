# Run with PowerShell 7 on Windows x64 after Tauri has produced its NSIS installer.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Installer,
    [string]$OutputDir = 'dist-bin'
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/Compile.ps1"
$tauri = (Get-Item "$PSScriptRoot/../../gui/src-tauri").FullName
$config = Get-Content "$tauri/tauri.conf.json" -Raw | ConvertFrom-Json
# NSIS metadata and the uninstall key retain the original package identity.
$name = $config.productName
$displayName = ($config.app.windows | Where-Object label -eq 'main').title
$cargo = Get-Content "$tauri/Cargo.toml" -Raw
if ($cargo -notmatch '(?ms)^\[package\]\s*.*?^version\s*=\s*"(\d+\.\d+\.\d+)"') { throw 'Expected a stable GUI package version' }
$version = $Matches[1]
$pkg = Get-Item -LiteralPath $Installer
$meta = $pkg.VersionInfo
if ($pkg.Name -notlike '*_x64-setup.exe' -or $meta.ProductName -cne $name -or $meta.ProductVersion -cne $version) {
    throw "Use the original x64 NSIS bundle for $name $version from this build."
}
$logo = "$tauri\icons\128x128@2x.png"
$options = @{
    Name=$name; DisplayName=$displayName; Version=$version; Icon="$tauri\icons\icon.ico"; Logo=$logo; Brand=$logo
    Payload=$pkg.FullName; OutputDir=$OutputDir; OutputName="cec-support-$version-x64-branded.exe"
}
New-SetupBundle @options
