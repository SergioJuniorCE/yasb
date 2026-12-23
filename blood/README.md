# YASB in Blood

A partial rewrite of YASB's bar in [Blood](https://github.com/anomalyco/blood).
Two Windows builds share the same Blood configuration, monitor handling, widget readings and `yasbc`.
Neither needs Python at runtime. The full Python application remains in `../src`.

| Windows artifact | Interface |
| --- | --- |
| `yasb-windows-x64` | Blood UI |
| `yasb-qt-windows-x64` | Qt Quick via [blood-qt](https://github.com/SergioJuniorCE/blood-qt), including the Qt DLLs and QML files |

Extract the whole artifact into its own directory. Keep the Qt build's `ui` directory beside `yasb.exe`.
For a first run, open PowerShell there and use a separate config directory.

```powershell
$env:YASB_CONFIG_HOME = "$env:LOCALAPPDATA\yasb-blood-preview"
.\yasb.exe
```

Run `.\yasbc.exe stop` before switching builds.

## What works

- Bars on any edge of any monitor, with the `config.yaml` keys and defaults of YASB 3: `screens`,
  `edge`, `align`, `length`, `thickness`, `margin`, `reserve_space`, `always_on_top`,
  `hide_on_fullscreen`, `auto_hide`, `backdrop`, `theme`, `widgets`.
- Widgets: `Clock`, `Cpu`, `Memory`, `Battery`, `Disk`, `ActiveWindow`, `NetworkTraffic`, `Language`,
  `Bin`. A click swaps a widget's label for its alternate one.
- Bars reload when the config, a theme, a widget file, the monitors or Windows' colours change.
- `yasbc stop | reload | show-bar | hide-bar | toggle-bar [--screen NAME] | monitor-info | readings`.
  `readings` prints what every widget measures, without a bar.

The config folder is `%YASB_CONFIG_HOME%`, or `%USERPROFILE%\.config\yasb`. **That is the Python
version's folder too**, and both use the same instance lock and command pipe, so only one can run at a
time. To try this one without touching your setup, set `YASB_CONFIG_HOME` to another folder.

## Qt Quick preview

The Qt build loads the original bar layout, widget slots, theme, CPU and memory QML files. The build
adapts two type annotations in a staged copy of BarBase for Qt 6.10. The other seven widgets use a
shared QML label backed by Blood. Left-click CPU or memory to open its graph, and right-click to
switch its label. The smaller bar menu supports reload and exit. Native popup blur and global
shortcuts are unavailable. CPU frequency and swap usage depend on Windows performance counters
and can be zero if unavailable. Cache uses the system cache working set. Per-core usage is absent.

To load **trusted** QML from your config folder, start `.\yasb.exe --user-qml`. QML runs code in
the bar process. A theme named `Amber` loads `themes/Amber.qml` and a widget named `Custom` loads
`widgets/Custom/Custom.qml`. The [test folder](qml/test%20data) has working examples. Use them with

```yaml
theme: Amber
bars:
  sample:
    widgets:
      left: [Cpu]
      center: [Custom, Clock]
      right: [Memory]
```

A widget receives a required `BarBase bar`. A theme derives from `Yasb.Themes.Theme`.
Widgets that require other Python services still need adapters. The two original widgets use their
own QML settings. A named YAML derivative uses the shared label. On a configuration reload, only
the top-level user theme and widget files are watched for changes in QML.

## YAML customization

Both versions understand these files.

```yaml
# themes/warm.yaml        `theme: warm` in config.yaml
colors: { accent: "#FF8800", background: "#201810" }
bar: { fontSize: 14, radius: 8 }
```

```yaml
# widgets/DataDisk.yaml   `- DataDisk` in a bar's widgets
type: Disk
drive: D
label: "D: {percent:.0f}%"
```

A bar on the bottom edge covers Windows' taskbar, as in the Python version: hide the taskbar first.

`layout` is accepted and ignored: every bar has left, center and right slots. `animation` is checked
but bars open without one. There is no setup wizard; a first run writes a default `config.yaml`.

## What is not here

- The other services: apps, audio visualizer, bluetooth, brightness, do not disturb, energy saver,
  GitHub, GlazeWM, GPU, Komorebi, launchpad, Logitech, media, microphone, notifications, OBS, power
  menu, power mode, power plan, processes, quick launch, server monitor, systray, taskbar, updates,
  user, volume, VS Code, wallpapers, weather, window switcher, virtual desktops, and network details.
- Other popups and context menu actions, custom layouts, addon management, cloud, the updater,
  autostart, and the rest of `yasbc`.

## Building

Blood has no Windows compiler yet. Linux emits LLVM IR for Windows, and Windows compiles and links it.
`.github/workflows/blood.yaml` does both, runs the bar on Windows, and uploads the programs as
`yasb-windows-x64`. By hand, with Blood 0.0.19 and clang 21:

```sh
# Linux or WSL, in this folder
blood pkg fetch
blood check
blood test yasb yasb.win yasb.home yasb.cli yasb.runtime
blood build --emit-ir yasb.app.main --target x86_64-pc-windows-msvc -o out/yasb
blood build --emit-ir yasb.cli.main --target x86_64-pc-windows-msvc -o out/yasbc
blood build --emit-ir yasb.qml.main --target x86_64-pc-windows-msvc -o out/qml
```

```powershell
# Windows, in a Visual Studio developer PowerShell 7 with LLVM 21 on PATH
./windows/link.ps1 -Ir out/yasb -Out bin/yasb.exe -Subsystem WINDOWS
./windows/link.ps1 -Ir out/yasbc -Out bin/yasbc.exe
./windows/smoke.ps1 -Bin bin -Out smoke
```

For Qt, check out the `blood-qt` commit listed in `package.lock`. With Qt 6.10.2 MSVC x64 on PATH
and `Qt6_ROOT` set to that kit, run the following after the Windows commands above.

```powershell
./windows/qt.ps1 -Bridge C:\src\blood-qt
./windows/smoke.ps1 -Bin qt-bin -Out qt-smoke
```

To check the QML adapters on Linux, build the bridge as described in its README, keep its build
directory on `LIBRARY_PATH` and `LD_LIBRARY_PATH`, and run these commands from `blood/`.

```sh
cmake -DDEST=bin/ui -P qml/stage.cmake
blood build yasb.qml.main -o bin/qtbar
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software bin/qtbar --smoke
```

The programs need a CPU with AVX2, Blood's default for x86-64.

## Where things are

| Folder | |
| --- | --- |
| `core` | Config, geometry, labels, clock formats, themes, commands. Pure, tested anywhere |
| `win` | Win32: readings, monitors, window placement, the command pipe |
| `home` | The config folder and the log |
| `runtime` | Shared bar state, placement, config reload, readings and commands |
| `app` | Blood UI renderer and event loop |
| `qml` | Qt Quick renderer, service adapters, QML staging and test fixtures |
| `cli` | `yasbc.exe` |
| `windows` | Linking, the manifest, and a test that runs a real bar |
