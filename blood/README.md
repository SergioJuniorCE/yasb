# YASB in Blood

A rewrite of YASB's bar in [Blood](https://github.com/anomalyco/blood). It is a first milestone, not a
replacement: the bar, its config, themes, nine widgets and a small `yasbc`. The Python version in
`../src` is untouched and still the complete one.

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

## What is different

Blood can't run QML, so what YASB 3 writes in QML is YAML here:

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
- Popups, the bar's context menu, user QML (widgets, themes, layouts), addons, cloud, the updater,
  autostart, and the rest of `yasbc`.

## Building

Blood has no Windows compiler yet. Linux emits LLVM IR for Windows, and Windows compiles and links it.
`.github/workflows/blood.yaml` does both, runs the bar on Windows, and uploads the programs as
`yasb-windows-x64`. By hand, with Blood 0.0.19 and clang 21:

```sh
# Linux or WSL, in this folder
blood pkg fetch
blood check
blood test yasb yasb.win yasb.home yasb.cli
blood build --emit-ir yasb.app.main --target x86_64-pc-windows-msvc -o out/yasb
blood build --emit-ir yasb.cli.main --target x86_64-pc-windows-msvc -o out/yasbc
```

```powershell
# Windows, in a Visual Studio developer PowerShell 7 with LLVM 21 on PATH
./windows/link.ps1 -Ir out/yasb -Out bin/yasb.exe -Subsystem WINDOWS
./windows/link.ps1 -Ir out/yasbc -Out bin/yasbc.exe
./windows/smoke.ps1 -Bin bin -Out smoke
```

The programs need a CPU with AVX2, Blood's default for x86-64.

## Where things are

| Folder | |
| --- | --- |
| `core` | Config, geometry, labels, clock formats, themes, commands. Pure, tested anywhere |
| `win` | Win32: readings, monitors, window placement, the command pipe |
| `home` | The config folder and the log |
| `app` | `yasb.exe`: the bars, how they look, the main loop |
| `cli` | `yasbc.exe` |
| `windows` | Linking, the manifest, and a test that runs a real bar |
