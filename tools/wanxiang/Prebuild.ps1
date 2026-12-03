[CmdletBinding()]
param([Parameter(Mandatory)][string]$Shared, [Parameter(Mandatory)][string]$Cache)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/../..").Path
$release = ([xml](Get-Content -Raw "$repo/PersonalRelease.props")).Project.PropertyGroup
$dll = "$repo/build/sdk/$($release.LibrimeVersion)/x64/dist/lib/rime.dll"
if (!(Test-Path -LiteralPath $dll)) { throw 'Prepare the pinned x64 SDK with xmake deps first.' }
$old = $env:XMAKE_CONFIGDIR
Push-Location $repo
try {
    $env:XMAKE_CONFIGDIR = "$repo/build/config/prebuild"
    & xmake f -P $repo -p windows -a x64 -m release | ForEach-Object { [Console]::Error.WriteLine($_) }
    if ($LASTEXITCODE) { throw 'Could not configure prebuild tool' }
    & xmake build -P $repo WanxiangPrebuild | ForEach-Object { [Console]::Error.WriteLine($_) }
    if ($LASTEXITCODE) { throw 'Could not build prebuild tool' }
} finally {
    $env:XMAKE_CONFIGDIR = $old
    Pop-Location
}
if (Test-Path -LiteralPath $Cache) { throw "Expected a new cache: $Cache" }
$work = (New-Item -ItemType Directory "$repo/build/wanxiang/prebuild-$([guid]::NewGuid().ToString('N'))").FullName
$groups = @{}
foreach ($line in Get-Content -LiteralPath "$Shared/wanxiang_algebra.yaml") {
    if ($line -match '^([^ #][^:]*):') { $section = $Matches[1]; $groups[$section] = @() }
    elseif ($line -match '^  ([^ #][^:]*):(?:\s|$)') { $groups[$section] += $Matches[1] }
}
function Build-Layout {
    & "$repo/build/windows/x64/release/WanxiangPrebuild.exe" $dll $Shared $work $Cache | ForEach-Object { [Console]::Error.WriteLine($_) }
    if ($LASTEXITCODE) { throw "Prebuild failed: $work" }
}
Build-Layout # Untouched upstream defaults
$stamp = [datetime]::UtcNow
foreach ($layout in $groups['base']) {
    $stamp = $stamp.AddSeconds(2) # Rime tracks source mtimes in whole seconds.
    foreach ($template in Get-ChildItem "$Shared/custom" -Filter '*.custom.yaml') {
        $source = Get-Content -Raw -LiteralPath $template.FullName
        foreach ($group in 'base','mixed','reverse') {
            $variant = if ($layout -cin $groups[$group]) { $layout } else { '全拼' }
            $source = $source.Replace("wanxiang_algebra:/$group/全拼", "wanxiang_algebra:/$group/$variant")
        }
        $dest = Join-Path $work $template.Name
        [IO.File]::WriteAllText($dest, $source)
        [IO.File]::SetLastWriteTimeUtc($dest, $stamp)
    }
    Build-Layout
}
if (@(Get-ChildItem "$Cache/wanxiang" -Filter '*.key').Count -lt $groups['base'].Count) {
    throw "Some built-in layout keys did not produce a distinct main prism: $work"
}
