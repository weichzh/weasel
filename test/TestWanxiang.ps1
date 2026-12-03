[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/..").Path
$shared = & "$repo/tools/wanxiang/Prepare.ps1" -Offline
$run = (New-Item -ItemType Directory "$repo/build/wanxiang/verify-$([guid]::NewGuid().ToString('N'))").FullName
$user = "$run/user"
$installed = "$run\install"
$staging = "$user/build" # Upstream Lua also reads this path directly.
$patch = "$run/patch"
$emptyUser = "$run/empty-user"
New-Item -ItemType Directory $patch, $staging, "$run/first", "$run/redeploy",
    "$emptyUser/build", "$run/switch", "$run/layout" | Out-Null
Write-Host "Evidence: $run"

@'
patch:
  speller/algebra:
    __patch:
      - wanxiang_algebra:/base/小鹤双拼
      - wanxiang_algebra:/26jian
  custom_phrase/dictionary: personal_phrase
  menu/page_size: 4
'@ | Set-Content "$patch/wanxiang.custom.yaml" -Encoding utf8
@'
patch:
  translator/dictionary: personal_phrase
'@ | Set-Content "$patch/wanxiang_phrase.custom.yaml" -Encoding utf8
"---`nname: personal_phrase`nversion: '1'`nsort: by_weight`n...`n隔离验收短语`tzzwx`t100" |
    Set-Content "$patch/personal_phrase.dict.yaml" -Encoding utf8
& "$repo/tools/wanxiang/Update-UserData.ps1" -UserDir $user -Files (Get-ChildItem $patch -File).FullName

@"
Unicode true
SilentInstall silent
RequestExecutionLevel user
!include LogicLib.nsh
!define WEASEL_PERSONAL_DATA "$shared"
!include "$repo\tools\wanxiang\Model.nsh"
OutFile "$run\data-only.exe"
InstallDir "$installed"
Function .onInit
  !insertmacro CheckWanxiangModel
FunctionEnd
Section
  !insertmacro InstallWanxiangShared
SectionEnd
"@ | Set-Content "$run/data-only.nsi" -Encoding utf8BOM
& makensis /V2 "$run/data-only.nsi"
if ($LASTEXITCODE) { throw 'NSIS compilation failed' }

function Install-TestData($ExpectedExit) {
    $process = Start-Process -WindowStyle Hidden -FilePath "$run/data-only.exe" -Wait -PassThru
    if ($process.ExitCode -ne $ExpectedExit) { throw "Unexpected installer exit code: $($process.ExitCode)" }
}

Install-TestData 2
if (Test-Path "$installed/data") { throw 'Missing sidecar should abort before writing any data' }
$invalid = [IO.File]::Create("$run/wanxiang-lts-zh-hans.gram")
try { $invalid.SetLength((Get-Item "$shared/wanxiang-lts-zh-hans.gram").Length) }
finally { $invalid.Dispose() }
Install-TestData 2
if (Test-Path "$installed/data") { throw 'Invalid sidecar should abort before writing any data' }
Copy-Item -LiteralPath "$shared/wanxiang-lts-zh-hans.gram" -Destination $run
Install-TestData 0

$vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio x64 C++ build tools not found' }
Push-Location $repo
try {
    cmd.exe /c ('call "{0}\VC\Auxiliary\Build\vcvars64.bat" && cl /nologo /EHsc /std:c++17 /utf-8 /Iinclude /Fo"{1}\probe.obj" /Fe"{1}\probe.exe" test\WanxiangProbe.cpp' -f $vs, $run)
    if ($LASTEXITCODE) { throw 'Probe compilation failed' }
} finally {
    Pop-Location
}

if (Get-ChildItem -LiteralPath $emptyUser -Filter '*.custom.yaml') {
    throw 'Switch test must begin without user patches'
}
& "$run/probe.exe" "$repo/output/rime.dll" "$installed/data" $emptyUser "$emptyUser/build" "$run/switch" switch
if ($LASTEXITCODE) { throw 'First-run upstream /flypy failed' }
$templates = @(Get-ChildItem -LiteralPath "$installed/data/custom" -Filter '*.custom.yaml')
if ($templates.Count -ne 5) { throw 'NSIS must install five layout templates' }
foreach ($template in $templates) {
    $generated = "$emptyUser/$($template.Name)"
    if (-not (Test-Path -LiteralPath $generated -PathType Leaf)) {
        throw "Missing /flypy output: $generated"
    }
}
if (-not (Select-String -LiteralPath "$emptyUser/wanxiang.custom.yaml" -SimpleMatch 'wanxiang_algebra:/base/小鹤双拼')) {
    throw 'Generated main patch did not select Xiaohe'
}
& "$run/probe.exe" "$repo/output/rime.dll" "$installed/data" $emptyUser "$emptyUser/build" "$run/layout" layout
if ($LASTEXITCODE) { throw 'Generated /flypy patches did not deploy' }

$expectedCount = 1
foreach ($pass in 'first', 'redeploy') {
    if ($pass -eq 'redeploy') {
        Install-TestData 0
        $nativePatch = "$patch/wanxiang.custom.yaml"
        $originalPatch = Get-Content -Raw $nativePatch
        Add-Content $nativePatch '# Native personal update'
        & "$repo/tools/wanxiang/Update-UserData.ps1" -UserDir $user -Files $nativePatch -Replace
        $backup = Get-ChildItem $user -Filter 'wanxiang.custom.yaml.*.bak'
        if (!$backup -or (Get-Content -Raw $backup.FullName) -cne $originalPatch) {
            throw 'Personal update did not preserve the original patch backup'
        }
    }
    & "$run/probe.exe" "$repo/output/rime.dll" "$installed/data" $user $staging "$run/$pass"
    if ($LASTEXITCODE) { throw "Rime probe failed: $pass" }
    $info = Get-ChildItem "$run/$pass" -Filter '*.INFO.log'
    $installedGram = "$installed\data\wanxiang-lts-zh-hans.gram"
    if (-not (Select-String -Path $info.FullName -SimpleMatch "loading gram db: $installedGram") -or
        -not (Select-String -Path $info.FullName -Pattern 'gram_db\.cc.*found double array image')) {
        throw "No grammar load evidence: $pass"
    }
    if (Get-ChildItem "$run/$pass" -Filter '*.ERROR.log' | Where-Object Length -gt 0) {
        throw "Engine error log is not empty: $pass"
    }
    $learned = @(Get-ChildItem "$user/sync" -Filter 'wanxiang.userdb.txt' -File -Recurse |
        Select-String -Pattern "^[^`t]+`t你好`tc=$expectedCount ")
    if (-not $learned) { throw "Expected learning count $expectedCount for 你好 after $pass" }
    $learned | ForEach-Object Line | Set-Content "$run/$pass/learned.txt" -Encoding utf8
    Write-Host "Learning export ($pass): $($learned.Line)"
    $expectedCount++
}
foreach ($file in Get-ChildItem $patch -File) {
    if ((Get-Content -Raw -LiteralPath $file.FullName) -cne
        (Get-Content -Raw -LiteralPath "$user/$($file.Name)")) {
        throw "Modified personal file: $($file.Name)"
    }
}
Write-Host 'Passed: offline NSIS data install, isolated engine deployment and redeployment.'
