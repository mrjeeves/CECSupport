function New-SetupBundle {
    param([string]$Payload, [string]$OutputDir, [string]$OutputName, [string]$Version,
        [string]$Name, [string]$DisplayName, [string]$Logo, [string]$Brand, [string]$Icon)

    if ($Version -notmatch '^\d+\.\d+\.\d+$' -or $Name -notmatch '^[a-zA-Z0-9 ]+$' -or
        $DisplayName -notmatch '^[a-zA-Z0-9 ]+$' -or
        $OutputName -notmatch '^[a-zA-Z0-9_.-]+\.exe$') { throw 'Unexpected package metadata' }

    $fw = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
    $dest = (New-Item -Path $OutputDir -ItemType Directory -Force).FullName
    $stage = [IO.Directory]::CreateDirectory((Join-Path $dest ([guid]::NewGuid().ToString('N')))).FullName
    $binary = Join-Path $stage $OutputName
    $hash = (Get-FileHash -LiteralPath $Payload -Algorithm SHA256).Hash
    @"
using System.Reflection;
[assembly: AssemblyProduct("$Name")]
[assembly: AssemblyTitle("$DisplayName Setup")]
[assembly: AssemblyFileVersion("$Version.0")]
internal static class Build {
    internal const string Name="$Name", DisplayName="$DisplayName", Version="$Version", Hash="$hash";
}
"@ | Set-Content -LiteralPath "$stage/Build.cs" -Encoding ascii
    $compilerArgs = @(
        '/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/codepage:65001', '/warnaserror+',
        "/out:$binary", "/win32manifest:$PSScriptRoot\Setup.manifest", "/win32icon:$Icon",
        "/reference:$fw\System.Xaml.dll", "/reference:$fw\WPF\PresentationFramework.dll",
        "/reference:$fw\WPF\PresentationCore.dll", "/reference:$fw\WPF\WindowsBase.dll",
        "/resource:$Payload,payload", "/resource:$Logo,logo", "/resource:$Brand,brand",
        "/resource:$PSScriptRoot\flux.png,wave", "/resource:$PSScriptRoot\Setup.xaml,layout",
        "$PSScriptRoot\Setup.cs", "$PSScriptRoot\Product.cs", "$PSScriptRoot\Package.cs", "$stage\Build.cs"
    )
    & "$fw\csc.exe" @compilerArgs
    if ($LASTEXITCODE) { throw "Setup compilation failed for $Name" }
    # Offscreen test. No window or child installer is opened.
    $test = Start-Process -FilePath $binary -ArgumentList '--verify-package' -PassThru -Wait -WindowStyle Hidden -RedirectStandardError "$stage/verify.log"
    if ($test.ExitCode -ne 0) {
        Get-Content -LiteralPath "$stage/verify.log"
        throw "Setup verification failed for $Name ($($test.ExitCode))"
    }
    if (@(Get-ChildItem -LiteralPath $stage -Filter 'check-*.png').Count -ne 4) { throw 'Missing setup previews' }
    $target = Join-Path $dest $OutputName
    Copy-Item -LiteralPath $binary -Destination $target
    $digest = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText("$target.sha256", "$digest  $OutputName" + [Environment]::NewLine, [Text.Encoding]::ASCII)
    Write-Output "Verified $target ($digest). Previews in $stage"
}
