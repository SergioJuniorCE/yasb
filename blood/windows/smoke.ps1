# Runs a real bar and drives it with yasbc. Leaves a log and screenshots in -Out.
param([Parameter(Mandatory)] [string] $Bin, [Parameter(Mandatory)] [string] $Out, [string] $Player)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$Bin = (Resolve-Path $Bin).Path
$env:YASB_CONFIG_HOME = Join-Path $Out 'config'

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -Namespace Native -Name Win -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
[DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint x, uint y, uint data, UIntPtr extra);
[DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
public struct RECT { public int L, T, R, B; }
'@
[Native.Win]::SetProcessDPIAware() | Out-Null

function Shot($name) {
    $b = [Windows.Forms.SystemInformation]::VirtualScreen
    $bmp = [Drawing.Bitmap]::new($b.Width, $b.Height)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($b.Location, [Drawing.Point]::Empty, $b.Size)
    $bmp.Save((Join-Path $Out "$name.png"))
}
$dumps = Join-Path ([IO.Path]::GetTempPath()) 'yasb-dumps'
if ($env:CI) {
    $key = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\BloodSB.exe'
    New-Item -Force $key | Out-Null
    Set-ItemProperty $key DumpFolder $dumps
    Set-ItemProperty $key DumpType 2 -Type DWord
}
function Yasbc {
    $text = & "$Bin/yasbc.exe" @args 2>&1 | Out-String
    Write-Host "> yasbc $args`n$text"
    if ($LASTEXITCODE -ne 0) { throw "yasbc $args exited with $LASTEXITCODE" }
    $text
}
function Wait-For($what, [scriptblock] $test) {
    foreach ($i in 1..50) { if (& $test) { Write-Host "ok: $what"; return }
        if ($bar -and $bar.HasExited) { throw ('yasb ended with 0x{0:X8} while waiting for: {1}' -f $bar.ExitCode, $what) }
        Start-Sleep -Milliseconds 200 }
    throw "Never happened: $what"
}
function Bar($n) { [Native.Win]::FindWindowW([NullString]::Value, "YasbBar $n") }
function Rect($h) {
    $r = [Native.Win+RECT]::new()
    [Native.Win]::GetWindowRect($h, [ref] $r) | Out-Null
    $r
}
function WorkTop { [Windows.Forms.Screen]::PrimaryScreen.WorkingArea.Top }

Yasbc --version | Out-Null
Yasbc readings | Out-Null
Yasbc monitor-info | Out-Null

$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
function Entry { (Get-ItemProperty $run -Name YASB -ErrorAction SilentlyContinue).YASB }
Yasbc enable-autostart | Out-Null
if ((Entry) -ne "`"$Bin\BloodSB.exe`"") { throw "Autostart is $(Entry)" }
Yasbc enable-autostart --user-qml | Out-Null
if ((Entry) -ne "`"$Bin\BloodSB.exe`" --user-qml") { throw "Autostart is $(Entry)" }
Yasbc disable-autostart | Out-Null
if (Entry) { throw 'Autostart is still on' }
Set-ItemProperty $run -Name YASB -Value 'C:\other\yasb.exe'
& "$Bin/yasbc.exe" disable-autostart 2>$null
if (-not (Entry)) { throw "Another program's autostart is gone" }
Remove-ItemProperty $run -Name YASB

# A pin of YASB 3's, which the taskbar starts from
if ($Player) {
    $pins = Join-Path $env:LOCALAPPDATA 'YASB\services\taskbar\pins.json'
    New-Item -ItemType Directory -Force (Split-Path $pins) | Out-Null
    $id = "path:$env:SystemRoot\System32\notepad.exe"
    @{ pinned_apps = @{ $id = @{ title = 'Notepad' } }; pinned_order = @($id) } | ConvertTo-Json -Depth 4 | Set-Content $pins
}

$before = WorkTop
$bar = if (Test-Path "$Bin/bloodqt.dll") { Start-Process "$Bin/BloodSB.exe" -ArgumentList '--user-qml' -PassThru -RedirectStandardError "$Out/stderr.txt" } else { Start-Process "$Bin/BloodSB.exe" -PassThru -RedirectStandardError "$Out/stderr.txt" }
try {
    Wait-For 'the first bar is on screen' { (Bar 1) -ne 0 -and [Native.Win]::IsWindowVisible((Bar 1)) }
    Start-Sleep 3
    Shot 'bar'
    $r = Rect (Bar 1)
    Write-Host "bar at $($r.L),$($r.T) to $($r.R),$($r.B); work area top $before -> $(WorkTop)"
    $front = [uint32] 0
    [Native.Win]::GetWindowThreadProcessId([Native.Win]::GetForegroundWindow(), [ref] $front) | Out-Null
    if ($front -eq $bar.Id) { throw 'The bar took the focus' }
    if ($r.B -le $r.T -or $r.R -le $r.L) { throw 'The bar has no size' }
    Wait-For 'space is reserved for the bar' { (WorkTop) -gt $before }

    Yasbc hide-bar | Out-Null
    Wait-For 'hide-bar hides it' { -not [Native.Win]::IsWindowVisible((Bar 1)) }
    Yasbc show-bar | Out-Null
    Wait-For 'show-bar shows it' { [Native.Win]::IsWindowVisible((Bar 1)) }

    $config = Join-Path $env:YASB_CONFIG_HOME 'config.yaml'
    (Get-Content $config -Raw).Replace('edge: top', 'edge: bottom') | Set-Content $config -NoNewline
    Wait-For 'a config change makes a new bar' { (Bar 2) -ne 0 -and (Bar 1) -eq 0 }
    Wait-For 'the old bar gives its space back' { (WorkTop) -eq $before }
    Start-Sleep 2
    Shot 'bottom'
    if ($bar.HasExited) { throw "yasb exited with $($bar.ExitCode)" }

    # A theme, a widget made from another, a bar as long as its widgets, and one on the side
    New-Item -ItemType Directory -Force "$env:YASB_CONFIG_HOME/themes", "$env:YASB_CONFIG_HOME/widgets" | Out-Null
    Set-Content "$env:YASB_CONFIG_HOME/themes/warm.yaml" @'
colors: { text: "#FFFFFF", background: "#803010" }
bar: { fontSize: 15, radius: 8 }
'@
    Set-Content "$env:YASB_CONFIG_HOME/widgets/Used.yaml" @'
type: Disk
label: "used: {percent:.0f}%"
alternateLabel: "used {used} of {total}, a longer label"
color: "#FFD080"
'@
    Set-Content $config @'
theme: warm
bars:
  short:
    length: auto
    always_on_top: true
    margin: { top: 60 }
    widgets: { center: [Used] }
  side:
    edge: left
    always_on_top: true
    widgets: { top: [Cpu, Memory], bottom: [Language] }
'@
    Wait-For 'two bars replace the one' { (Bar 3) -ne 0 -and (Bar 4) -ne 0 -and (Bar 2) -eq 0 }
    Start-Sleep 2
    Shot 'themed'
    $a = Rect (Bar 3)
    $side = Rect (Bar 4)
    Write-Host "short bar $($a.L),$($a.T) to $($a.R),$($a.B); side bar $($side.L),$($side.T) to $($side.R),$($side.B)"
    if (($side.R - $side.L) -ge ($side.B - $side.T)) { throw 'The side bar is not upright' }
    [Native.Win]::SetCursorPos(($a.L + $a.R) / 2, ($a.T + $a.B) / 2) | Out-Null
    Start-Sleep -Milliseconds 300
    [Native.Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
    [Native.Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
    Wait-For 'a click shows the longer label, and the bar grows' { $b = Rect (Bar 3); ($b.R - $b.L) -gt ($a.R - $a.L + 40) }
    Start-Sleep 1
    Shot 'clicked'

    if (Test-Path "$Bin/bloodqt.dll") {
        # Exercise real, read-only popup interactions on the Windows desktop.
        $number = 4
        $helpers = @()
        if ($Player) { $helpers = @('--window', '--play', '--tray' | ForEach-Object { Start-Process $Player -ArgumentList $_ -PassThru }); Start-Sleep 2 }
        $folder = "$env:YASB_CONFIG_HOME/walls".Replace('\', '/')
        New-Item -ItemType Directory -Force $folder | Out-Null
        foreach ($i in 0..8) {
            $picture = [Drawing.Bitmap]::new(960, 540)
            $on = [Drawing.Graphics]::FromImage($picture)
            $on.Clear([Drawing.Color]::FromArgb(40 + 20 * $i, 200 - 18 * $i, 160))
            $on.FillEllipse([Drawing.Brushes]::White, 80 * $i, 150, 240, 240)
            $picture.Save("$folder/$i.png")
        }
        # The gallery has no title, and is in front
        function Popup {
            if ($example.title) { return [Native.Win]::FindWindowW([NullString]::Value, $example.title) }
            $front = [Native.Win]::GetForegroundWindow()
            if ($front -ne (Bar $number)) { $front } else { [IntPtr]::Zero }
        }
        foreach ($example in @(
            @{ widget = "Clock"; title = "Calendar" }
            @{ widget = "Disk"; title = "Disk" }
            @{ widget = "NetworkTraffic"; title = "Network Traffic" }
            @{ widget = "Language"; title = "Keyboard layouts" }
            @{ widget = "Volume"; title = "Volume" }
            @{ widget = "Microphone"; title = "Microphone" }
            @{ widget = "PowerPlan"; title = "Power Plans" }
            @{ widget = "Weather"; title = "Weather" }
            @{ widget = "Github"; title = "GitHub notifications" }
            @{ widget = "ServerMonitor"; title = "Server Monitor" }
            if ($Player) { @{ widget = "Media"; title = "Now playing" } }
            if ($Player) { @{ widget = "Systray"; title = "Systray" } }
            @{ widget = "Network"; title = "Network"; wait = 2 }
            @{ widget = "Bluetooth"; title = "Bluetooth"; wait = 2 }
            @{ widget = "Notifications"; title = "Notifications"; wait = 2 }
            @{ widget = "Updates"; title = "Updates"; set = "hideWhenNone: false"; wait = 25 }
            @{ widget = "Logitech"; title = "Logitech"; set = "icon: `"\ue962`""; wait = 1 }
            @{ widget = "Wallpapers"; set = "folders: [`"$folder`"]"; press = "{ESC}"; wait = 4 }
            @{ widget = "Launchpad"; title = "Launchpad"; press = "{ESC}"; wait = 4 }
            @{ widget = "QuickLaunch"; title = "Quick Launch"; types = @("note", "^a/ hosts", "^a{BS}{BS}c: tomato"); press = "{ESC}"; wait = 4 }
            # Only Escape is ever pressed in the power menu
            @{ widget = "PowerMenu"; title = "Power Menu"; press = "{ESC}" }
            if ($Player) { @{ widget = "WindowSwitcher"; title = "Window Switcher"; press = "{ENTER}"; switches = $true } }
        )) {
            $number++
            $widget = $example.widget
            $name = $widget
            if ($example.set) {
                # Shown with nothing to tell
                $name = "Set$widget"
                New-Item -ItemType Directory -Force "$env:YASB_CONFIG_HOME/widgets/$name" | Out-Null
                Set-Content "$env:YASB_CONFIG_HOME/widgets/$name/$name.qml" "import Yasb.Widgets`n$widget { settings.$($example.set) }"
            }
            Set-Content $config @"
bars:
  popup:
    always_on_top: true
    length: auto
    widgets: { center: [$name] }
"@
            Wait-For "$widget bar is visible" { [Native.Win]::IsWindowVisible((Bar $number)) }
            Start-Sleep -Milliseconds 900
            $rect = Rect (Bar $number)
            $front = [Native.Win]::GetForegroundWindow()
            [Native.Win]::SetCursorPos(($rect.L + $rect.R) / 2, ($rect.T + $rect.B) / 2) | Out-Null
            Start-Sleep -Milliseconds 200
            [Native.Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
            [Native.Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
            Wait-For "$widget opens its popup" {
                $popup = (Popup)
                $ownerId = [uint32] 0
                [Native.Win]::GetWindowThreadProcessId($popup, [ref] $ownerId) | Out-Null
                $ownerId -eq $bar.Id -and [Native.Win]::IsWindowVisible($popup)
            }
            Start-Sleep -Milliseconds 500
            if ($example.wait) { Start-Sleep $example.wait }
            Shot $widget
            if ($widget -eq 'Wallpapers') {
                Wait-For 'small pictures are made' { @(Get-ChildItem "$env:LOCALAPPDATA/YASB-Blood/wallpapers" -Filter *.png -ErrorAction SilentlyContinue).Count -ge 5 }
            }
            $typed = 0
            foreach ($keys in $example.types) {
                [Windows.Forms.SendKeys]::SendWait($keys)
                Start-Sleep 3
                Shot "$widget-$((++$typed))"
            }
            if ($example.press) {
                [Windows.Forms.SendKeys]::SendWait($example.press)
                Wait-For "$widget closes" { (Popup) -eq 0 -or
                    -not [Native.Win]::IsWindowVisible((Popup)) -or
                    (-not $example.title -and $popup -ne (Popup)) }
            }
            if ($example.switches) {
                Wait-For 'another window is in front' {
                    $now = [Native.Win]::GetForegroundWindow()
                    $ownerId = [uint32] 0
                    [Native.Win]::GetWindowThreadProcessId($now, [ref] $ownerId) | Out-Null
                    $now -ne 0 -and $now -ne $front -and $ownerId -ne $bar.Id
                }
            }
        }
        # Widgets dragged into another order
        Set-Content $config "bars:`n  order:`n    widgets: { left: [Clock, Cpu, Memory] }"
        $number++
        Wait-For 'the bar to reorder is visible' { [Native.Win]::IsWindowVisible((Bar $number)) }
        Start-Sleep 2
        function Point-At($x, $y) { [Native.Win]::SetCursorPos($x, $y) | Out-Null; Start-Sleep -Milliseconds 150 }
        $rect = Rect (Bar $number)
        Point-At 600 ($rect.T + 20)
        [Native.Win]::mouse_event(8, 0, 0, 0, [UIntPtr]::Zero)
        [Native.Win]::mouse_event(16, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep 1
        Shot 'order-menu'
        Point-At 660 ($rect.T + 56)
        [Native.Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        [Native.Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep 1
        Point-At 30 ($rect.T + 20)
        [Native.Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        foreach ($x in 60, 200, 400, 600, 800, 1000) { Point-At $x ($rect.T + 20) }
        Shot 'order-drag'
        [Native.Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep 1
        Shot 'order-dropped'
        $hint = Rect ([Native.Win]::FindWindowW([NullString]::Value, 'Reorder Widgets'))
        Point-At ($hint.R - 81) (($hint.T + $hint.B) / 2)
        [Native.Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        [Native.Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        $number++
        Wait-For 'the new order is kept' { (Get-Content "$env:YASB_CONFIG_HOME/blood-order.txt" -ErrorAction SilentlyContinue) -eq "order`t0:Clock,0:Cpu,0:Memory`t0:Cpu,0:Memory,2:Clock" }
        Wait-For 'the bar in its new order is visible' { [Native.Win]::IsWindowVisible((Bar $number)) }
        Start-Sleep 1
        Shot 'order-done'
        # Its tray stands in for Explorer's, which is the one that gives bars their space
        Set-Content $config "bars:`n  tray:`n    reserve_space: true`n    widgets: { center: [Systray, Clock] }"
        $number++
        Wait-For 'the tray bar is visible' { [Native.Win]::IsWindowVisible((Bar $number)) }
        Wait-For 'space is reserved beside a tray' { (WorkTop) -gt $before }
        Start-Sleep 3
        if ((WorkTop) -le $before) { throw 'The tray bar lost its space' }
        Set-Content $config @"
bars:
  popup:
    always_on_top: true
    length: auto
    widgets: { center: [WindowsDesktops, Dnd, Brightness] }
"@
        $number++
        Wait-For 'the desktops bar is visible' { [Native.Win]::IsWindowVisible((Bar $number)) }
        Start-Sleep 2
        $rect = Rect (Bar $number)
        [Native.Win]::SetCursorPos($rect.L + 22, ($rect.T + $rect.B) / 2) | Out-Null
        Start-Sleep -Milliseconds 200
        [Native.Win]::mouse_event(8, 0, 0, 0, [UIntPtr]::Zero)
        [Native.Win]::mouse_event(16, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep 1
        Shot 'desktops-menu'
        [Windows.Forms.SendKeys]::SendWait('{ESC}')
        # A shortcut of a widget file reaches Windows and comes back
        New-Item -ItemType Directory -Force "$env:YASB_CONFIG_HOME/widgets/Keys" | Out-Null
        Set-Content "$env:YASB_CONFIG_HOME/widgets/Keys/Keys.qml" @'
import Yasb.Widgets

Launchpad { settings.hotkey: "ctrl+alt+k" }
'@
        Set-Content $config @"
bars:
  popup:
    always_on_top: true
    length: auto
    widgets: { center: [Keys, KomorebiWorkspaces, Obs] }
"@
        $number++
        Wait-For 'the shortcut bar is visible' { [Native.Win]::IsWindowVisible((Bar $number)) }
        Start-Sleep 2
        foreach ($up in 0, 2) { foreach ($key in 0x11, 0x12, 0x4B) { [Native.Win]::keybd_event($key, 0, $up, [UIntPtr]::Zero) } }
        Wait-For 'a shortcut opens the launchpad' { [Native.Win]::IsWindowVisible([Native.Win]::FindWindowW([NullString]::Value, 'Launchpad')) }
        Start-Sleep 1
        [Windows.Forms.SendKeys]::SendWait('calc')
        Start-Sleep 1
        Shot 'shortcut'
        [Windows.Forms.SendKeys]::SendWait('{ESC}')
        if ($Player) {
            Set-Content $config @"
bars:
  popup:
    always_on_top: true
    length: auto
    widgets: { center: [Taskbar] }
"@
            $number++
            Wait-For 'the taskbar is visible' { [Native.Win]::IsWindowVisible((Bar $number)) }
            Start-Sleep 2
            Shot 'taskbar'
            $rect = Rect (Bar $number)
            Write-Host "taskbar at $($rect.L),$($rect.T) to $($rect.R),$($rect.B)"
            function Notepad { Get-Process notepad -ErrorAction SilentlyContinue | Where-Object MainWindowHandle -ne 0 | Select-Object -First 1 }
            function Press {
                [Native.Win]::SetCursorPos((Rect (Bar $number)).L + 22, ($rect.T + $rect.B) / 2) | Out-Null
                Start-Sleep -Milliseconds 200
                [Native.Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
                [Native.Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
            }
            function Leave { [Native.Win]::SetCursorPos($rect.L + 200, $rect.B + 500) | Out-Null; Start-Sleep 1 }
            if (Notepad) { throw 'Notepad was open already' }
            Press
            Wait-For 'the pinned app starts' { Notepad }
            Leave
            $window = (Notepad).MainWindowHandle
            Wait-For 'and is in front' { [Native.Win]::GetForegroundWindow() -eq $window }
            Shot 'taskbar-started'
            Press
            Wait-For 'a click minimizes it' { [Native.Win]::IsIconic($window) }
            Leave
            Press
            Wait-For 'another brings it back' { -not [Native.Win]::IsIconic($window) -and [Native.Win]::GetForegroundWindow() -eq $window }
            Leave
            [Native.Win]::SetCursorPos((Rect (Bar $number)).L + 22, ($rect.T + $rect.B) / 2) | Out-Null
            Wait-For 'resting on the button shows its window' {
                [Native.Win]::IsWindowVisible([Native.Win]::FindWindowW([NullString]::Value, 'Window previews'))
            }
            Start-Sleep 1
            Shot 'taskbar-preview'
            Leave
            [Native.Win]::SetCursorPos((Rect (Bar $number)).L + 22, ($rect.T + $rect.B) / 2) | Out-Null
            Start-Sleep -Milliseconds 100
            [Native.Win]::mouse_event(8, 0, 0, 0, [UIntPtr]::Zero)
            [Native.Win]::mouse_event(16, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep 1
            Shot 'taskbar-menu'
            [Windows.Forms.SendKeys]::SendWait('{ESC}')
            Leave
            (Notepad).Kill()
        }
        $helpers | ForEach-Object { $_.Kill() }
    }

    if (Test-Path "$Bin/ui.rcc") {
        $second = Start-Process "$Bin/BloodSB.exe" -PassThru
        if (-not $second.WaitForExit(10000)) { $second.Kill(); throw 'A second copy kept running' }
        if ($second.ExitCode -ne 1 -or $bar.HasExited) { throw "The second copy ended with $($second.ExitCode)" }
        if (-not (Select-String -Quiet 'Another copy is already running' (Join-Path $env:YASB_CONFIG_HOME 'yasb-exits.log'))) { throw 'The second copy did not say why it ended' }
        Write-Host 'ok: a second copy ends and says why'
    }

    Yasbc stop | Out-Null
    if (-not $bar.WaitForExit(10000)) { throw 'stop did not end yasb' }
    Write-Host "yasb exited with $($bar.ExitCode)"
    if ($bar.ExitCode -ne 0) { throw 'yasb did not exit cleanly' }
    if (Select-String -Quiet 'could not be read' (Join-Path $env:YASB_CONFIG_HOME 'yasb.log')) { throw 'A state could not be read' }
} finally {
    Shot 'last'
    $cdb = "${env:ProgramFiles(x86)}/Windows Kits/10/Debuggers/x64/cdb.exe"
    if ($env:CI -and (Test-Path $cdb)) {
        # Where it crashed or hangs, when it did
        Start-Sleep 3
        $dump = Get-ChildItem $dumps -Filter BloodSB*.dmp -ErrorAction SilentlyContinue | Select-Object -First 1
        $env:_NT_SYMBOL_PATH = "srv*$env:TEMP\symbols*https://msdl.microsoft.com/download/symbols"
        if ($dump) { & $cdb -z $dump.FullName -c '.ecxr; kc 60; ~*kc 12; q' | Select-Object -First 250 | Write-Host }
        elseif (-not $bar.HasExited) { & $cdb -pv -p $bar.Id -c '~0kc 60; q' | Select-Object -First 120 | Write-Host }
    }
    if (-not $bar.HasExited) { $bar.Kill() }
    Get-Content "$Out/stderr.txt" -Tail 40 -ErrorAction SilentlyContinue | Write-Host
    Get-Content (Join-Path $env:YASB_CONFIG_HOME 'yasb.log') -ErrorAction SilentlyContinue | Write-Host
}
Write-Host 'Smoke test passed'
