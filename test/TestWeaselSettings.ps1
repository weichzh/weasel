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
$shared = & "$testRepo/tools/wanxiang/Prepare.ps1" -Offline
Write-Host "Evidence: $run"
& $probe $shared "$run/user" "$program/WeaselDeployer.exe"
if ($LASTEXITCODE) { throw 'Settings probe failed' }
