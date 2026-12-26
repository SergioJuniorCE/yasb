# Compares YASB builds on one Windows machine, with the same bar in each. Needs an empty desktop and PowerShell 7.
# -Apps: name = folder with BloodSB.exe, or yasb.exe for the Python versions. A name ending in "2.x" gets the older version's config.
param([Parameter(Mandatory)] [Collections.Specialized.OrderedDictionary] $Apps, [Parameter(Mandatory)] [string] $Out,
      [int] $Starts = 10, [int] $Rounds = 3, [int] $Settle = 45, [int] $Sample = 60)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path

Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type -ReferencedAssemblies System.Diagnostics.Process, System.ComponentModel.Primitives, System.Collections, System.Runtime -TypeDefinition @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
public static class Bench {
    public delegate bool Each(IntPtr h, IntPtr l);
    public struct RECT { public int L, T, R, B; }
    [DllImport("kernel32.dll")] static extern void Sleep(uint ms);
    [DllImport("user32.dll")] static extern bool EnumWindows(Each e, IntPtr l);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleBitmap(IntPtr dc, int w, int h);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr o);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern bool BitBlt(IntPtr to, int x, int y, int w, int h, IntPtr from, int fx, int fy, uint op);
    [DllImport("gdi32.dll")] static extern int GetBitmapBits(IntPtr b, int n, byte[] data);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    const int High = 30;
    public static byte[] Strip(int width) {
        IntPtr screen = GetDC(IntPtr.Zero), dc = CreateCompatibleDC(screen), bitmap = CreateCompatibleBitmap(screen, width, High), old = SelectObject(dc, bitmap);
        BitBlt(dc, 0, 0, width, High, screen, 0, 0, 0x00CC0020);
        SelectObject(dc, old);
        var data = new byte[width * High * 4];
        GetBitmapBits(bitmap, data.Length, data);
        DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(IntPtr.Zero, screen);
        return data;
    }
    static bool Shown(int pid, int width) {
        bool found = false;
        EnumWindows((h, l) => {
            uint owner; RECT r;
            GetWindowThreadProcessId(h, out owner);
            if (owner == pid && IsWindowVisible(h) && GetWindowRect(h, out r) && r.R - r.L >= width * 9 / 10 && r.B - r.T >= 20 && r.B - r.T < 100) {
                var s = new StringBuilder(64);
                GetWindowTextW(h, s, 64);
                if (s.ToString().StartsWith("YasbBar")) { found = true; return false; }
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    // Milliseconds until the bar's window shows, and until half of the strip under it has changed
    public static double[] Start(string exe, int width, out Process process) {
        byte[] before = Strip(width);
        var clock = Stopwatch.StartNew();
        process = Process.Start(new ProcessStartInfo(exe) { UseShellExecute = false });
        double shown = 0;
        while (clock.ElapsedMilliseconds < 60000) {
            if (process.HasExited) throw new Exception(exe + " ended with " + process.ExitCode);
            if (shown == 0 && Shown(process.Id, width)) shown = clock.Elapsed.TotalMilliseconds;
            if (shown != 0) {
                byte[] now = Strip(width);
                int changed = 0;
                for (int i = 0; i < now.Length; i += 4) if (now[i] != before[i] || now[i + 1] != before[i + 1] || now[i + 2] != before[i + 2]) changed++;
                if (changed * 2 > width * High) return new[] { shown, clock.Elapsed.TotalMilliseconds };
            }
            Sleep(2);
        }
        throw new Exception(exe + " drew no bar in a minute");
    }
}
'@
[Bench]::SetProcessDPIAware() | Out-Null
$width = [Windows.Forms.Screen]::PrimaryScreen.Bounds.Width

# The widgets of both, in every build; then many of those only the Qt builds have
$common = @{ left = 'ActiveWindow'; center = 'Clock'; right = 'NetworkTraffic, Cpu, Memory, Disk, Language, Volume' }
$many = @{ left = 'Launchpad, QuickLaunch, WindowsDesktops, Taskbar, ActiveWindow'; center = 'Clock, Media'
    right = 'Systray, NetworkTraffic, Cpu, Memory, Disk, Gpu, Language, Volume, Microphone, Network, Bluetooth, Notifications, PowerPlan, Bin, PowerMenu' }
function Configure($name, $set) {
    $folder = "$Out/config-$($name -replace '\W')-$set"
    New-Item -ItemType Directory -Force $folder | Out-Null
    $env:YASB_CONFIG_HOME = (Resolve-Path $folder).Path
    if ($name.EndsWith('2.x')) {
        Set-Content "$folder/styles.css" '* { color: #ffffff; font-family: "Segoe UI"; font-size: 13px; } .yasb-bar { background-color: #202020; } .widget { padding: 0 8px; }'
        $types = [ordered]@{ active_window = 'active_window.ActiveWindowWidget'; clock = 'clock.ClockWidget'; traffic = 'traffic.TrafficWidget'; cpu = 'cpu.CpuWidget'
            memory = 'memory.MemoryWidget'; disk = 'disk.DiskWidget'; language = 'language.LanguageWidget'; volume = 'volume.VolumeWidget' }
        Set-Content "$folder/config.yaml" (@('update_check: false', 'bars:', '  yasb-bar:', '    screens: ["*"]', '    window_flags: { always_on_top: true, windows_app_bar: true }', '    dimensions: { height: 40 }',
            '    widgets: { left: [active_window], center: [clock], right: [traffic, cpu, memory, disk, language, volume] }', 'widgets:') + ($types.Keys | ForEach-Object { "  ${_}: { type: yasb.$($types[$_]), options: {} }" }))
        return
    }
    if ($name -match 'Python') {
        # It shows no speeds unless told to, and Blood always does. So it gets a copy of the widget that shows them too
        $widget = Join-Path $PSScriptRoot '../../src/core/qml/Yasb/Widgets/NetworkTraffic/NetworkTraffic.qml'
        $text = (Get-Content -Raw $widget).Replace('property string label: ""', "property string label: `"$([char] 0x2193) {download_speed}  $([char] 0x2191) {upload_speed}`"")
        if ($text.Contains('property string label: ""')) { throw 'The network widget has another label now' }
        New-Item -ItemType Directory -Force "$folder/widgets/NetworkTraffic" | Out-Null
        Set-Content "$folder/widgets/NetworkTraffic/NetworkTraffic.qml" $text
    }
    $w = if ($set -eq 'common') { $common } else { $many }
    Set-Content "$folder/config.yaml" @"
update_check: false
bars:
  yasb-bar:
    screens: ["*"]
    edge: top
    thickness: 40
    reserve_space: true
    always_on_top: true
    widgets: { left: [$($w.left)], center: [$($w.center)], right: [$($w.right)] }
"@
}
function Tree($id) {
    $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId
    $found = @($id)
    for ($i = 0; $i -lt $found.Count; $i++) { $found += @($all | Where-Object { $_.ParentProcessId -eq $found[$i] } | ForEach-Object { [int] $_.ProcessId }) }
    $found
}
function Cpu($ids) { ($ids | ForEach-Object { (Get-Process -Id $_ -ErrorAction SilentlyContinue).TotalProcessorTime.TotalMilliseconds } | Measure-Object -Sum).Sum }
function End($app, $process) {
    & "$app/yasbc.exe" stop *> $null
    if (-not $process.WaitForExit(15000)) { Write-Host '  had to be killed'; $process.Kill($true); $process.WaitForExit() }
    Start-Sleep -Milliseconds 1500
}
function Shot($name) {
    $b = [Drawing.Bitmap]::new($width, 60)
    [Drawing.Graphics]::FromImage($b).CopyFromScreen(0, 0, 0, 0, $b.Size)
    $b.Save("$Out/$name.png")
}
function Program($app) { if (Test-Path "$app/BloodSB.exe") { "$app/BloodSB.exe" } else { "$app/yasb.exe" } }
function Median($list) { $s = @($list | Sort-Object); $n = $s.Count; if ($n % 2) { $s[($n - 1) / 2] } else { ($s[$n / 2 - 1] + $s[$n / 2]) / 2 } }

(New-Object -ComObject Shell.Application).MinimizeAll()
Start-Sleep 2
$rows = @()
$variants = @(foreach ($set in 'common', 'many') { foreach ($name in $Apps.Keys) {
    if ($set -eq 'many' -and ($name.EndsWith('2.x') -or $name -match 'Blood UI')) { continue }
    @{ name = $name; set = $set; app = (Resolve-Path $Apps[$name]).Path }
} })
# In turns, so a slow minute of the machine is shared. Round 0 fills the caches and isn't counted.
foreach ($round in 0..$Starts) { foreach ($v in $variants) {
    Configure $v.name $v.set
    $process = $null
    $time = [Bench]::Start((Program $v.app), $width, [ref] $process)
    Write-Host ("start {0} {1,-6} {2,-24} window {3,6:n0} ms, drawn {4,6:n0} ms" -f $round, $v.set, $v.name, $time[0], $time[1])
    $rows += [pscustomobject] @{ kind = 'start'; round = $round; set = $v.set; name = $v.name; shown = $time[0]; drawn = $time[1] }
    Start-Sleep 2
    End $v.app $process
} }
foreach ($round in 1..$Rounds) { foreach ($v in $variants) {
    Configure $v.name $v.set
    $process = $null
    [Bench]::Start((Program $v.app), $width, [ref] $process) | Out-Null
    Start-Sleep $Settle
    $ids = Tree $process.Id
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $cpu = Cpu $ids
    Start-Sleep $Sample
    $cpu = ((Cpu $ids) - $cpu) / $clock.Elapsed.TotalMilliseconds * 100
    $ids = Tree $process.Id
    $all = $ids | ForEach-Object { Get-Process -Id $_ -ErrorAction SilentlyContinue }
    $private = (Get-CimInstance Win32_PerfRawData_PerfProc_Process | Where-Object { $ids -contains $_.IDProcess } | Measure-Object WorkingSetPrivate -Sum).Sum
    $row = [pscustomobject] @{ kind = 'idle'; round = $round; set = $v.set; name = $v.name; cpu = $cpu; private = $private / 1MB
        working = ($all | Measure-Object WorkingSet64 -Sum).Sum / 1MB; commit = ($all | Measure-Object PrivateMemorySize64 -Sum).Sum / 1MB
        threads = ($all | ForEach-Object { $_.Threads.Count } | Measure-Object -Sum).Sum; handles = ($all | Measure-Object HandleCount -Sum).Sum; processes = @($all).Count }
    Write-Host ($row | ConvertTo-Json -Compress)
    $rows += $row
    if ($round -eq 1) { Shot "$($v.name -replace '\W')-$($v.set)" }
    End $v.app $process
} }

$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
$system = Get-CimInstance Win32_OperatingSystem
$sizes = [ordered] @{}
foreach ($name in $Apps.Keys) { $files = Get-ChildItem $Apps[$name] -Recurse -File; $sizes[$name] = [ordered] @{ mb = ($files | Measure-Object Length -Sum).Sum / 1MB; files = $files.Count } }
@{ machine = "$($cpu.Name), $($cpu.NumberOfLogicalProcessors) threads, $([Math]::Round($system.TotalVisibleMemorySize / 1MB)) GB, $($system.Caption) $($system.BuildNumber)"
   renderer = "$env:QT_QUICK_BACKEND"; screen = "$width"; sizes = $sizes; rows = $rows } | ConvertTo-Json -Depth 5 | Set-Content "$Out/results.json"
$text = @('| Bar | Build | Window ms | Drawn ms | CPU % of a core | Private MB | Working set MB | Commit MB | Threads | Disk MB |', '| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |')
foreach ($v in $variants) {
    $s = $rows | Where-Object { $_.kind -eq 'start' -and $_.round -gt 0 -and $_.set -eq $v.set -and $_.name -eq $v.name }
    $i = $rows | Where-Object { $_.kind -eq 'idle' -and $_.set -eq $v.set -and $_.name -eq $v.name }
    $text += '| {0} | {1} | {2:n0} | {3:n0} | {4:n2} | {5:n1} | {6:n1} | {7:n1} | {8:n0} | {9:n1} |' -f $v.set, $v.name, (Median $s.shown), (Median $s.drawn), (Median $i.cpu), (Median $i.private),
        (Median $i.working), (Median $i.commit), (Median $i.threads), $sizes[$v.name].mb
}
$text | Tee-Object "$Out/results.md"
if ($env:GITHUB_STEP_SUMMARY) { $text | Add-Content $env:GITHUB_STEP_SUMMARY }
