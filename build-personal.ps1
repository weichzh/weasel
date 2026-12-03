#Requires -Version 7.0
[CmdletBinding(DefaultParameterSetName='Full')]
param(
    [switch]$Offline,
    [Parameter(ParameterSetName='Compile')] [switch]$CompileOnly,
    [Parameter(ParameterSetName='Data')] [switch]$DataOnly
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$release = ([xml](Get-Content -Raw -LiteralPath "$root/PersonalRelease.props")).Project.PropertyGroup
$product = $release.PersonalVersion
$rime = $release.LibrimeVersion
$deps = Join-Path $root 'deps'
$sdk = Join-Path $root "build/sdk/$rime"
$unpack = Join-Path $root 'output/7z.exe'
$archives = Join-Path $root 'output/archives'
if (!$CompileOnly) {
    $nsis = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
    if (!$nsis) { $nsis = "${env:ProgramFiles(x86)}/NSIS/Bin/makensis.exe" }
    if (!(Test-Path -LiteralPath $nsis)) { throw 'NSIS is required to build the installer.' }
}

function Get-Archive([string]$name, [string]$url) {
    foreach ($base in $root, $deps) {
        $file = Join-Path $base $name
        if (Test-Path -LiteralPath $file -PathType Leaf) { return $file }
    }
    if ($Offline) { throw "Missing offline archive: $name" }
    $file = Join-Path $deps $name
    $part = "$file.$PID.download"
    try {
        & curl.exe -fLSs --retry 2 -o $part $url
        if ($LASTEXITCODE) { throw "Could not download $url" }
        Move-Item -LiteralPath $part -Destination $file
    } finally {
        if (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part }
    }
    return $file
}

function Copy-BuildFile([IO.FileInfo]$source, [string]$directory) {
    [void][IO.Directory]::CreateDirectory($directory)
    $dst = [IO.FileInfo](Join-Path $directory $source.Name)
    if (!$dst.Exists -or $dst.Length -ne $source.Length -or $dst.LastWriteTimeUtc -ne $source.LastWriteTimeUtc) {
        $source.CopyTo($dst.FullName, $true) | Out-Null
    }
}

function New-DataPackage([string]$shared) {
    $version = (Get-Content -Raw -LiteralPath "$shared/resource-version.txt").Trim()
    [void][IO.Directory]::CreateDirectory($archives)
    & $nsis /V2 "/DWEASEL_PERSONAL_DATA=$shared" "$root/tools/wanxiang/DataUpdate.nsi"
    if ($LASTEXITCODE) { throw 'NSIS failed to build the standalone Wanxiang data update.' }
    Copy-BuildFile (Get-Item -LiteralPath "$shared/wanxiang-lts-zh-hans.gram") $archives
    Write-Host "只更新万象资源：$archives/wanxiang-base-$version-data.exe"
}

if ($DataOnly) {
    New-DataPackage (& "$root/tools/wanxiang/Prepare.ps1" -Offline:$Offline)
    return
}
$vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.ATL -property installationPath
if (!$vs) { throw 'Install Visual Studio C++ Build Tools with the v143 toolset, ATL and Windows SDK.' }
$msbuild = Join-Path $vs 'MSBuild/Current/Bin/MSBuild.exe'
[void][IO.Directory]::CreateDirectory($deps)
foreach ($arch in 'x64', 'x86') {
    $dist = Join-Path $sdk "$arch/dist"
    if (!(Test-Path -LiteralPath "$dist/lib/rime.dll") -or !(Test-Path -LiteralPath "$dist/lib/rime.lib") -or
        !(Test-Path -LiteralPath "$dist/include/rime_api.h")) {
        $name = "rime-$rime-Windows-msvc-$arch.7z"
        $archive = Get-Archive $name "https://github.com/rime/librime/releases/download/$rime/$name"
        & $unpack x -y "-o$sdk/$arch" $archive 'dist/include/*' 'dist/lib/rime.lib' 'dist/lib/rime.dll' | Out-Host
        if ($LASTEXITCODE) { throw "Could not unpack $archive" }
    }
    if ($arch -eq 'x64') {
        Get-ChildItem -File -LiteralPath "$dist/include" | ForEach-Object { Copy-BuildFile $_ "$root/include" }
        Copy-BuildFile (Get-Item "$dist/lib/rime.lib") "$root/lib64"
        Copy-BuildFile (Get-Item "$dist/lib/rime.dll") "$root/output"
    } else {
        Copy-BuildFile (Get-Item "$dist/lib/rime.lib") "$root/lib"
        Copy-BuildFile (Get-Item "$dist/lib/rime.dll") "$root/output/Win32"
    }
}

$boost = if ($env:BOOST_ROOT) { $env:BOOST_ROOT } else { Join-Path $deps 'boost_1_84_0' }
if (!(Test-Path -LiteralPath "$boost/boost/version.hpp")) {
    if ($env:BOOST_ROOT) { throw "Boost not found at BOOST_ROOT: $boost" }
    $archive = Get-Archive 'boost_1_84_0.7z' 'https://archives.boost.io/release/1.84.0/source/boost_1_84_0.7z'
    & $unpack x -y "-o$deps" $archive | Out-Host
    if ($LASTEXITCODE) { throw 'Could not unpack Boost.' }
}
Push-Location $boost
try {
    foreach ($bits in 32, 64) {
        $missing = 'chrono', 'thread', 'serialization', 'wserialization' | Where-Object {
            !(Get-ChildItem "stage/lib/libboost_$_-vc143-mt-s-x$bits-*.lib" -ErrorAction SilentlyContinue)
        }
        if (!$missing) { continue }
        if (!(Test-Path -LiteralPath 'b2.exe')) {
            & .\bootstrap.bat vc143
            if ($LASTEXITCODE) { throw 'Could not bootstrap Boost.Build for v143.' }
        }
        & .\b2.exe --with-chrono --with-thread --with-serialization toolset=msvc-14.3 architecture=x86 "address-model=$bits" variant=release threading=multi link=static runtime-link=static stage
        if ($LASTEXITCODE) { throw "Could not build $bits-bit Boost." }
    }
} finally { Pop-Location }

$propsFile = Join-Path $root 'weasel.props'
if (!(Test-Path -LiteralPath $propsFile)) {
    [xml]$props = Get-Content -Raw -LiteralPath "$root/weasel.props.template"
    $group = $props.Project.PropertyGroup
    $group.BOOST_ROOT = $boost
    $group.PLATFORM_TOOLSET = 'v143'
    # These are the legacy defaults for stock builds. Personal builds import
    # PersonalRelease.props independently, even if weasel.props already exists.
    $group.VERSION_MAJOR, $group.VERSION_MINOR, $group.VERSION_PATCH = '0', '17', '4'
    $group.PRODUCT_VERSION = $group.FILE_VERSION = '0.17.4.1'
    $props.Save($propsFile)
}
foreach ($arch in 'x64', 'Win32') {
    & $msbuild "$root/weasel.sln" /m /nologo /v:minimal /p:Configuration=Release "/p:Platform=$arch" "/p:BOOST_ROOT=$boost" /p:PLATFORM_TOOLSET=v143 /p:WeaselPersonal=true
    if ($LASTEXITCODE) { throw "MSBuild failed for $arch." }
}
if ($CompileOnly) { return }

$shared = & "$root/tools/wanxiang/Prepare.ps1" -Offline:$Offline
[void][IO.Directory]::CreateDirectory($archives)
& $nsis /V2 "/DWEASEL_PERSONAL_DATA=$shared" "/DWEASEL_VERSION=$product" "/DPRODUCT_VERSION=$product" "$root/output/install.nsi"
if ($LASTEXITCODE) { throw 'NSIS failed to build the personal installer.' }
New-DataPackage $shared
Write-Host "离线安装套件：$archives/weasel-personal-$product-installer.exe + wanxiang-lts-zh-hans.gram"
