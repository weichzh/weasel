[CmdletBinding()]
param([ValidateSet('x64','Win32')] [string] $Platform = 'x64')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC tools not found' }
& "$vs/MSBuild/Current/Bin/MSBuild.exe" "$root/weasel.sln" /t:WeaselSettings /v:minimal /p:Configuration=Release "/p:Platform=$Platform"
if ($LASTEXITCODE) { throw 'Settings build failed' }
$run = New-Item -ItemType Directory "$root/build/wanxiang/settings-test-$([Guid]::NewGuid().ToString('N'))"
$shared = & "$root/tools/wanxiang/Prepare.ps1" -Offline
$objectDir = "$root/msbuild/Release/$Platform/WeaselSettings"
$output = if ($Platform -eq 'x64') { "$root/output" } else { "$root/output/Win32" }
$vcvars = if ($Platform -eq 'x64') { 'vcvars64.bat' } else { 'vcvars32.bat' }
$oldPath = $env:Path
Push-Location $run
try {
    $env:Path = "$(Split-Path $vswhere);$oldPath"
    Write-Host "Evidence: $run"
    $objects = @('Settings', 'Yaml', 'api', 'reader', 'parser', 'scanner') |
        ForEach-Object { '"{0}/{1}.obj"' -f $objectDir, $_ }
    cmd.exe /c ('call "{0}/VC/Auxiliary/Build/{1}" && cl /nologo /O2 /MT /EHsc /std:c++20 /utf-8 /DNOMINMAX /DYAML_DECLARE_STATIC /I"{2}/WeaselSettings/vendor/libyaml/include" /I"{2}/WeaselSettings" /I"{2}/include" "{2}/test/WeaselSettingsProbe.cpp" {3} /Fe:SettingsProbe.exe advapi32.lib user32.lib' -f $vs, $vcvars, $root, ($objects -join ' '))
    if ($LASTEXITCODE) { throw 'Probe build failed' }
    & ./SettingsProbe.exe $shared "$run/user" "$output/WeaselDeployer.exe"
    if ($LASTEXITCODE) { throw 'Settings probe failed' }
} finally {
    $env:Path = $oldPath
    Pop-Location
}
