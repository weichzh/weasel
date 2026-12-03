[CmdletBinding()]
param([string]$Shared, [string]$Run, [string]$Probe, [string]$Dll)
$ErrorActionPreference = 'Stop'
$user = (New-Item -ItemType Directory "$Run/layout-matrix").FullName
$header = Get-Content -Raw "$PSScriptRoot/../WeaselSettings/Settings.h"
$list = [regex]::Match($header, 'kLayouts\[\]\s*=\s*\{([^}]+)\}').Groups[1].Value
$layouts = @([regex]::Matches($list, 'L"([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
if (!$layouts) { throw 'Settings layout list is empty' }
$algebra = Get-Content -Raw "$Shared/wanxiang_algebra.yaml"
$stamp = [datetime]::UtcNow
function Test-Layout([string]$Name, [string]$Mode, [int]$Prisms, [int]$Tables = 0) {
    $logs = (New-Item -ItemType Directory "$Run/matrix-$Name").FullName
    $time = Measure-Command { & $Probe $Dll $Shared $user "$user/build" $logs $Mode | Out-Host }
    if ($LASTEXITCODE) { throw "Typing failed: $Name" }
    $info = (Get-ChildItem $logs -Filter '*.INFO.log').FullName
    $rebuilt = @(Select-String -Path $info -SimpleMatch 'building prism...').Count
    $rebuiltTables = @(Select-String -Path $info -SimpleMatch 'building table:').Count
    if ($rebuilt -ne $Prisms -or $rebuiltTables -ne $Tables) {
        throw "Unexpected rebuild for ${Name}: $rebuilt prisms, $rebuiltTables tables; inspect $logs"
    }
    Write-Host ('{0}: {1:F2}s; {2} prisms rebuilt' -f $Name, $time.TotalSeconds, $rebuilt)
}
Test-Layout 'default' 'builtin' 0
$i = 0
foreach ($layout in $layouts) {
    ++$i
    $stamp = $stamp.AddSeconds(2)
    foreach ($template in Get-ChildItem "$Shared/custom" -Filter '*.custom.yaml') {
        $source = Get-Content -Raw -LiteralPath $template.FullName
        foreach ($group in 'base','mixed','reverse') {
            $section = [regex]::Match($algebra, "(?ms)^${group}:.*?(?=^[^ #\r\n]|\z)").Value
            $name = if ($section -match "(?m)^  $([regex]::Escape($layout)):") { $layout } else { '全拼' }
            $source = $source.Replace("wanxiang_algebra:/$group/全拼", "wanxiang_algebra:/$group/$name")
        }
        $dest = Join-Path $user $template.Name
        [IO.File]::WriteAllText($dest, $source)
        [IO.File]::SetLastWriteTimeUtc($dest, $stamp)
    }
    Test-Layout $i 'builtin' 0
}
$custom = "$user/wanxiang.custom.yaml"
[IO.File]::WriteAllText($custom, @"
patch:
  speller/algebra:
    __patch:
      - wanxiang_algebra:/base/全拼
      - wanxiang_algebra:/26jian
      - __append: ['derive/^ni$/qqqq/']
"@)
[IO.File]::SetLastWriteTimeUtc($custom, $stamp.AddSeconds(2))
Test-Layout 'custom' 'custom-algebra' 1
$dict = "$user/custom_phrase.dict.yaml"
[IO.File]::WriteAllText($dict, "---`nname: custom_phrase`nversion: '1'`nsort: original`n...`n隔离验收短语`tzzwx`t100`n")
Test-Layout 'dictionary' 'custom-dict' 1 1
