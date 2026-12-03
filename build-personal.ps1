#Requires -Version 7.0
[CmdletBinding(DefaultParameterSetName='Full')]
param(
    [switch]$Offline,
    [Parameter(ParameterSetName='Compile')] [switch]$CompileOnly,
    [Parameter(ParameterSetName='Data')] [switch]$DataOnly
)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $options = @('personal-build')
    if ($Offline) { $options += '--offline' }
    if ($CompileOnly) { $options += '--compile-only' }
    if ($DataOnly) { $options += '--data-only' }
    & xmake @options
    if ($LASTEXITCODE) { throw "Xmake failed ($LASTEXITCODE)." }
    if ($DataOnly) { return }

    # Existing callers of this entry point consume the historical output layout.
    foreach ($arch in 'x64', 'x86') {
        $bin = "build/windows/$arch/release"
        $out = if ($arch -eq 'x64') { 'output' } else { 'output/Win32' }
        foreach ($file in 'WeaselSettings.exe', 'WeaselServer.exe', 'WeaselDeployer.exe', 'rime.dll') {
            Copy-Item -LiteralPath "$bin/$file" -Destination $out
        }
    }
    foreach ($file in 'WeaselSetup.exe', 'WeaselLanguageProfile.ps1', 'weasel.dll') {
        Copy-Item -LiteralPath "build/windows/x86/release/$file" -Destination output
    }
    Copy-Item -LiteralPath build/windows/x64/release/weaselx64.dll -Destination output
} finally {
    Pop-Location
}
