[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)][string]$UserDir,
    [Parameter(Mandatory)][string[]]$Files,
    [switch]$Replace
)

$ErrorActionPreference = 'Stop'
# Accept native Rime files only. Never import a deployed build or a learning database.
$incoming = @{}
foreach ($path in $Files) {
    $file = Get-Item -LiteralPath $path
    if ($file.PSIsContainer -or $file.Name -notmatch '^[a-zA-Z0-9_]+\.custom\.yaml$|^personal_[a-zA-Z0-9_]+\.dict\.yaml$') {
        throw "Expected a Rime *.custom.yaml or personal_*.dict.yaml file: $path"
    }
    if ($incoming.ContainsKey($file.Name)) { throw "Duplicate input: $($file.Name)" }
    $incoming[$file.Name] = $file.FullName
}
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($UserDir)
$wanxiang = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build/wanxiang'))
foreach ($relative in 'cache', 'v18.2.1') {
    $public = Join-Path $wanxiang $relative
    if ($destination.Equals($public, [StringComparison]::OrdinalIgnoreCase) -or
        $destination.StartsWith("$public\", [StringComparison]::OrdinalIgnoreCase)) {
        throw "Personal files must stay outside the shared resource and cache directories: $destination"
    }
}
$existing = @{}
foreach ($name in $incoming.Keys) {
    $target = Join-Path $destination $name
    if (Test-Path -LiteralPath $target) {
        $current = Get-Item -LiteralPath $target
        if (-not $Replace -or $current.PSIsContainer -or
            ($current.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Cannot replace personal file: $target. Merge manually or pass -Replace for a regular file."
        }
        $existing[$name] = $true
    }
}
foreach ($name in $incoming.Keys) {
    $target = Join-Path $destination $name
    $source = $incoming[$name]
    if ($existing[$name]) {
        if (-not $PSCmdlet.ShouldProcess($target, 'Replace native Rime personal file with backup')) { continue }
        $revision = [guid]::NewGuid().ToString('N')
        $pending = "$target.$revision.pending"
        try {
            [IO.File]::Copy($source, $pending, $false)
            [IO.File]::Replace($pending, $target, "$target.$revision.bak")
        } finally {
            if (Test-Path -LiteralPath $pending) { Remove-Item -LiteralPath $pending }
        }
    } elseif ($PSCmdlet.ShouldProcess($target, 'Import native Rime personal file')) {
        [IO.Directory]::CreateDirectory($destination) | Out-Null
        [IO.File]::Copy($source, $target, $false)
    }
}
