# Resolve build inputs without consulting the legacy output tree or PATH.
$testRepo = (Resolve-Path "$PSScriptRoot/..").Path

function Get-TestArch([string]$Platform) {
    if ($Platform -eq 'Win32') { return 'x86' }
    return $Platform.ToLowerInvariant()
}

function Get-TestFile([string]$Path) {
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Missing test input: $Path"
    }
    return (Get-Item -LiteralPath $Path).FullName
}

function Get-TestBinary([string]$Platform, [string]$Name, [string]$BinDir) {
    if ($BinDir) { return Get-TestFile (Join-Path $BinDir $Name) }
    $arch = Get-TestArch $Platform
    return Get-TestFile "$testRepo/build/windows/$arch/release/$Name"
}

function Build-TestProbe([string]$Platform, [string]$Target) {
    $arch = Get-TestArch $Platform
    $previous = $env:XMAKE_CONFIGDIR
    Push-Location $testRepo
    try {
        $env:XMAKE_CONFIGDIR = "$testRepo/build/config/test-$arch"
        & xmake f -p windows -a $arch -m release | Out-Host
        if ($LASTEXITCODE) { throw "Could not configure $arch tests." }
        & xmake build $Target | Out-Host
        if ($LASTEXITCODE) { throw "Could not build $Target." }
    } finally {
        $env:XMAKE_CONFIGDIR = $previous
        Pop-Location
    }
    return Get-TestBinary $Platform "$Target.exe"
}

function Get-TestRime([string]$Platform) {
    $arch = Get-TestArch $Platform
    $release = ([xml](Get-Content -Raw -LiteralPath "$testRepo/PersonalRelease.props")).Project.PropertyGroup
    return Get-TestFile "$testRepo/build/sdk/$($release.LibrimeVersion)/$arch/dist/lib/rime.dll"
}

function New-TestProgram([string]$Run, [string]$Platform, [switch]$Settings, [string]$BinDir) {
    $deployer = Get-TestBinary $Platform 'WeaselDeployer.exe' $BinDir
    $rime = Get-TestBinary $Platform 'rime.dll' $BinDir
    $inputs = @($deployer, $rime)
    if ($Settings) { $inputs += Get-TestBinary $Platform 'WeaselSettings.exe' $BinDir }
    # The app and deployer load rime.dll from their own directory.
    $program = (New-Item -ItemType Directory "$Run/program").FullName
    Copy-Item -LiteralPath $inputs -Destination $program
    return $program
}

function Remove-TestRun([string]$Run, [switch]$KeepImages) {
    $root = (Get-Item -LiteralPath $testRepo).FullName
    $directory = Get-Item -LiteralPath $Run -Force
    $relative = [IO.Path]::GetRelativePath($root, $directory.FullName)
    if ($relative -notmatch '^build[\\/](?:wanxiang[\\/](?:verify|settings-test|settings-ui|update)-[a-f0-9]{32}|staged-[a-f0-9-]{36})$') {
        throw "Refusing to remove a directory outside the test area: $Run"
    }
    for ($parent = $directory; $parent.FullName -ne $root; $parent = $parent.Parent) {
        if ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Refusing to remove a test directory through a link: $($parent.FullName)"
        }
    }
    $link = Get-ChildItem -LiteralPath $Run -Directory -Recurse -Force |
        Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint } | Select-Object -First 1
    if ($link) { throw "Refusing to remove a linked directory: $($link.FullName)" }

    $children = @(Get-ChildItem -LiteralPath $Run -Force)
    if ($KeepImages -and ($children | Where-Object { !$_.PSIsContainer -and $_.Extension -eq '.png' })) {
        foreach ($child in $children) {
            if ($child.PSIsContainer -or $child.Extension -ne '.png') {
                Remove-Item -LiteralPath $child.FullName -Recurse -Force
            }
        }
        Write-Host "Screenshots: $Run"
    } else {
        Remove-Item -LiteralPath $Run -Recurse -Force
    }
}

# Tiny standalone Rime schemes for deployment tests. Do not depend on an
# untracked plum installation under output/data or on the Wanxiang payload.
function New-GenericSettingsData([string]$Run) {
    $dir = (New-Item -ItemType Directory (Join-Path $Run 'generic-data')).FullName
    Copy-Item -LiteralPath "$testRepo/output/data/weasel.yaml" -Destination $dir
    @"
config_version: "1"
schema_list: [{schema: probe_letters}, {schema: probe_missing}]
menu: {page_size: 5}
switcher: {hotkeys: [Control+grave, F4]}
ascii_composer:
  switch_key: {Shift_L: inline_ascii, Shift_R: commit_text}
"@ | Set-Content -LiteralPath "$dir/default.yaml" -Encoding utf8
    foreach ($id in 'probe_letters', 'probe_symbols') {
        @"
schema: {schema_id: $id, name: $id, version: "1"}
engine:
  processors: [ascii_composer, speller, selector, express_editor]
  segmentors: [ascii_segmentor, abc_segmentor, fallback_segmentor]
  translators: [table_translator]
translator: {dictionary: probe_letters}
"@ | Set-Content -LiteralPath "$dir/$id.schema.yaml" -Encoding utf8
    }
    @"
---
name: probe_letters
version: "1"
sort: original
...
甲`tj
乙`ty
"@ | Set-Content -LiteralPath "$dir/probe_letters.dict.yaml" -Encoding utf8
    return $dir
}
