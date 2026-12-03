[CmdletBinding()]
param([ValidateSet('x64','Win32','x86')] [string] $Platform = 'x64')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/PersonalTestBuild.ps1"
$root = $testRepo
$shared = & "$root/tools/wanxiang/Prepare.ps1" -Offline
$run = (New-Item -ItemType Directory "$root/build/wanxiang/update-$([guid]::NewGuid().ToString('N'))").FullName
$app = New-TestProgram $run $Platform
$exe = "$run/update.exe"
Write-Host "Evidence: $run"
& makensis.exe /V2 "/DWEASEL_PERSONAL_DATA=$shared" "/DTEST_APP_ROOT=$app" "/DUPDATE_OUT=$exe" "$root/tools/wanxiang/DataUpdate.nsi"
if ($LASTEXITCODE) { throw 'Data update test build failed.' }
Copy-Item -Recurse -LiteralPath $shared -Destination "$app/data"
$previous = 'earlier shared customization'
Set-Content -LiteralPath "$app/data/custom-note.txt" -Value $previous
function Run-Update([string[]]$Arguments, [int]$Expected) {
    $proc = Start-Process -FilePath $exe -ArgumentList $Arguments -WindowStyle Hidden -Wait -PassThru
    if ($proc.ExitCode -ne $Expected) { throw "Update exited $($proc.ExitCode), expected $Expected." }
}
$modelName = 'wanxiang-lts-zh-hans.gram'
Rename-Item -LiteralPath "$app/data/$modelName" -NewName 'unavailable.gram'
Run-Update @('/S') 2
if (!(Test-Path "$app/data/custom-note.txt") -or (Test-Path "$app/data.previous-1")) {
    throw 'An incomplete update changed the original data.'
}
Rename-Item -LiteralPath "$app/data/unavailable.gram" -NewName $modelName
Run-Update @('/S') 0
if ((Test-Path "$app/data/custom-note.txt") -or
    (Get-Content "$app/data.previous-1/custom-note.txt") -ne $previous) { throw 'Previous data not preserved.' }
& "$app/WeaselDeployer.exe" /deploy-to "$app/data" "$run/user"
if ($LASTEXITCODE -or !(Test-Path "$run/user/build/wanxiang.schema.yaml")) { throw 'Updated data cannot deploy.' }
Set-Content "$run/user/weasel.custom.yaml" "patch: {} # retain on rollback"
Run-Update @('/S','/restore') 0
if ((Get-Content "$app/data/custom-note.txt") -ne $previous -or
    (Get-Content "$run/user/weasel.custom.yaml") -notmatch 'retain on rollback') { throw 'Rollback failed.' }
& "$app/WeaselDeployer.exe" /deploy-to "$app/data" "$run/user"
if ($LASTEXITCODE) { throw 'Restored data cannot redeploy the existing user.' }
Write-Host 'Passed: missing model, resource update using the installed model, restore and repeated detached deployment.'
