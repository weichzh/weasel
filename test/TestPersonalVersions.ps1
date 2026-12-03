#Requires -Version 7.0
[CmdletBinding()]
param([string]$Archives = "$PSScriptRoot/../output/archives")
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/PersonalTestBuild.ps1"
$release = ([xml](Get-Content -Raw -LiteralPath "$testRepo/PersonalRelease.props")).Project.PropertyGroup
$program = $release.PersonalVersion
$base = $release.WanxiangBaseVersion
$rev = [uint16]$release.WanxiangPackageRevision
$data = if ($rev) { "$base-r$rev" } else { $base }

function Assert-Version([string]$Path, [string]$Product, [string]$Fixed) {
    $info = (Get-Item -LiteralPath $Path).VersionInfo
    if ($info.ProductVersion -cne $Product -or $info.FileVersion -cne $Fixed -or
        $info.FileVersionRaw -ne [version]$Fixed -or $info.ProductVersionRaw -ne [version]$Fixed) {
        throw "$Path has product '$($info.ProductVersion)' and file '$($info.FileVersion)' (expected $Product / $Fixed)."
    }
}

foreach ($arch in 'x64', 'x86') {
    foreach ($exe in 'WeaselServer.exe', 'WeaselSettings.exe', 'WeaselDeployer.exe') {
        Assert-Version (Get-TestBinary $arch $exe) $program "$program.0"
    }
}
Assert-Version (Get-TestBinary x86 'weasel.dll') $program "$program.0"
Assert-Version (Get-TestBinary x64 'weaselx64.dll') $program "$program.0"
Assert-Version (Get-TestBinary x86 'WeaselSetup.exe') $program "$program.0"
$installer = "$Archives/weasel-wanxiang-$program-installer.exe"
Assert-Version $installer $program "$program.0"
$info = (Get-Item -LiteralPath $installer).VersionInfo
if ($info.ProductName -cne '小狼毫 · 万象' -or $info.FileDescription -cne $info.ProductName) {
    throw "Unexpected installer product name or file description: $installer"
}
Assert-Version "$Archives/wanxiang-base-$data-data.exe" $data "$base.$rev"
Write-Host "Verified native components and both installers: program $program, Wanxiang data $data."
