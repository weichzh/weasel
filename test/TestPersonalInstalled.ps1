# Run inside a fresh Windows Sandbox. C:\test-bundle is the read-only input
# share; C:\test-output is the dedicated results share. Never use a host IME.
param([switch]$ResourcesOnly, [string]$PreviousInstaller)
$ErrorActionPreference = 'Stop'
if ($env:USERNAME -ne 'WDAGUtilityAccount' -or !(Test-Path -LiteralPath C:\test-output) -or
    !(Test-Path -LiteralPath C:\test-bundle\SandboxImeSmoke.exe)) {
    throw 'This test requires the dedicated Windows Sandbox environment.'
}
if ($ResourcesOnly -and $PreviousInstaller) {
    throw 'Use -PreviousInstaller only when testing a program upgrade.'
}
$bundle = 'C:\test-bundle'
$result = 'C:\test-output'
$log = if ($ResourcesOnly) { 'resources.txt' } else { 'install.txt' }
Start-Transcript -Path "$result/$log" -Force | Out-Null
function Run([string]$Executable, [string[]]$Arguments) {
    $proc = Start-Process -FilePath $Executable -ArgumentList $Arguments -WindowStyle Hidden -Wait -PassThru
    Write-Host "$([IO.Path]::GetFileName($Executable)) $Arguments -> $($proc.ExitCode)"
    if ($proc.ExitCode -ne 0) { throw "Failed: $Executable" }
}
function Wait-Server([int]$Earlier) {
    $wait = [Diagnostics.Stopwatch]::StartNew()
    while ($wait.Elapsed.TotalSeconds -lt 90) {
        $proc = Get-Process -Name WeaselServer -ErrorAction SilentlyContinue |
            Where-Object { $_.Path -eq "$program\WeaselServer.exe" -and $_.Id -ne $Earlier } |
            Select-Object -First 1
        if ($proc -and (Test-Path "$user\build\wanxiang.schema.yaml")) { return $proc.Id }
        Start-Sleep -Milliseconds 200
    }
    throw 'The installed server did not start with a deployed Wanxiang profile.'
}
function Check-Input {
    foreach ($mode in 'keyboard','host') {
        if ($mode -eq 'host') {
            & "$bundle\SandboxImeSmoke.exe" --host
        } else {
            & "$bundle\SandboxImeSmoke.exe"
        }
        $code = $LASTEXITCODE
        $report = if ($mode -eq 'host') { 'host-typing.txt' } else { 'typing.txt' }
        if (Test-Path -LiteralPath "$result/$report") {
            Get-Content -LiteralPath "$result/$report" -Encoding UTF8 | Write-Host
        }
        if ($code) { throw "TSF $mode input test failed ($code)." }
    }
}
try {
    $installer = @(Get-ChildItem -LiteralPath $bundle -File -Filter 'weasel-wanxiang-*-installer.exe' |
        Where-Object Name -Match '^weasel-wanxiang-\d+\.\d+\.\d+-installer\.exe$')
    $updater = @(Get-ChildItem -LiteralPath $bundle -Filter 'wanxiang-base-*-data.exe')
    if ((!$ResourcesOnly -and $installer.Count -ne 1) -or $updater.Count -ne 1) {
        throw 'Expected one Wanxiang program installer (except in resources-only mode) and one data update.'
    }
    $user = Join-Path $env:APPDATA 'Rime'
    $registry = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine','Registry32')
    $previousRoot = $null
    $previousServer = 0
    if ($PreviousInstaller) {
        Run (Get-Item -LiteralPath $PreviousInstaller).FullName @('/S')
        $key = $registry.OpenSubKey('Software\Rime\Weasel')
        $previousRoot = $program = $key.GetValue('WeaselRoot')
        $key.Close()
        $previousServer = Wait-Server 0
        if (!(Test-Path "$user\wanxiang.custom.yaml")) {
            Get-ChildItem "$bundle\flypy" -File -Filter '*.custom.yaml' | Copy-Item -Destination $user
        }
    }
    $existing = @{}
    if (Test-Path "$user\wanxiang.custom.yaml") {
        Get-ChildItem "$user\*.custom.yaml" -File | ForEach-Object {
            $existing[$_.FullName] = [IO.File]::ReadAllText($_.FullName)
        }
    }
    if (!$ResourcesOnly) { Run $installer[0].FullName @('/S') }
    $key = $registry.OpenSubKey('Software\Rime\Weasel')
    $program = $key.GetValue('WeaselRoot')
    $key.Close()
    if (!$ResourcesOnly) {
        if ($previousRoot -and $program -ne $previousRoot) {
            throw "Upgrade moved the existing installation from '$previousRoot' to '$program'."
        }
        $arp = $registry.OpenSubKey('Software\Microsoft\Windows\CurrentVersion\Uninstall\Weasel')
        if ($arp.GetValue('DisplayName') -cne '小狼毫 · 万象') {
            throw 'Unexpected Windows app name after installation.'
        }
        $version = $installer[0].VersionInfo.ProductVersion
        if (!$version -or $arp.GetValue('DisplayVersion') -cne $version -or
            (Get-Item -LiteralPath "$program\WeaselSettings.exe").VersionInfo.ProductVersion -cne $version) {
            throw 'The installer, Windows app list and settings executable disagree on the program version.'
        }
        $arp.Close()
    }
    $registry.Close()
    $server = Wait-Server $previousServer
    Write-Host "Registered program: $program, desktop server: $server"
    if (!(Test-Path "$program\WeaselSettings.exe") -or (Test-Path "$program\WinSparkle.dll")) {
        throw 'Installed frontend does not match the Wanxiang package.'
    }
    if (!$ResourcesOnly) {
        if (!$existing.Count) {
            Get-ChildItem "$bundle\flypy" -File -Filter '*.custom.yaml' | Copy-Item -Destination $user
            Run "$program\WeaselDeployer.exe" @('/deploy')
        }
        Check-Input
    }

    # Deliberately deliver just the data EXE: it must re-use the installed model.
    $local = (New-Item -ItemType Directory -Path "$env:LOCALAPPDATA\WanxiangDataTest" -Force).FullName
    $update = (Copy-Item -LiteralPath $updater[0].FullName -Destination $local -PassThru).FullName
    Run $update @('/S')
    $server = Wait-Server $server
    if ((Get-Content -Raw -LiteralPath "$program\data\resource-version.txt").Trim() -cne $updater[0].VersionInfo.ProductVersion) {
        throw 'The installed data and its updater disagree on the resource package version.'
    }
    if (!(Test-Path "$program\data.previous-1\wanxiang.schema.yaml")) { throw 'Missing previous resource set.' }
    Run $update @('/S','/restore')
    $server = Wait-Server $server
    Check-Input
    foreach ($path in $existing.Keys) {
        if ([IO.File]::ReadAllText($path) -cne $existing[$path]) {
            throw "A personal configuration changed during upgrade: $path"
        }
    }
    Write-Host "Resource restore complete; desktop server $server accepts input."
} catch {
    Write-Host $_
    throw
} finally {
    Stop-Transcript | Out-Null
}
