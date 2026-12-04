[CmdletBinding()]
param([ValidateSet('x64','Win32','x86')] [string] $Platform = 'x64', [switch] $Trial, [switch] $TrialCapture, [switch] $Split, [switch] $DisplayOnly, [switch] $SearchOnly, [string]$BinDir)
if ($Split) { $Trial = $true }
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/PersonalTestBuild.ps1"
$run = (New-Item -ItemType Directory "$testRepo/build/wanxiang/settings-ui-$([Guid]::NewGuid().ToString('N'))").FullName
Write-Host "Work directory (kept on failure): $run"
$shared = if (!$DisplayOnly -and !$SearchOnly) { & "$testRepo/tools/wanxiang/Prepare.ps1" -Offline }
$program = New-TestProgram $run $Platform -Settings -BinDir $BinDir
$exe = "$program/WeaselSettings.exe"

Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class SettingsGuiTest {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string klass, string name);
    [DllImport("user32.dll")] public static extern IntPtr GetParent(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr hwnd, int id);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr hwnd, uint msg, IntPtr w, string l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr hwnd, uint msg, IntPtr w, StringBuilder l);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern bool RedrawWindow(IntPtr hwnd, IntPtr rect, IntPtr region, uint flags);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hwnd, IntPtr dc, int flags);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);
    public struct Rect { public int Left, Top, Right, Bottom; }
    public delegate bool EnumProc(IntPtr hwnd, IntPtr param);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc proc, IntPtr param);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hwnd, StringBuilder text, int length);
    [StructLayout(LayoutKind.Sequential)]
    public struct MonitorInfo { public int Size; public Rect Monitor, Work; public uint Flags; }
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr hwnd, uint flags);
    [DllImport("user32.dll")] public static extern bool GetMonitorInfoW(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd, out Rect rect);
    [DllImport("user32.dll")] public static extern int MapWindowPoints(IntPtr from, IntPtr to, ref Rect rect, uint count);
    public static Rect ClientBounds(IntPtr hwnd) {
        Rect rect;
        if (!GetClientRect(hwnd, out rect)) throw new Exception("No client rectangle");
        MapWindowPoints(hwnd, IntPtr.Zero, ref rect, 2);
        return rect;
    }
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    public static Rect WorkArea(IntPtr hwnd) {
        var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
        if (!GetMonitorInfoW(MonitorFromWindow(hwnd, 2), ref info)) throw new Exception("No monitor work area");
        return info.Work;
    }
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hwnd);
    [StructLayout(LayoutKind.Sequential)]
    public struct Point { public int X, Y; }
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr hwnd, uint flags);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint x, uint y, uint data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo info);
    [StructLayout(LayoutKind.Sequential)]
    public struct GuiThreadInfo {
        public int Size, Flags;
        public IntPtr Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public Rect CaretRect;
    }
    public static IntPtr Focus(int pid, IntPtr hwnd) {
        int actual;
        uint thread = GetWindowThreadProcessId(hwnd, out actual);
        var info = new GuiThreadInfo { Size = Marshal.SizeOf<GuiThreadInfo>() };
        return actual == pid && GetGUIThreadInfo(thread, ref info) ? info.Focus : IntPtr.Zero;
    }
    public static IntPtr Panel(int pid) { return FindWindow(pid, "WeaselPanel"); }
    public static IntPtr Dialog(int pid) { return FindWindow(pid, "#32770"); }
    private static IntPtr FindWindow(int pid, string klass) {
        IntPtr result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr hwnd, IntPtr lp) {
            int actual;
            GetWindowThreadProcessId(hwnd, out actual);
            if (actual != pid || !IsWindowVisible(hwnd)) return true;
            var text = new StringBuilder(32);
            GetClassNameW(hwnd, text, text.Capacity);
            if (text.ToString() != klass) return true;
            result = hwnd;
            return false;
        }, IntPtr.Zero);
        return result;
    }
}
"@
Add-Type -AssemblyName System.Drawing.Common

function Wait-Until([scriptblock] $Condition, [string] $Failure, [int] $Seconds = 12) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 50
    } while ($clock.Elapsed.TotalSeconds -lt $Seconds)
    throw $Failure
}

function Item([int] $Control) { [SettingsGuiTest]::GetDlgItem($hwnd, $Control) }
function Send([IntPtr] $Target, [uint32] $Message, [int] $W = 0, [int] $L = 0) {
    [void][SettingsGuiTest]::SendMessageW($Target, $Message, [IntPtr]$W, [IntPtr]$L)
}
function Choose([int] $Control, [int] $Index) {
    $item = Item $Control
    Send $item 0x014e $Index # CB_SETCURSEL
    [void][SettingsGuiTest]::SendMessageW($hwnd, 0x0111, [IntPtr](0x10000 + $Control), $item)
}
function Choose-Theme([string] $Name) {
    $index = [SettingsGuiTest]::SendMessageW((Item 103), 0x0158, [IntPtr](-1), $Name).ToInt32()
    if ($index -lt 0) { throw "Missing palette: $Name" }
    Choose 103 $index
}
function Click([IntPtr] $Target) {
    if (![SettingsGuiTest]::PostMessageW($Target, 0x00f5, [IntPtr]::Zero, [IntPtr]::Zero)) {
        throw 'Button message could not be posted'
    }
}
function Capture([string] $Name, [IntPtr] $Window = $hwnd) {
    $dpi = [SettingsGuiTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $rect = [SettingsGuiTest+Rect]::new()
    [void][SettingsGuiTest]::GetWindowRect($Window, [ref]$rect)
    [void][SettingsGuiTest]::RedrawWindow($Window, [IntPtr]::Zero, [IntPtr]::Zero, 0x185)
    $bitmap = [Drawing.Bitmap]::new(($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top))
    $graphics = [Drawing.Graphics]::FromImage($bitmap)
    try {
        $dc = $graphics.GetHdc()
        try { $ok = [SettingsGuiTest]::PrintWindow($Window, $dc, 2) } finally { $graphics.ReleaseHdc($dc) }
        if (!$ok) { Write-Warning "PrintWindow could not capture $Name"; return }
        $bitmap.Save("$run/$Name.png", [Drawing.Imaging.ImageFormat]::Png)
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
        [void][SettingsGuiTest]::SetThreadDpiAwarenessContext($dpi)
    }
}
function Read-Text([IntPtr] $Target) {
    $text = [Text.StringBuilder]::new(4096)
    [void][SettingsGuiTest]::SendMessageW($Target, 0x000d, [IntPtr]4096, $text)
    $text.ToString()
}
function Bounds([IntPtr] $Window) {
    $rect = [SettingsGuiTest+Rect]::new()
    if (![SettingsGuiTest]::GetWindowRect($Window, [ref]$rect)) { throw 'Cannot read window bounds' }
    $rect
}
function Mouse([IntPtr] $Window, [int] $X, [int] $Y) {
    $rect = Bounds $Window
    $point = [SettingsGuiTest+Point]@{ X = $rect.Left + $X; Y = $rect.Top + $Y }
    $hit = [SettingsGuiTest]::WindowFromPoint($point)
    if ($hit -ne $Window -and [SettingsGuiTest]::GetAncestor($hit, 2) -ne $Window) {
        throw "Mouse target $Window at ($($point.X),$($point.Y)) is covered by $hit"
    }
    if (![SettingsGuiTest]::SetCursorPos($point.X, $point.Y)) { throw 'Cannot move test cursor' }
    [SettingsGuiTest]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
    [SettingsGuiTest]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
}
function Key([byte] $Code) {
    if ([SettingsGuiTest]::GetForegroundWindow() -ne $hwnd -or
        [SettingsGuiTest]::Focus($p.Id, $hwnd) -ne (Item 114)) { throw 'Trial edit lost focus' }
    [SettingsGuiTest]::keybd_event($Code, 0, 0, [UIntPtr]::Zero)
    [SettingsGuiTest]::keybd_event($Code, 0, 2, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 55
}
function Type-Keys([string] $Keys) {
    foreach ($key in $Keys.ToUpperInvariant().ToCharArray()) {
        Key $(if ($key -eq '=') { 0xbb } else { [byte]$key })
    }
}
function Capture-Trial([string] $Name, [int] $Id) {
    if (!$TrialCapture) { return }
    if ([SettingsGuiTest]::SendMessageW($hwnd, 0x8003, [IntPtr]$Id, [IntPtr]::Zero) -ne 1) {
        throw 'Cannot capture trial frame; use an Xmake WeaselSettings build with WEASEL_TRIAL_CAPTURE enabled'
    }
    $bitmap = [Drawing.Bitmap]::new("$run/trial-frame-$Id.bmp")
    try {
        $bitmap.Save("$run/$Name.png", [Drawing.Imaging.ImageFormat]::Png)
        Write-Host "Captured ${Name}: $($bitmap.Width)x$($bitmap.Height), DPI $([SettingsGuiTest]::GetDpiForWindow($hwnd))"
    } finally { $bitmap.Dispose() }
}
function Verify-Split {
    $work = [SettingsGuiTest]::WorkArea($hwnd)
    $halfWidth = [int](($work.Right - $work.Left) / 2)
    $main = Bounds $hwnd
    $height = $main.Bottom - $main.Top
    $inputWindow = Item 114
    # Position an actual focused child at the split. The normal candidate
    # panel uses that control's screen rectangle and its real root owner.
    if (![SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr]::Zero, $work.Left, $work.Top, $halfWidth, $height, 0x14)) {
        throw 'Cannot size settings to half the monitor'
    }
    $client = [SettingsGuiTest]::ClientBounds($hwnd)
    $inputBounds = Bounds $inputWindow
    $inputHeight = $inputBounds.Bottom - $inputBounds.Top
    $anchorX = $client.Right - $client.Left - 2
    $anchorY = $inputBounds.Top - $client.Top
    if (![SettingsGuiTest]::SetWindowPos($inputWindow, [IntPtr]::Zero, $anchorX, $anchorY, 2, $inputHeight, 0x14)) {
        throw 'Cannot move the focused caret to the client divider'
    }
    Type-Keys 'ui='
    $panel = [SettingsGuiTest]::Panel($p.Id)
    $short = Bounds $panel
    Key 0x1b
    Type-Keys 'zzwx'
    $panel = [SettingsGuiTest]::Panel($p.Id)
    $long = Bounds $panel
    $caret = Bounds $inputWindow
    if ($long.Right -ne $client.Right -or $long.Left -lt $client.Left -or
        ($long.Bottom - $long.Top) -le ($short.Bottom - $short.Top) -or
        $caret.Left -ne ($client.Right - 2)) {
        throw 'Horizontal candidate did not wrap and snap to the half-width client'
    }
    Write-Host "工作区 [$($work.Left),$($work.Top),$($work.Right),$($work.Bottom)]"
    Write-Host "半屏客户区 [$($client.Left),$($client.Top),$($client.Right),$($client.Bottom)]"
    Write-Host "输入锚点 [$($caret.Left),$($caret.Top),$($caret.Right),$($caret.Bottom)]"
    Write-Host "横排候选 [$($long.Left),$($long.Top),$($long.Right),$($long.Bottom)]；短／长候选高度 $($short.Bottom-$short.Top) / $($long.Bottom-$long.Top)"
    Capture-Trial 'trial-split-divider' 7
    Mouse $panel (42 * $scale) ([int](($long.Bottom - $long.Top) * .52))
    Wait-Until { (Read-Text (Item 115)) -ceq $longPhrase } 'Split mouse click did not commit the long candidate'
    if ([SettingsGuiTest]::Focus($p.Id, $hwnd) -ne $inputWindow) { throw 'Split candidate stole focus' }

    # Keep the existing vertical / bottom-work-area scenario on the same
    # half-width owner. WM_MOVE repositions its ordinary candidate popup.
    Choose 105 1
    Type-Keys 'zzwx'
    $panel = [SettingsGuiTest]::Panel($p.Id)
    if (![SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr]::Zero, $work.Left,
                                        ($work.Bottom - $height), 0, 0, 0x15)) {
        throw 'Cannot place the owner at the work area bottom'
    }
    $client = [SettingsGuiTest]::ClientBounds($hwnd)
    $caret = Bounds $inputWindow
    $flipped = Bounds $panel
    if ($flipped.Bottom -gt $caret.Top -or $flipped.Top -lt $work.Top -or
        $flipped.Left -lt $client.Left -or $flipped.Right -gt $client.Right) {
        throw 'Bottom-edge placement escaped the half-width owner or failed to flip'
    }
    Write-Host "贴底上翻 [$($flipped.Left),$($flipped.Top),$($flipped.Right),$($flipped.Bottom)]，锚点上缘 $($caret.Top)"
    Capture-Trial 'trial-split-bottom' 8
    Key 0x1b
    Send (Item 100) 0x0100 0x28
    Send (Item 100) 0x0100 0x26
    Choose 105 0
}

function Write-Text([int] $Control, [string] $Text) {
    [void][SettingsGuiTest]::SendMessageW((Item $Control), 0x000c, [IntPtr]::Zero, $Text)
}
function Word-Count {
    [int][SettingsGuiTest]::SendMessageW((Item 107), 0x1004, [IntPtr]::Zero, [IntPtr]::Zero)
}
function Select-FirstWord {
    $list = Item 107
    [void][SettingsGuiTest]::SendMessageW($hwnd, 0x0028, $list, [IntPtr]1) # WM_NEXTDLGCTL
    Send $list 0x0100 0x24 # Home
    if (![SettingsGuiTest]::IsWindowEnabled((Item 118))) { throw 'List selection did not enable Edit' }
}
function Add-Word([string] $Name, [string] $Code, [string] $Weight, [int] $ExpectedCount) {
    Write-Text 109 $Name
    Write-Text 110 $Code
    Write-Text 117 $Weight
    Click (Item 111)
    Wait-Until { (Word-Count) -eq $ExpectedCount } "Could not add $Name"
}

function Set-MinimumSize {
    $old = [SettingsGuiTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
    try {
        $frame = Bounds $hwnd
        $client = [SettingsGuiTest]::ClientBounds($hwnd)
        $scale = [SettingsGuiTest]::GetDpiForWindow($hwnd) / 96
        $width = [int](860 * $scale) + $frame.Right - $frame.Left - $client.Right + $client.Left
        $height = [int](490 * $scale) + $frame.Bottom - $frame.Top - $client.Bottom + $client.Top
        if (![SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr]::Zero, 0, 0, $width, $height, 0x16)) {
            throw 'Cannot size settings to the minimum client area'
        }
    } finally {
        [void][SettingsGuiTest]::SetThreadDpiAwarenessContext($old)
    }
}

function Capture-MinimumWords {
    $dpi = [SettingsGuiTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $old = Bounds $hwnd
    try {
        Set-MinimumSize
        $list = Bounds (Item 107)
        $toolbar = Bounds (Item 118)
        $apply = Bounds (Item 1)
        if ($list.Bottom -ge $toolbar.Top -or $toolbar.Bottom -ge $apply.Top) {
            throw 'Word list, row actions and Apply overlap at minimum size'
        }
        Capture 'words-minimum'
    } finally {
        [void][SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr]::Zero, 0, 0,
            ($old.Right - $old.Left), ($old.Bottom - $old.Top), 0x16)
        [void][SettingsGuiTest]::SetThreadDpiAwarenessContext($dpi)
    }
}

function Open-Settings([string] $User, [switch] $Daily, [string] $Data = $shared) {
    $arguments = @('/workspace', "`"$Data`"", "`"$User`"")
    if (!$Daily) { $arguments = @('/first-run') + $arguments }
    $p = Start-Process -FilePath $exe -ArgumentList $arguments -PassThru
    Wait-Until { $p.Refresh(); $p.MainWindowHandle -ne 0 } 'Settings window did not open'
    return $p
}

function Choose-SettingsScope([string] $Name) {
    $index = [SettingsGuiTest]::SendMessageW((Item 138), 0x0158, [IntPtr](-1), $Name).ToInt32()
    if ($index -lt 0) { throw "Missing settings scope: $Name" }
    Choose 138 $index
}
function Test-SettingsSearch {
    $profile = (New-Item -ItemType Directory "$run/search-user").FullName
    Set-Content -LiteralPath "$profile/default.custom.yaml" -Encoding utf8 -NoNewline -Value 'patch: {schema_list: [{schema: probe_letters}]}'
    $scheme = Join-Path $profile "probe_letters.custom.yaml"
    $schemeYaml = 'patch: {menu/page_size: 6} # 手写方案补丁'
    Set-Content -LiteralPath $scheme -Value $schemeYaml -Encoding utf8 -NoNewline
    Add-Content -LiteralPath "$generic/probe_letters.schema.yaml" -Value @"
speller:
  algebra:
    - 'xform/^j$/jj/'
"@
    $p = Open-Settings $profile -Daily -Data $generic
    try {
        $hwnd = $p.MainWindowHandle
        $override = Item 231
        $pending = Item 232
        $effective = Item 233
        $scopeName = Item 234
        $targetFile = Item 235
        Set-MinimumSize
        Capture 'search-idle'
        Send $hwnd 0x8004 # Ctrl+F command
        Wait-Until { [SettingsGuiTest]::Focus($p.Id, $hwnd) -eq (Item 137) } 'Search shortcut did not focus the query'
        Capture 'search-focused'
        Send (Item 137) 0x0100 0x28 # Down
        if ([SettingsGuiTest]::Focus($p.Id, $hwnd) -ne (Item 139)) { throw 'Down did not focus search results' }
        Send (Item 139) 0x0100 0x1b # Escape
        if ([SettingsGuiTest]::Focus($p.Id, $hwnd) -ne (Item 100)) { throw 'Escape did not return to navigation' }
        Write-Text 137 '候选数 Rime 全局'
        if ((Read-Text $scopeName) -cne 'Rime 全局' -or (Read-Text $targetFile) -cne 'default.custom.yaml') {
            throw 'Search did not combine keywords or identify the global target'
        }
        Send (Item 137) 0x0100 0x0d # Enter on the first search result
        Wait-Until { [SettingsGuiTest]::IsWindowVisible((Item 132)) } 'Global candidate count did not route to its dedicated page'

        Write-Text 137 'MENU/PAGE_SIZE'
        Choose-SettingsScope '方案 · probe_letters'
        if ((Read-Text $targetFile) -cne 'probe_letters.custom.yaml' -or (Read-Text $override) -cne '6') {
            throw 'Schema search did not distinguish the user override'
        }
        Write-Text 140 '8'
        Click (Item 141)
        Wait-Until { (Read-Text $pending) -match '^8' } 'Schema scalar was not staged'
        if ((Get-Content -LiteralPath $scheme -Raw) -cne $schemeYaml) { throw 'Staging wrote the file early' }
        Capture 'search-scoped-draft'

        Write-Text 137 'speller/algebra'
        Click (Item 143)
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'Missing configuration editor'
        $dialog = [SettingsGuiTest]::Dialog($p.Id)
        $path = [SettingsGuiTest]::GetDlgItem($dialog, 221)
        $edit = [SettingsGuiTest]::GetDlgItem($dialog, 222)
        if ((Read-Text $path) -cne $scheme -or (Read-Text $edit) -cne $schemeYaml) {
            throw "Structured setting opened the wrong file or changed its contents: path=$(Read-Text $path); text=$(Read-Text $edit)"
        }
        Click ([SettingsGuiTest]::GetDlgItem($dialog, 224))
        Wait-Until { (Read-Text $edit) -match 'speller/algebra.*xform/\^j\$/jj/' } 'Missing usable patch example'
        if ((Get-Content -LiteralPath $scheme -Raw) -cne $schemeYaml) { throw 'Inserting an example wrote before Save' }
        Capture 'search-source-patch' $dialog
        [void][SettingsGuiTest]::SendMessageW($edit, 0x000c, [IntPtr]::Zero, (Read-Text $edit).Replace('/jj/', '/jjj/'))
        Click ([SettingsGuiTest]::GetDlgItem($dialog, 1))
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -eq 0 } 'Configuration editor could not save'
        if ((Get-Content -LiteralPath $scheme -Raw) -notmatch '# 手写方案补丁') { throw 'Saving lost the handwritten comment' }

        Click (Item 143)
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'Could not reopen an existing patch'
        $dialog = [SettingsGuiTest]::Dialog($p.Id)
        $edit = [SettingsGuiTest]::GetDlgItem($dialog, 222)
        $selection = [SettingsGuiTest]::SendMessageW($edit, 0x00b0, [IntPtr]::Zero, [IntPtr]::Zero).ToInt32()
        $start = $selection -band 0xffff
        $end = ($selection -shr 16) -band 0xffff
        if ($end -le $start -or (Read-Text $edit).Substring($start, $end - $start) -notmatch 'speller/algebra') {
            throw 'Editor did not select the existing patch key'
        }
        Click ([SettingsGuiTest]::GetDlgItem($dialog, 2))
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -eq 0 } 'Configuration editor did not close'
        Write-Text 137 'menu/page_size probe_letters'
        if ((Read-Text $pending) -notmatch '^8.*文件已保存') { throw 'File save lost the existing draft or its deployment state' }

        Click (Item 146)
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'Missing new application dialog'
        $dialog = [SettingsGuiTest]::Dialog($p.Id)
        [void][SettingsGuiTest]::SendMessageW([SettingsGuiTest]::GetDlgItem($dialog, 211), 0x000c, [IntPtr]::Zero, 'Acceptance-Editor.exe')
        Click ([SettingsGuiTest]::GetDlgItem($dialog, 1))
        Wait-Until { (Read-Text $scopeName) -match 'acceptance-editor\.exe' -and (Read-Text $pending) -ceq 'true' } 'New application rule was not scoped and staged'
        Start-Sleep -Milliseconds 250 # Let themed controls finish the activation transition.
        Capture 'search-new-application'
        if (Test-Path "$profile/weasel.custom.yaml") { throw 'New application rule wrote before Apply' }

        Click (Item 1)
        Wait-Until {
            if (($dialog = [SettingsGuiTest]::Dialog($p.Id)) -ne 0) {
                throw "Search Apply failed: $(Read-Text ([SettingsGuiTest]::GetDlgItem($dialog, 65535)))"
            }
            (Read-Text (Item 121)) -eq '已应用。'
        } 'Search draft and external change did not deploy together' 95
        $compiledScheme = Get-Content "$profile/build/probe_letters.schema.yaml" -Raw
        if ($compiledScheme -notmatch 'page_size: 8' -or $compiledScheme -notmatch 'xform/\^j\$/jjj/' -or
            (Get-Content "$profile/build/weasel.yaml" -Raw) -notmatch 'acceptance-editor\.exe["]?:(?s:.*?)ascii_mode: true') {
            throw 'Compiled files did not use the staged scope overrides'
        }
        Write-Text 137 'menu/page_size probe_letters'
        Choose-SettingsScope '所有作用域'
        if ((Read-Text $effective) -notmatch '^8') { throw 'Search did not reload the deployed scalar value' }
        Choose-SettingsScope '方案 · probe_letters'
        Write-Text 137 'page_size'
        Start-Sleep -Milliseconds 250 # Let themed controls finish the enabled-state transition.
        Capture 'search-deployed-value'
        Write-Text 137 'speller/algebra'
        Click (Item 149)
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'Missing read-only compiled configuration'
        $dialog = [SettingsGuiTest]::Dialog($p.Id)
        $compiledPath = Read-Text ([SettingsGuiTest]::GetDlgItem($dialog, 221))
        $compiledText = Read-Text ([SettingsGuiTest]::GetDlgItem($dialog, 222))
        if ($compiledPath -notlike '*\search-user\build\probe_letters.schema.yaml' -or
            $compiledText -notmatch 'xform/\^j\$/jjj/' -or
            [SettingsGuiTest]::IsWindowVisible([SettingsGuiTest]::GetDlgItem($dialog, 1))) {
            throw 'Compiled configuration did not show the deployed rule as read-only'
        }
        Click ([SettingsGuiTest]::GetDlgItem($dialog, 2))
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -eq 0 } 'Read-only configuration did not close'

        $frontend = "$profile/weasel.custom.yaml"
        $frontendText = Get-Content -LiteralPath $frontend -Raw
        Set-Content -LiteralPath $frontend -Value ($frontendText.Replace('"true"', '"false"')) -Encoding utf8 -NoNewline
        Wait-Until { (Read-Text (Item 121)) -match '配置文件已保存' -and [SettingsGuiTest]::IsWindowEnabled((Item 1)) } 'External-only save did not enable Apply'
        Click (Item 1)
        Wait-Until {
            if ([SettingsGuiTest]::Dialog($p.Id) -ne 0) { throw 'External-only deployment failed' }
            (Read-Text (Item 121)) -eq '已应用。'
        } 'External-only change was not deployed' 95
        if ((Get-Content "$profile/build/weasel.yaml" -Raw) -notmatch 'acceptance-editor\.exe["]?:(?s:.*?)ascii_mode: false') {
            throw 'External-only deployment did not update the compiled application rule'
        }

        Write-Text 137 'menu/page_size probe_letters'
        Write-Text 140 '9'
        Click (Item 141)
        Wait-Until { (Read-Text $pending) -match '^9' } 'Could not stage a second scalar change'
        $externalScheme = (Get-Content -LiteralPath $scheme -Raw).Replace('"8"', '"7"')
        if ($externalScheme -notmatch '"7"') { throw 'Fixture did not change the overridden numeric value' }
        Set-Content -LiteralPath $scheme -Value $externalScheme -Encoding utf8 -NoNewline
        Wait-Until { (Read-Text $override) -ceq '7' -and (Read-Text $pending) -match '^9\s+（文件已保存，待部署）$' } 'External change hid the conflicting draft'
        Click (Item 1)
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'Same-key conflict was not reported'
        $dialog = [SettingsGuiTest]::Dialog($p.Id)
        if ((Read-Text ([SettingsGuiTest]::GetDlgItem($dialog, 65535))) -notmatch 'probe_letters.custom.yaml') {
            throw 'Conflict did not identify the edited file'
        }
        Capture 'search-conflict' $dialog
        [void][SettingsGuiTest]::PostMessageW($dialog, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
        Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -eq 0 } 'Conflict dialog did not close'
        if ((Read-Text $pending) -notmatch '^9' -or (Get-Content -LiteralPath $scheme -Raw) -cne $externalScheme) {
            throw 'Conflict changed the draft or overwrote the external edit'
        }
        Click (Item 148)
        Wait-Until { (Read-Text $pending) -match '^—.*文件已保存' } 'Discarding this draft did not clear the conflicting edit'
        Click (Item 1)
        Wait-Until { (Read-Text $effective) -match '^7' } 'Could not deploy after resolving the conflict' 95
        Click (Item 142)
        Wait-Until { (Read-Text $pending) -match '^移除覆盖' } 'Could not stage removal of the override'
        Click (Item 1)
        Wait-Until {
            if ([SettingsGuiTest]::Dialog($p.Id) -ne 0) { throw 'Removing the scalar override failed' }
            (Read-Text $override) -ceq '无' -and (Read-Text (Item 121)) -eq '已应用。'
        } 'Removed override did not return to inheritance' 95
        if ((Get-Content -LiteralPath $scheme -Raw) -notmatch 'jjj/.*# 手写方案补丁') {
            throw 'Removal changed the unrelated rule or removed its handwritten comment'
        }
        Click (Item 2)
        if (!$p.WaitForExit(5000)) { throw 'Deployed search window did not close' }
    } finally {
        if (!$p.HasExited) { $p.Kill() }
    }
    Write-Host 'Passed: settings search, scoped values, dedicated page, file editing and compiled preview, application rule, external-only deployment, conflict recovery'
}


# Exercise the same generic window as a standard (non-Wanxiang) installation.
$generic = New-GenericSettingsData $run
if (!$DisplayOnly) { Test-SettingsSearch }
if ($SearchOnly) { Remove-TestRun $run -KeepImages; return }
$p = Open-Settings "$run/display-only" -Daily -Data $generic
$previousDpi = [SettingsGuiTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
try {
    $hwnd = $p.MainWindowHandle
    $dpi = [SettingsGuiTest]::GetDpiForWindow($hwnd)
    Set-MinimumSize
    Write-Host "显示验收：$dpi DPI，最小客户区 860 × 490 DIP"
    Capture 'schemes-minimum'
    Send (Item 100) 0x0100 0x28
    Write-Text 104 '48'
    Choose-Theme '青天／Azure'
    $darkIndex = [SettingsGuiTest]::SendMessageW((Item 122), 0x0158, [IntPtr](-1), '墨池／Ink').ToInt32()
    if ($darkIndex -lt 0) { throw 'Missing Ink palette' }
    Choose 122 $darkIndex
    Click (Item 128)
    Wait-Until { [SettingsGuiTest]::IsWindowVisible((Item 105)) } 'No display preferences'
    Choose 105 2 # vertical text (not an ordinary vertical list)
    $hostWindow = [IntPtr]::Zero
    do {
        $hostWindow = [SettingsGuiTest]::FindWindowExW($hwnd, $hostWindow, 'Static', $null)
        if ($hostWindow -eq [IntPtr]::Zero) { throw 'No embedded real WeaselPanel' }
        $panel = [SettingsGuiTest]::FindWindowExW($hostWindow, [IntPtr]::Zero, 'WeaselPanel', 'WeaselPanel')
    } until ($panel -ne [IntPtr]::Zero)
    $viewport = [SettingsGuiTest]::ClientBounds($hostWindow)
    $original = Bounds $panel
    if ($original.Bottom -gt $viewport.Bottom) {
        Send $hostWindow 0x115 7 # WM_VSCROLL / SB_BOTTOM
        $end = Bounds $panel
        if ($end.Top -ge $original.Top -or $end.Bottom -gt $viewport.Bottom + 1) { throw 'Cannot scroll to the last pixel of the preview' }
    }
    Capture 'vertical-light-minimum'
    Choose 134 1
    Capture 'vertical-dark-minimum'
    Send (Item 100) 0x0100 0x28
    if ([SettingsGuiTest]::IsWindowVisible((Item 107))) { throw 'Generic workspace offered the Wanxiang word editor' }
    Send (Item 100) 0x0100 0x28
    Capture 'shortcuts-minimum'
    $page = [IntPtr]::Zero
    do {
        $page = [SettingsGuiTest]::FindWindowExW($hwnd, $page, 'Weasel.RimeOptionsPage', $null)
        if ($page -eq [IntPtr]::Zero) { throw 'No visible shortcuts page' }
    } until ([SettingsGuiTest]::IsWindowVisible($page))
    $menuKeys = [SettingsGuiTest]::GetDlgItem($page, 6)
    $resetKeys = [SettingsGuiTest]::GetDlgItem($page, 7)
    $inherited = Read-Text $menuKeys
    if (!$inherited -or [SettingsGuiTest]::IsWindowEnabled($resetKeys)) { throw 'Expected inherited menu keys' }
    [void][SettingsGuiTest]::SendMessageW($menuKeys, 0x000c, [IntPtr]::Zero, 'F6')
    if (![SettingsGuiTest]::IsWindowEnabled($resetKeys)) { throw 'Menu key override did not enable reset' }
    Click $resetKeys
    Wait-Until { (Read-Text $menuKeys) -ceq $inherited -and ![SettingsGuiTest]::IsWindowEnabled($resetKeys) } 'Reset did not restore inherited menu keys'
    Click (Item 2)
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'Missing discard dialog'
    Click ([SettingsGuiTest]::GetDlgItem([SettingsGuiTest]::Dialog($p.Id), 6))
    if (!$p.WaitForExit(5000) -or (Test-Path "$run/display-only")) { throw 'Display-only run wrote to the workspace' }
} finally {
    [void][SettingsGuiTest]::SetThreadDpiAwarenessContext($previousDpi)
    if (!$p.HasExited) { $p.Kill() }
}
if ($DisplayOnly) { Remove-TestRun $run -KeepImages; return }
$p = Open-Settings "$run/cancelled"
try {
    $hwnd = $p.MainWindowHandle
    $version = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion
    if ($p.MainWindowTitle -cne "小狼毫设置 $version") {
        throw "Unexpected settings title: $($p.MainWindowTitle)"
    }
    if ([SettingsGuiTest]::IsWindowEnabled((Item 1))) { throw 'Fresh setup picked a layout automatically' }
    Capture 'input'
    Choose 101 1 # Natural Code, by explicit selection.
    Click (Item 2)
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'No discard confirmation'
    Click ([SettingsGuiTest]::GetDlgItem([SettingsGuiTest]::Dialog($p.Id), 6)) # IDYES
    if (!$p.WaitForExit(5000) -or (Test-Path "$run/cancelled")) { throw 'Cancel wrote the user directory' }
} finally {
    if (!$p.HasExited) { $p.Kill() }
}

$profile = New-Item -ItemType Directory "$run/user"
$oldList = "patch:`n  schema_list: [{schema: luna_pinyin}, {schema: wanxiang_english}]`n  menu/page_size: 6"
Set-Content "$profile/default.custom.yaml" $oldList -Encoding utf8 -NoNewline
$longPhrase = '这是一条用来验收候选窗缩写与上屏原文相互独立的固定短语，键盘和鼠标都应该完整保留这句话，包括最后的标点。'
$p = Open-Settings "$run/user"
try {
    $hwnd = $p.MainWindowHandle
    Choose 101 0
    Send (Item 100) 0x0100 0x28 # down arrow in the navigation list
    if (![SettingsGuiTest]::IsWindowVisible((Item 103))) { throw 'Appearance tab did not open' }
    if ([SettingsGuiTest]::IsWindowEnabled((Item 114))) { throw 'Undeployed trial must not fall back to full pinyin' }
    Choose-Theme '墨夜'
    [void][SettingsGuiTest]::SendMessageW((Item 104), 0x000c, [IntPtr]::Zero, '18')
    Capture 'appearance'
    Send (Item 100) 0x0100 0x28
    if (![SettingsGuiTest]::IsWindowVisible((Item 109))) { throw 'Words tab did not open' }
    [void][SettingsGuiTest]::SendMessageW((Item 109), 0x000c, [IntPtr]::Zero, '验收邮箱')
    [void][SettingsGuiTest]::SendMessageW((Item 110), 0x000c, [IntPtr]::Zero, 'yx')
    Click (Item 111)
    Wait-Until { [SettingsGuiTest]::SendMessageW((Item 107), 0x1004, [IntPtr]::Zero, [IntPtr]::Zero) -eq 1 } 'Word was not added'
    if ($Trial) {
        [void][SettingsGuiTest]::SendMessageW((Item 109), 0x000c, [IntPtr]::Zero, $longPhrase)
        [void][SettingsGuiTest]::SendMessageW((Item 110), 0x000c, [IntPtr]::Zero, 'zzwx')
        Click (Item 111)
        Wait-Until { [SettingsGuiTest]::SendMessageW((Item 107), 0x1004, [IntPtr]::Zero, [IntPtr]::Zero) -eq 2 } 'Long phrase was not added'
    }
    $baseCount = Word-Count
    Add-Word '验收备用' 'zzqm' '4321' ($baseCount + 1)
    Add-Word '临时移除' 'zzqk' '200' ($baseCount + 2)
    Write-Text 116 'ZZQK'
    if ((Word-Count) -ne 1) { throw 'Code filter did not return the temporary row' }
    Select-FirstWord
    Click (Item 112)
    Wait-Until { (Word-Count) -eq 0 } 'Filtered remove did not remove the matching row'
    Write-Text 116 '备用'
    Select-FirstWord
    Send (Item 107) 0x0100 0x71 # F2
    if ((Read-Text (Item 109)) -cne '验收备用' -or (Read-Text (Item 117)) -ne '4321') {
        throw 'Filtered F2 loaded the wrong row or lost its weight'
    }
    Write-Text 117 '999'
    Send (Item 117) 0x0100 0x1b # Esc in the editor
    Wait-Until { [SettingsGuiTest]::IsWindowEnabled((Item 118)) } 'Esc did not cancel editing or restore the selection'
    Click (Item 118)
    Wait-Until { (Read-Text (Item 117)) -eq '4321' } 'Cancel edit changed the original weight'
    Click (Item 119)
    Wait-Until { [SettingsGuiTest]::IsWindowEnabled((Item 118)) } 'Cancel edit did not end editing'

    Write-Text 116 '邮箱'
    Select-FirstWord
    Click (Item 118)
    Wait-Until { (Read-Text (Item 109)) -ceq '验收邮箱' } 'Filtered edit loaded the wrong row'
    if ((Read-Text (Item 117)) -ne '100') { throw 'New word did not get the default weight' }
    Write-Text 109 '验收备用'
    Write-Text 110 'zzqm'
    Click (Item 111)
    Wait-Until { (Read-Text (Item 121)) -match '未替换原词条' } 'Duplicate edit did not report the conflict'
    Write-Text 109 '验收新邮箱'
    Write-Text 117 '10000000'
    Click (Item 111)
    Wait-Until { (Read-Text (Item 121)) -match '权重必须' } 'Invalid weight was accepted'
    Write-Text 117 '987654'
    Capture 'words-edit'
    Click (Item 111)
    Wait-Until { (Read-Text (Item 121)) -match '已存入草稿' } 'Valid edit was not saved to draft'
    Write-Text 116 'zzqm'
    if ((Word-Count) -ne 2) { throw 'Editing removed the other word with the same code' }
    Write-Text 116 ''
    if ((Word-Count) -ne ($baseCount + 1)) { throw 'Unexpected number of rows after editing and removing' }
    Choose 108 1
    Add-Word '李小明' 'li xiao ming' '850' ($baseCount + 2)
    Add-Word '李晓明' 'li xiao ming' '730' ($baseCount + 3)
    Write-Text 116 'LI XIAO MING'
    if ((Word-Count) -ne 2) { throw 'Search did not match pinyin without tone marks' }
    Write-Text 116 '小明'
    Select-FirstWord
    Click (Item 118)
    Wait-Until { (Read-Text (Item 109)) -ceq '李小明' } 'Wrong phonetic row opened'
    Write-Text 110 'li xiao min'
    Send (Item 110) 0x0100 0x0d # Enter saves the current edit to draft
    Wait-Until { (Read-Text (Item 121)) -match '已存入草稿' } 'Enter did not save the phonetic edit'
    Write-Text 116 'li xiao min'
    if ((Word-Count) -ne 2) { throw 'Pinyin substring search lost a homophone' }
    Write-Text 116 ''
    Choose 108 0
    Capture 'words'
    Capture-MinimumWords
    if ((Get-Content "$profile/default.custom.yaml" -Raw) -cne $oldList -or
        (Test-Path "$profile/wanxiang.custom.yaml")) { throw 'Draft wrote to disk before Apply' }
    Click (Item 1)
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'No migration preview'
    $preview = [SettingsGuiTest]::Dialog($p.Id)
    Capture 'migration' $preview
    Click ([SettingsGuiTest]::GetDlgItem($preview, 7)) # IDNO
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -eq 0 } 'Migration preview did not dismiss'
    if ((Get-Content "$profile/default.custom.yaml" -Raw) -cne $oldList) { throw 'Declining migration changed the list' }
    Click (Item 1)
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'No migration preview on retry'
    Click ([SettingsGuiTest]::GetDlgItem([SettingsGuiTest]::Dialog($p.Id), 6)) # IDYES
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -eq 0 } 'Migration confirmation did not dismiss'
    Wait-Until {
        if (($dialog = [SettingsGuiTest]::Dialog($p.Id)) -ne 0) {
            $prompt = [Text.StringBuilder]::new(4096)
            [void][SettingsGuiTest]::SendMessageW([SettingsGuiTest]::GetDlgItem($dialog, 65535), 0x000d, [IntPtr]4096, $prompt)
            throw "Apply showed a deployment error ($($prompt.ToString()))"
        }
        (Test-Path "$run/user/build/weasel.yaml") -and
            [SettingsGuiTest]::IsWindowEnabled((Item 2)) -and
            ![SettingsGuiTest]::IsWindowEnabled((Item 1))
    } 'GUI Apply did not finish' 95
    if ((Get-Content "$run/user/default.custom.yaml" -Raw) -notmatch '(?m)^  menu/page_size: 6\r?$') {
        throw 'Apply overwrote the unrelated hand-written YAML patch'
    }
    $names = Get-Content "$run/user/weasel_settings_names.dict.yaml" -Raw
    if ($names -notmatch "李小明`t[^`t]+(?<!g)`t850" -or $names -notmatch "李晓明`t[^`t]+g`t730") {
        throw 'Deployment lost the pronunciation edit or the homophone'
    }
    $dictionary = Get-Content "$run/user/weasel_settings_fixed.dict.yaml" -Raw
    if ((Get-Content "$run/user/weasel.custom.yaml" -Raw) -notmatch 'style/font_point: ["'']?18["'']?' -or
        $dictionary -notmatch "验收新邮箱`tzzqm`t987654" -or $dictionary -notmatch "验收备用`tzzqm`t4321" -or
        $dictionary -match '临时移除|验收邮箱') {
        throw 'Deployment did not save the GUI draft'
    }
    Click (Item 2)
    if (!$p.WaitForExit(5000)) { throw 'Applied window did not close' }
    $p = Open-Settings "$run/user" -Daily
    $hwnd = $p.MainWindowHandle
    Send (Item 100) 0x0100 0x28
    Send (Item 100) 0x0100 0x28
    Write-Text 116 '新邮箱'
    if ((Word-Count) -ne 1) { throw 'Reopened list does not contain the edited row' }
    Select-FirstWord
    Click (Item 118)
    Wait-Until { (Read-Text (Item 110)) -eq 'zzqm' -and (Read-Text (Item 117)) -eq '987654' } 'Reopened fields did not retain the edited code or weight'
    Click (Item 119)
    Wait-Until { [SettingsGuiTest]::IsWindowEnabled((Item 118)) } 'Cancel edit did not end after reopening'
    if ($Trial) {
        $beforeTrial = Get-ChildItem "$run/user" -Recurse -File |
            ForEach-Object { "$($_.FullName) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" }
        $previousDpi = [SettingsGuiTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
        try {
            Send (Item 100) 0x0100 0x26
            if (![SettingsGuiTest]::IsWindowEnabled((Item 114))) { throw 'Trial unavailable after Apply' }
            $scale = [SettingsGuiTest]::GetDpiForWindow($hwnd) / 96
            # Keep the isolated test target above other desktop windows
            # while sending physical input. Mouse also checks the target.
            [void][SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr](-1), 0, 0, 0, 0, 3)
            [void][SettingsGuiTest]::SetForegroundWindow($hwnd)
            Mouse (Item 114) (18 * $scale) (13 * $scale)
            Wait-Until { [SettingsGuiTest]::Focus($p.Id, $hwnd) -eq (Item 114) } 'Cannot focus trial edit'
            Send (Item 114) 0 # Wait for setup in WM_SETFOCUS.
            if ($Split) {
                Verify-Split
            } else {
                Type-Keys 'nihc'
                Key 0x20
                Wait-Until { (Read-Text (Item 115)) -ceq '你好' -or $p.HasExited } 'Trial nihc did not commit 你好'
                if ($p.HasExited) { throw "Trial exited: $($p.ExitCode)" }
                Write-Host '小鹤 nihc → 你好'
                Type-Keys 'zzqm'
                Key 0x31
                Wait-Until { (Read-Text (Item 115)) -ceq '你好验收新邮箱' } 'Reopened real candidate did not commit the edited phrase'
                Write-Host '重开后 zzqm → 验收新邮箱'
                Send (Item 100) 0x0100 0x28
                Send (Item 100) 0x0100 0x26
                Mouse (Item 114) (18 * $scale) (13 * $scale)
                Wait-Until { [SettingsGuiTest]::Focus($p.Id, $hwnd) -eq (Item 114) } 'Cannot refocus trial edit'
                Send (Item 114) 0

                Type-Keys 'ui='
                $panel = [SettingsGuiTest]::Panel($p.Id)
                if ($panel -eq [IntPtr]::Zero) { throw 'No rendered candidate window' }
                Capture-Trial 'trial-ink-page2' 1
                Choose-Theme '纸白'
                Start-Sleep -Milliseconds 250
                Capture-Trial 'trial-paper-page2' 2
                $normal = Bounds $panel
                [void][SettingsGuiTest]::SendMessageW((Item 104), 0x000c, [IntPtr]::Zero, '24')
                [void][SettingsGuiTest]::SendMessageW((Item 106), 0x000c, [IntPtr]::Zero, '22')
                $larger = Bounds $panel
                if (($larger.Bottom - $larger.Top) -le ($normal.Bottom - $normal.Top)) {
                    throw 'The live candidate window did not respond to font/spacing changes'
                }
                Capture-Trial 'trial-font-spacing' 5
                [void][SettingsGuiTest]::SendMessageW((Item 104), 0x000c, [IntPtr]::Zero, '18')
                [void][SettingsGuiTest]::SendMessageW((Item 106), 0x000c, [IntPtr]::Zero, '14')
                Choose 105 1 # Vertical
                Start-Sleep -Milliseconds 250
                Capture-Trial 'trial-paper-vertical' 3
                Key 0x32
                $page2 = (Read-Text (Item 115))
                if ($page2 -cne '市') { throw "Page-two key 2 expected 市, got $page2" }
                Write-Host "ui=，第 2 项 → $page2"

                # Use a fresh trial so the keyboard commit cannot learn a new
                # ordering for the same code before we test the mouse.
                Send (Item 100) 0x0100 0x28
                Send (Item 100) 0x0100 0x26
                Mouse (Item 114) (18 * $scale) (13 * $scale)
                Wait-Until { [SettingsGuiTest]::Focus($p.Id, $hwnd) -eq (Item 114) } 'Cannot refocus trial edit'
                Send (Item 114) 0
                Type-Keys 'ui='
                $panel = [SettingsGuiTest]::Panel($p.Id)
                $rect = Bounds $panel
                Mouse $panel (32 * $scale) ([int](($rect.Bottom - $rect.Top) * .37))
                Start-Sleep -Milliseconds 200
                if ((Read-Text (Item 115)) -cne $page2) {
                    throw "Mouse on page two expected $page2, got '$(Read-Text (Item 115))'"
                }
                Write-Host "ui=，鼠选第 2 项 → $page2"
                Key 0x1b

                Type-Keys 'zzwx'
                $panel = [SettingsGuiTest]::Panel($p.Id)
                if ($panel -eq [IntPtr]::Zero) { throw 'No rendered long candidate' }
                Capture-Trial 'trial-long-candidate' 4
                $old = Bounds $hwnd
                $work = [SettingsGuiTest]::WorkArea($hwnd)
                $right = $work.Right - ($old.Right - $old.Left)
                $bottom = $work.Bottom - ($old.Bottom - $old.Top)
                # SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE
                if (![SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr]::Zero, $right, $bottom, 0, 0, 0x15)) {
                    throw 'Cannot position settings at work-area edge'
                }
                $anchor = Bounds (Item 114)
                $flipped = Bounds $panel
                if ($flipped.Bottom -gt $anchor.Top -or $flipped.Top -lt $work.Top -or
                    $flipped.Left -lt $work.Left -or $flipped.Right -gt $work.Right) {
                    throw 'Candidate popup did not flip above the trial field within the work area'
                }
                Capture-Trial 'trial-bottom-edge' 6
                [void][SettingsGuiTest]::SetWindowPos($hwnd, [IntPtr]::Zero, $old.Left, $old.Top, 0, 0, 0x15)
                Write-Host '候选窗贴底时翻到输入框上方，仍在工作区内'

                Key 0x31
                $prefix = "$page2$longPhrase"
                if ((Read-Text (Item 115)) -cne $prefix) { throw 'Keyboard long commit was altered' }
                Type-Keys 'zzwx'
                $panel = [SettingsGuiTest]::Panel($p.Id)
                $rect = Bounds $panel
                Mouse $panel (42 * $scale) ([int](($rect.Bottom - $rect.Top) * .30))
                Wait-Until { (Read-Text (Item 115)) -ceq "$prefix$longPhrase" } 'Mouse long commit was missing or altered'
                if ([SettingsGuiTest]::Focus($p.Id, $hwnd) -ne (Item 114)) { throw 'Candidate click stole focus' }
                Write-Host "键盘与鼠标均上屏完整短语：$longPhrase"

                Type-Keys 'nihc'
                Key 0x1b
                Wait-Until { [SettingsGuiTest]::Panel($p.Id) -eq [IntPtr]::Zero } 'Escape left candidates visible'
                if ((Read-Text (Item 115)) -cne "$prefix$longPhrase") {
                    throw "Escape changed the committed result: '$(Read-Text (Item 115))'"
                }
                Send (Item 100) 0x0100 0x28
                if ((Read-Text (Item 115)) -or [SettingsGuiTest]::Panel($p.Id) -ne [IntPtr]::Zero) { throw 'Page switch retained the trial' }
                # Revert only the preview changes, so Close has no draft to discard.
                Send (Item 100) 0x0100 0x26
                Choose-Theme '墨夜'
                Choose 105 0
            }
            $afterTrial = Get-ChildItem "$run/user" -Recurse -File |
                ForEach-Object { "$($_.FullName) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" }
            if (Compare-Object $beforeTrial $afterTrial) { throw 'Trial modified deployed user files' }
            if (Get-ChildItem $env:TEMP -Directory -Filter "WeaselTrial-$($p.Id)-*") {
                throw 'A private trial workspace was not removed'
            }
            Write-Host '试打没有写入部署用户目录；切页释放了临时工作区'
        } finally {
            [void][SettingsGuiTest]::SetThreadDpiAwarenessContext($previousDpi)
        }
    }
    if ([SettingsGuiTest]::IsWindowVisible((Item 114))) {
        Send (Item 100) 0x0100 0x28
    }
    Select-FirstWord
    Click (Item 118)
    Wait-Until { (Read-Text (Item 110)) -eq 'zzqm' } 'Cannot start the discard test'
    Write-Text 110 'zzcancel'
    Click (Item 111)
    Wait-Until { (Read-Text (Item 121)) -match '已存入草稿' } 'Discard test could not save to draft'
    Click (Item 2)
    Wait-Until { [SettingsGuiTest]::Dialog($p.Id) -ne 0 } 'No discard confirmation for edited row'
    Click ([SettingsGuiTest]::GetDlgItem([SettingsGuiTest]::Dialog($p.Id), 6))
    if (!$p.WaitForExit(5000) -or
        (Get-Content "$run/user/weasel_settings_fixed.dict.yaml" -Raw) -cne $dictionary) {
        throw 'Cancel persisted an edited draft'
    }
} finally {
    if (!$p.HasExited) { $p.Kill() }
}
Remove-TestRun $run -KeepImages
Write-Host 'Passed: first-run GUI, filtered edit/remove, conflicts, real isolated Apply and reopen, cancellation'
