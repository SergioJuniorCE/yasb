# Builds and runs the checks of the C++ helpers. Run after link.ps1, in the same developer shell.
param([Parameter(Mandatory)] [string] $Ir, [Parameter(Mandatory)] [string] $Out)
$ErrorActionPreference = 'Stop'
$obj = Join-Path $Ir 'obj'
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
$parts = 'idle', 'counters', 'desktop', 'gpu', 'servers', 'media', 'taskbar', 'tray', 'desktops', 'brightness', 'start', 'komorebi', 'network', 'bluetooth', 'notifications', 'updates', 'loopback', 'logitech', 'wallpapers', 'quick' | ForEach-Object { "$obj\native_$_.obj" }
& cl.exe /nologo /std:c++20 /O2 /MD /EHsc /utf-8 /DUNICODE /D_UNICODE (Join-Path $PSScriptRoot 'native_test.cpp') @parts `
    "/Fo$obj\native_test.obj" "/Fe$Out" /link ole32.lib oleaut32.lib shell32.lib advapi32.lib powrprof.lib gdi32.lib hid.lib cfgmgr32.lib
if ($LASTEXITCODE) { throw 'native_test.cpp did not compile' }
if ($env:CI) {
    # A runner is thrown away, so its privacy settings may let apps read notifications
    $consent = 'Software\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\userNotificationListener'
    Get-Service Wpn* | Format-Table Name, Status, StartType | Out-String | Write-Host
    foreach ($key in "HKLM:\$consent", "HKCU:\$consent", "HKCU:\$consent\NonPackaged") {
        Write-Host "$key $((Get-ItemProperty $key -ErrorAction SilentlyContinue).Value)"
        New-Item -Force $key | Out-Null
        Set-ItemProperty $key Value Allow
    }
}
& $Out
if ($LASTEXITCODE) { throw 'The native test failed' }
