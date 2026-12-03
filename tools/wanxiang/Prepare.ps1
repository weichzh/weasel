[CmdletBinding()]
param(
    [switch]$Offline,
    [switch]$ModelOnly
)

$ErrorActionPreference = 'Stop'
$metadata = ([xml](Get-Content -Raw -LiteralPath "$PSScriptRoot/../../PersonalRelease.props")).Project.PropertyGroup
$baseVersion = $metadata.WanxiangBaseVersion
$packageRevision = [uint16]$metadata.WanxiangPackageRevision
$packageVersion = if ($packageRevision) { "$baseVersion-r$packageRevision" } else { $baseVersion }
$root = Join-Path $PSScriptRoot '../../build/wanxiang'
$root = [IO.Path]::GetFullPath($root)
$cache = Join-Path $root 'cache'
$release = Join-Path $root "v$packageVersion"
$shared = Join-Path $release 'shared'
$modelName = 'wanxiang-lts-zh-hans.gram'
$modelDigest = 'e9ddd501b7d536bc5ea1346f8f900ae49a719a05be349e0a17cb27e717143ca5'
$modelAsset = '763629573'
$modelUrl = "https://api.github.com/repos/amzxyz/rime-wanxiang-data/releases/assets/$modelAsset"
$modelRelease = 'https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS'
$modelPermission = 'https://github.com/amzxyz/rime-wanxiang-data/issues/61#issuecomment-5674524850'
$baseUrl = "https://github.com/amzxyz/rime-wanxiang/releases/download/v$baseVersion/rime-wanxiang-base.zip"
$baseDigest = 'e74bd5fcc3636d6c50d0bb1198da9346d4de862407519bd20ea5cc335cc2d26b'
$manifest = Join-Path $release 'Payload.nsh'
$layout = '; Wanxiang shared layout 4'
$templates = @(
    'wanxiang.custom.yaml'
    'wanxiang_mixedcode.custom.yaml'
    'wanxiang_reverse.custom.yaml'
    'wanxiang_abbrev.custom.yaml'
    'wanxiang_phrase.custom.yaml'
)

function Get-ReleaseAsset($Url, $Name, $Digest) {
    # Same upstream filenames can refer to different releases. Keep both,
    # and continue to accept a matching file in the original offline cache.
    $path = Join-Path $cache "$Digest/$Name"
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        if ((Get-FileHash -LiteralPath $path).Hash -eq $Digest) { return $path }
        throw "Wrong SHA-256: $path. Move the invalid file away before retrying."
    }
    $legacy = Join-Path $cache $Name
    if ((Test-Path -LiteralPath $legacy -PathType Leaf) -and
        (Get-FileHash -LiteralPath $legacy).Hash -eq $Digest) { return $legacy }
    if ($Offline) { throw "Offline cache miss: $path" }

    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $path))
    $pending = "$path.$PID.download"
    try {
        & curl.exe --fail --location --silent --show-error --retry 2 --header 'Accept: application/octet-stream' --output $pending $Url
        if ($LASTEXITCODE -ne 0) { throw "Download failed: $Url" }
        if ((Get-FileHash -LiteralPath $pending).Hash -ne $Digest) {
            throw "Wrong SHA-256 from $Url; the publisher may have replaced the release asset."
        }
        Move-Item -LiteralPath $pending -Destination $path
    } finally {
        if (Test-Path -LiteralPath $pending) { Remove-Item -LiteralPath $pending }
    }
    return $path
}

function Set-PersonalFrontend([string]$Payload) {
    Set-Content -LiteralPath "$Payload/resource-version.txt" -Encoding utf8 -Value $packageVersion
    Copy-Item -LiteralPath "$PSScriptRoot/personal-style.yaml" -Destination "$Payload/personal-style.yaml"
    $weasel = Join-Path $Payload 'weasel.yaml'
    $content = Get-Content -LiteralPath $weasel -Raw -Encoding utf8
    $patch = @('__patch:', '  - personal-style:/defaults', '  - weasel.custom:/patch?')
    $newline = if ($content.Contains("`r`n")) { "`r`n" } else { "`n" }
    $patchBlock = $patch -join $newline
    if (-not $content.TrimEnd("`r", "`n").EndsWith($patchBlock, [StringComparison]::Ordinal)) {
        # A root __patch replaces librime's automatic customization hook.
        # List the optional user patch explicitly, after the shipped defaults.
        $content = $content -replace '(?m)^__patch: personal-style:/defaults\r?\n?', ''
        Set-Content -LiteralPath $weasel -Encoding utf8 -NoNewline -Value (
            $content.TrimEnd("`r", "`n") + $newline + $newline + $patchBlock + $newline
        )
    }
    @"
Rime Wanxiang Base v$baseVersion, by amzxyz and contributors (CC BY 4.0).
Resource package: $packageVersion
$baseUrl
License: https://creativecommons.org/licenses/by/4.0/
SHA-256: $baseDigest
Packaging excludes upstream documentation and images.
The personal edition modifies frontend appearance via personal-style.yaml and a patch reference in weasel.yaml.

万象拼音语法模型 — amzxyz
Official release: $modelRelease
Redistribution permission and attribution: $modelPermission
GitHub release asset ID: $modelAsset
SHA-256: $modelDigest
"@ | Set-Content -LiteralPath "$Payload/wanxiang-attribution.txt" -Encoding utf8
}

$refresh = -not $ModelOnly -and (Test-Path -LiteralPath $shared -PathType Container)
if ($refresh) {
    if (-not (Test-Path -LiteralPath "$shared/$modelName" -PathType Leaf)) {
        throw "Incomplete preparation: $release"
    }
    if ((Test-Path -LiteralPath $manifest -PathType Leaf) -and
        (Get-Content -LiteralPath $manifest -TotalCount 1) -eq $layout -and
        (Test-Path -LiteralPath "$shared/wanxiang-attribution.txt" -PathType Leaf) -and
        -not ($templates | Where-Object { -not (Test-Path -LiteralPath "$shared/custom/$_" -PathType Leaf) })) {
        Set-PersonalFrontend $shared
        return $shared
    }
}

New-Item -ItemType Directory -Force -Path $cache, $release | Out-Null
if (-not $refresh) {
    $model = Get-ReleaseAsset $modelUrl $modelName $modelDigest
    if ($ModelOnly) { return $model }
}
$base = Get-ReleaseAsset $baseUrl 'rime-wanxiang-base.zip' $baseDigest

$scratch = Join-Path $release "shared.$([guid]::NewGuid().ToString('N')).pending"
function Remove-PreparationDirectory([string]$Path) {
    $target = Get-Item -LiteralPath $Path
    if (($target.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $target.FullName -ne $scratch) {
        throw "Refusing to remove a directory outside preparation: $Path"
    }
    Remove-Item -LiteralPath $target.FullName -Recurse
}

try {
    Expand-Archive -LiteralPath $base -DestinationPath $scratch
    if ((Get-Content -Raw -LiteralPath "$scratch/version.txt").Trim() -cne $baseVersion) {
        throw "The pinned Base archive does not contain Wanxiang $baseVersion."
    }
    # Keep the five runtime templates under custom/, where set_input_types.lua looks for them.
    foreach ($name in $templates) {
        if (-not (Test-Path -LiteralPath "$scratch/custom/$name" -PathType Leaf)) {
            throw "Missing layout template in Base: $name"
        }
    }
    Get-ChildItem -LiteralPath "$scratch/custom" -File |
        Where-Object Name -NotIn $templates | Remove-Item
    foreach ($name in 'README.md', 'AGENTS.md') {
        Remove-Item -LiteralPath (Join-Path $scratch $name)
    }
    if ($refresh) {
        New-Item -ItemType Directory -Force -Path "$shared/custom" | Out-Null
        foreach ($name in $templates) {
            Copy-Item -LiteralPath "$scratch/custom/$name" -Destination "$shared/custom/$name"
        }
        $payload = $shared
    } else {
        $payload = $scratch
    }
    # Derive the package inventory from the pinned archive, not a reused
    # build directory which may contain unrelated or personal files.
    $files = @(Get-ChildItem -LiteralPath $scratch -File -Recurse |
        ForEach-Object { $_.FullName.Substring($scratch.Length + 1) })
    $files += 'personal-style.yaml', 'wanxiang-attribution.txt', 'resource-version.txt'
    $modelFile = if ($refresh) { Join-Path $shared $modelName } else { $model }
    $include = @(
        $layout
        ('!define WANXIANG_PACKAGE_VERSION "{0}"' -f $packageVersion)
        ('!define WANXIANG_FILE_VERSION "{0}.{1}"' -f $baseVersion, $packageRevision)
        ('!define WANXIANG_MODEL_BYTES {0}' -f (Get-Item -LiteralPath $modelFile).Length)
        ('!define WANXIANG_MODEL_SHA256 "{0}"' -f $modelDigest)
        '!macro InstallWanxiangFiles'
    )
    $cleanup = @('!macro RemoveWanxiangFiles root')
    foreach ($dir in ($files | Group-Object { [IO.Path]::GetDirectoryName($_) })) {
        $out = if ($dir.Name) { '$INSTDIR\data\' + $dir.Name } else { '$INSTDIR\data' }
        $include += '  SetOutPath "' + $out + '"'
        foreach ($file in $dir.Group) {
            $include += '  File "${WEASEL_PERSONAL_DATA}\' + $file + '"'
            $cleanup += '  Delete "${root}\' + $file + '"'
        }
    }
    $cleanup += '  Delete "${root}\' + $modelName + '"'
    foreach ($dir in Get-ChildItem -LiteralPath $scratch -Directory -Recurse | Sort-Object { $_.FullName.Length } -Descending) {
        $cleanup += '  RMDir "${root}\' + $dir.FullName.Substring($scratch.Length + 1) + '"'
    }
    $include += '!macroend'
    $cleanup += '!macroend'
    Set-PersonalFrontend $payload
    if (-not $refresh) { Copy-Item -LiteralPath $model -Destination $scratch }
    if (-not $refresh) { Move-Item -LiteralPath $scratch -Destination $shared }
    ($include + $cleanup) | Set-Content -LiteralPath $manifest -Encoding utf8
} finally {
    if (Test-Path -LiteralPath $scratch) { Remove-PreparationDirectory $scratch }
}
$shared
