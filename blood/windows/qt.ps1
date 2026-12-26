# Run from blood/ in the x64 developer shell after building bin/yasbc.exe.
param([Parameter(Mandatory)] [string] $Bridge)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$commit = (git -C $Bridge rev-parse HEAD)
$lock = Get-Content package.lock -Raw
if ($lock -notmatch ('name: "qt"[^}]*commit: "' + $commit + '"')) {
    throw "Check out the blood-qt revision in package.lock"
}
cmake -S $Bridge -B out/bridge -A x64
cmake --build out/bridge --config Release --parallel
./windows/link.ps1 -Ir out/qml -Out qt-bin/BloodSB.exe -Subsystem WINDOWS -ExtraLibs out/bridge/Release/bloodqt.lib
Copy-Item out/bridge/Release/bloodqt.dll, bin/yasbc.exe qt-bin
Copy-Item "$Bridge/LICENSE" qt-bin/blood-qt-LICENSE.txt
Copy-Item ../LICENSE qt-bin/LICENSE.txt
cmake -DDEST=qt-bin/ui -P qml/stage.cmake
windeployqt --release --qmldir qt-bin/ui --dir qt-bin qt-bin/bloodqt.dll
# ui.rcc has the rest
Get-ChildItem qt-bin/ui | Where-Object Name -ne Everything64.dll | Remove-Item -Recurse
Set-Content qt-bin/qt.conf "[Paths]`nPrefix=."
