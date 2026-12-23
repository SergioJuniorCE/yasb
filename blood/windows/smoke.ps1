# Runs a real bar and drives it with yasbc. Leaves a log and screenshots in -Out.
param([Parameter(Mandatory)] [string] $Bin, [Parameter(Mandatory)] [string] $Out)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$Bin = (Resolve-Path $Bin).Path
$env:YASB_CONFIG_HOME = Join-Path $Out 'config'

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -Namespace Native -Name Win -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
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
function Yasbc {
    $text = & "$Bin/yasbc.exe" @args 2>&1 | Out-String
    Write-Host "> yasbc $args`n$text"
    if ($LASTEXITCODE -ne 0) { throw "yasbc $args exited with $LASTEXITCODE" }
    $text
}
function Wait-For($what, [scriptblock] $test) {
    foreach ($i in 1..50) { if (& $test) { Write-Host "ok: $what"; return }; Start-Sleep -Milliseconds 200 }
    throw "Never happened: $what"
}
function Bar($n) { [Native.Win]::FindWindowW([NullString]::Value, "YasbBar $n") }
function WorkTop { [Windows.Forms.Screen]::PrimaryScreen.WorkingArea.Top }

Yasbc --version | Out-Null
Yasbc readings | Out-Null
Yasbc monitor-info | Out-Null

$before = WorkTop
$bar = Start-Process "$Bin/yasb.exe" -PassThru
try {
    Wait-For 'the first bar is on screen' { (Bar 1) -ne 0 -and [Native.Win]::IsWindowVisible((Bar 1)) }
    Start-Sleep 3
    Shot 'bar'
    $r = [Native.Win+RECT]::new()
    [Native.Win]::GetWindowRect((Bar 1), [ref] $r) | Out-Null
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

    Yasbc stop | Out-Null
    if (-not $bar.WaitForExit(10000)) { throw 'stop did not end yasb' }
    Write-Host "yasb exited with $($bar.ExitCode)"
    if ($bar.ExitCode -ne 0) { throw 'yasb did not exit cleanly' }
} finally {
    Shot 'last'
    if (-not $bar.HasExited) { $bar.Kill() }
    Get-Content (Join-Path $env:YASB_CONFIG_HOME 'yasb.log') -ErrorAction SilentlyContinue | Write-Host
}
Write-Host 'Smoke test passed'
