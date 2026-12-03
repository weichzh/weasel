#Requires -Version 7.0
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$release = ([xml](Get-Content -Raw -LiteralPath "$root/PersonalRelease.props")).Project.PropertyGroup
$program = $release.PersonalVersion
$base = $release.WanxiangBaseVersion
$rev = [uint16]$release.WanxiangPackageRevision
$data = if ($rev) { "$base-r$rev" } else { $base }

function Assert-Version([string]$Path, [string]$Product, [string]$Fixed) {
    $info = (Get-Item -LiteralPath "$root/output/$Path").VersionInfo
    if ($info.ProductVersion -cne $Product -or $info.FileVersion -cne $Fixed -or
        $info.FileVersionRaw -ne [version]$Fixed -or $info.ProductVersionRaw -ne [version]$Fixed) {
        throw "$Path has product '$($info.ProductVersion)' and file '$($info.FileVersion)' (expected $Product / $Fixed)."
    }
}

foreach ($arch in '', 'Win32/') {
    foreach ($exe in 'WeaselServer.exe', 'WeaselSettings.exe', 'WeaselDeployer.exe') {
        Assert-Version "$arch$exe" $program "$program.0"
    }
}
foreach ($file in 'weasel.dll', 'weaselx64.dll', 'WeaselSetup.exe', "archives/weasel-personal-$program-installer.exe") {
    Assert-Version $file $program "$program.0"
}
Assert-Version "archives/wanxiang-base-$data-data.exe" $data "$base.$rev"
Write-Host "Verified native components and both installers: personal $program, Wanxiang $data."
