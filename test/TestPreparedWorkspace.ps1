param([ValidateSet('Win32', 'x86', 'x64')][string]$Platform = 'x64', [string]$BinDir)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/PersonalTestBuild.ps1"
$run = (New-Item -ItemType Directory "$testRepo/build/staged-$([guid]::NewGuid())").FullName
Write-Host "Work directory (kept on failure): $run"
$shared = New-GenericSettingsData $run
$user = (New-Item -ItemType Directory "$run/user").FullName
$exe = Get-TestBinary $Platform 'WeaselDeployer.exe' $BinDir
function Deploy { & $exe /deploy-to $shared $user; return $LASTEXITCODE }
function Patch([string]$schema, [int]$size) {
    "patch:`n  schema_list: [{schema: $schema}]`n  menu/page_size: $size" |
        Set-Content "$user/default.custom.yaml"
    # librime records source timestamps with one-second precision.
    (Get-Item "$user/default.custom.yaml").LastWriteTime = (Get-Date).AddSeconds($size)
}
Set-Content "$user/import.tsv" "甲`tj"
Set-Content "$user/notes.md" 'not a schema source'
Patch probe_letters 5
if ((Deploy) -ne 0) { throw 'initial detached deploy failed' }
$build = "$user/build/default.yaml"
$before = Get-Content -Raw $build
if ($before -notmatch 'page_size: 5') { throw 'custom patch missing' }
$metadata = "$user/installation.yaml"
$installation = Get-Content -Raw $metadata
$sentinel = New-Item -ItemType Directory "$user/test.userdb"
Set-Content "$sentinel/marker" 'retained'
# A plug-in resource directory forces maintenance-time native compilation.
# Native failure must not expose even a partially updated default.yaml.
New-Item -ItemType Directory "$user/plugin-data" | Out-Null
Patch missing_schema 6
if ((Deploy) -eq 0 -or (Get-Content -Raw $build) -ne $before) {
    throw 'failed preparation changed the active build'
}
Patch probe_letters 7
# Prevent native installation_update from opening the installation metadata.
$lock = [IO.File]::Open($metadata, 'Open', 'ReadWrite', 'None')
try {
    if ((Deploy) -eq 0 -or (Get-Content -Raw $build) -ne $before) {
        throw 'failed activation did not restore the previous build'
    }
} finally { $lock.Dispose() }
# Deny renaming the old build. A successful compile is not a successful publish.
$lock = [IO.File]::Open($build, 'Open', 'Read', 'Read')
try {
    if ((Deploy) -eq 0 -or (Get-Content -Raw $build) -ne $before) {
        throw 'publication failure lost the old build'
    }
} finally { $lock.Dispose() }
if ((Deploy) -ne 0 -or (Get-Content -Raw $build) -notmatch 'page_size: 7') {
    throw 'retry did not publish the new build'
}
if ((Get-Content -Raw $metadata) -ne $installation -or
    (Get-Content "$sentinel/marker") -ne 'retained') { throw 'user state changed' }
if (Get-ChildItem -Path $run -Filter '.weasel-prepare-*') { throw 'staging leaked' }
# Both a redirected build root and links nested inside it are out of scope
# for detached deployment. Never write into the junction target.
$outside = New-Item -ItemType Directory "$run/junction-target"
foreach ($nested in @($false, $true)) {
    $profile = New-Item -ItemType Directory "$run/linked-$nested"
    $link = "$profile/build"
    if ($nested) {
        New-Item -ItemType Directory $link | Out-Null
        $link += '/nested'
    }
    New-Item -ItemType Junction -Path $link -Target $outside.FullName | Out-Null
    & $exe /deploy-to $shared $profile.FullName
    if ($LASTEXITCODE -ne 2 -or (Get-Item $link).LinkType -ne 'Junction' -or
        (Get-ChildItem -Force $outside.FullName)) { throw 'detached junction protection failed' }
    [IO.Directory]::Delete((Get-Item -LiteralPath $link).FullName)
}
Remove-TestRun $run
"Passed detached preparation, failed activation rollback and retry."
