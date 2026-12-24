# Compiles the LLVM IR Blood emitted for one program and links it into an .exe.
# Needs clang 21 and lld-link on PATH, inside a Visual Studio developer shell.
param(
    [Parameter(Mandatory)] [string] $Ir,
    [Parameter(Mandatory)] [string] $Out,
    [string[]] $ExtraLibs = @(),
    [ValidateSet('CONSOLE', 'WINDOWS')] [string] $Subsystem = 'CONSOLE'
)
$ErrorActionPreference = 'Stop'

$Ir = (Resolve-Path $Ir).Path
$Out = [IO.Path]::GetFullPath($Out, (Get-Location).Path)
$obj = Join-Path $Ir 'obj'
Remove-Item -Recurse -Force $obj -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $obj, (Split-Path $Out) | Out-Null

$manifest = Get-Content (Join-Path $Ir 'MANIFEST.txt')
function Flags($key) {
    $line = $manifest | Where-Object { $_.StartsWith("${key}: ") } | Select-Object -First 1
    if ($line) { $line.Substring($key.Length + 2).Trim() -split '\s+' }
}

$jobs = @()
$cflags = @(Flags 'cflags')
if (-not $cflags) { throw "No cflags in $Ir/MANIFEST.txt" }
foreach ($line in $manifest) {
    if ($line -match '^(\d+-[\w.]+\.ll) ') {
        $jobs += @{ src = $Matches[1]; flags = $cflags }
    } elseif ($line -match '^native-src: (\S+) ') {
        # native/<package>/win/x.c includes from its package's root
        $root = Join-Path $Ir (($Matches[1] -split '/')[0..1] -join '/')
        $jobs += @{ src = $Matches[1]; flags = @(Flags 'native-cflags') + @('-I', $root, '-I', "$root/win", '-I', "$root/mac") }
    }
}
Write-Host "Compiling $($jobs.Count) files"
$jobs | ForEach-Object -ThrottleLimit ([Environment]::ProcessorCount) -Parallel {
    $flags = $_.flags
    $to = Join-Path $using:obj (($_.src -replace '[/\\]', '_') + '.obj')
    & clang.exe -c @flags (Join-Path $using:Ir $_.src) -o $to
    if ($LASTEXITCODE -ne 0) { throw "clang failed on $($_.src)" }
}
$objs = @(Get-ChildItem $obj -Filter *.obj)
if ($objs.Count -ne $jobs.Count) { throw "Only $($objs.Count) of $($jobs.Count) files compiled" }

$broken = @()
foreach ($name in 'idle', 'counters', 'audio', 'desktop', 'gpu', 'servers', 'media', 'taskbar', 'tray', 'desktops', 'brightness', 'start', 'komorebi', 'network', 'bluetooth', 'notifications', 'updates', 'loopback', 'logitech', 'wallpapers', 'quick') {
    & cl.exe /nologo /std:c++20 /O2 /MD /EHsc /utf-8 /DUNICODE /D_UNICODE /c (Join-Path $PSScriptRoot "$name.cpp") "/Fo$obj\native_$name.obj"
    if ($LASTEXITCODE) { $broken += "$name.cpp" }
}
if ($broken) { throw "Did not compile: $broken" }
$objs = @(Get-ChildItem $obj -Filter *.obj)

$rc = Join-Path $obj 'app.rc'
Set-Content $rc ('1 24 "' + (Join-Path $PSScriptRoot 'yasb.manifest').Replace('\', '/') + '"')
& rc.exe /nologo /fo (Join-Path $obj 'app.res') $rc
if ($LASTEXITCODE -ne 0) { throw 'rc failed' }

$rsp = Join-Path $obj 'link.rsp'
@($objs.FullName) + (Join-Path $obj 'app.res') | ForEach-Object { '"' + $_ + '"' } | Set-Content $rsp
$libs = 'kernel32 synchronization bcrypt ws2_32 legacy_stdio_definitions msvcrt ucrt vcruntime ' +
        'user32 gdi32 shell32 advapi32 dwmapi shcore iphlpapi psapi pdh powrprof hid cfgmgr32 ole32 oleaut32 imm32 ' +
        'd3d12 dxgi dwrite dcomp dxguid' -split ' ' | ForEach-Object { "$_.lib" }
& lld-link.exe /NOLOGO /Brepro "/SUBSYSTEM:$Subsystem" /ENTRY:mainCRTStartup /STACK:8388608 `
    "/PDB:$Ir.pdb" /DEBUG /NODEFAULTLIB:libcmt /MANIFEST:NO /OPT:REF /OPT:SAFEICF "/OUT:$Out" "@$rsp" @libs @ExtraLibs
if ($LASTEXITCODE -ne 0) { throw 'lld-link failed' }
Write-Host "Linked $Out ($((Get-Item $Out).Length) bytes)"
