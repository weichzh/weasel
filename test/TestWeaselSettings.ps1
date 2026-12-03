[CmdletBinding()]
param([ValidateSet('x64','Win32','x86')] [string] $Platform = 'x64')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/PersonalTestBuild.ps1"
$probe = Build-TestProbe $Platform 'SettingsProbe'
$run = (New-Item -ItemType Directory "$testRepo/build/wanxiang/settings-test-$([Guid]::NewGuid().ToString('N'))").FullName
$program = New-TestProgram $run $Platform
$generic = New-GenericSettingsData $run
& $probe $generic "$run/generic-user" "$program/WeaselDeployer.exe" /generic
if ($LASTEXITCODE) { throw 'Generic appearance deployment failed' }
$refresh = Build-TestProbe $Platform 'AppearanceRefreshProbe'
$refreshUser = (New-Item -ItemType Directory "$run/refresh-user").FullName
Set-Content -LiteralPath "$refreshUser/default.custom.yaml" -Value 'patch: {schema_list: [{schema: probe_letters}]}'
& "$program/WeaselDeployer.exe" /deploy-to $generic $refreshUser
if ($LASTEXITCODE) { throw 'Could not deploy isolated refresh fixture' }
& $refresh $generic $refreshUser "$program/WeaselDeployer.exe"
if ($LASTEXITCODE) { throw "Online refresh failed at step $LASTEXITCODE" }

$shared = & "$testRepo/tools/wanxiang/Prepare.ps1" -Offline
Write-Host "Evidence: $run"
& $probe $shared "$run/user" "$program/WeaselDeployer.exe"
if ($LASTEXITCODE) { throw 'Settings probe failed' }
& $probe $shared "$run/user" "$program/WeaselDeployer.exe" /trial
if ($LASTEXITCODE) { throw 'Trial could not use deployed Wanxiang indices' }

& "$PSScriptRoot/TestPreparedWorkspace.ps1" -Platform $Platform
