# BloodSB

BloodSB is a partial, unofficial rewrite of YASB's bar in [Blood](https://github.com/anomalyco/blood).
The bar is `BloodSB.exe`. Its command line tool keeps the name `yasbc.exe`. Two Windows builds share the same Blood configuration, monitor handling, widget readings and `yasbc`.
Neither needs Python at runtime. The full Python application remains in `../src`.

| Windows artifact | Interface |
| --- | --- |
| `yasb-windows-x64` | Blood UI |
| `yasb-qt-windows-x64` | Qt Quick via [blood-qt](https://github.com/SergioJuniorCE/blood-qt), including the Qt DLLs and QML files |

Open a successful [Blood workflow run](https://github.com/SergioJuniorCE/BloodSB/actions/workflows/blood.yaml) and download the desired artifact.
Extract the whole artifact into its own directory. Keep the Qt build's `ui` directory beside `BloodSB.exe`.
For a first run, open PowerShell there and use a separate config directory.

```powershell
$env:YASB_CONFIG_HOME = "$env:LOCALAPPDATA\yasb-blood-preview"
.\BloodSB.exe
```

Run `.\yasbc.exe stop` before switching builds.

## What works

- Bars on any edge of any monitor, with the `config.yaml` keys and defaults of YASB 3: `screens`,
  `edge`, `align`, `length`, `thickness`, `margin`, `reserve_space`, `always_on_top`,
  `hide_on_fullscreen`, `auto_hide`, `backdrop`, `theme`, `widgets`.
- Widgets: `Clock`, `Cpu`, `Memory`, `Battery`, `Disk`, `ActiveWindow`, `NetworkTraffic`, `Language`,
  `Bin`, `PowerPlan`, `Volume` and `Microphone` in both builds. The Qt build adds `Gpu`, `Media`, `Weather`,
  `Github`, `ServerMonitor`, `GlazewmWorkspaces`, `PowerMenu`, `WindowSwitcher`, `Taskbar`, `Systray`,
  `WindowsDesktops`, `Brightness`, `Dnd`, `Launchpad`, `KomorebiWorkspaces`, `Obs`, `Network`, `Bluetooth`,
  `Notifications`, `Updates`, `AudioVisualizer`, `Logitech`, `Wallpapers` and `QuickLaunch`; the Blood UI build
  accepts those names and shows nothing for them. Click a label in the Blood UI build to switch
  between its normal and alternate text.
- Bars reload when the config, a theme, a widget file, the monitors or Windows' colours change.
- Widgets change places by dragging: right-click an empty part of the bar and choose **Reorder Widgets** (Qt build).
  The order is kept in `blood-order.txt` in the config folder, and `config.yaml` is never written. Once its `widgets`
  change, they are shown as it lists them again.
- `yasbc stop | enable-autostart [--user-qml] | disable-autostart | reload | show-bar | hide-bar | toggle-bar [--screen NAME] | monitor-info | readings`.
  `readings` prints what every widget measures, without a bar.

The config folder is `%YASB_CONFIG_HOME%`, or `%USERPROFILE%\.config\yasb`. **That is the Python
version's folder too**, and both use the same instance lock and command pipe, so only one can run at a
time. To try this one without touching your setup, set `YASB_CONFIG_HOME` to another folder.

## Qt Quick preview

The Qt build loads the original bar, slots, theme and all 36 widget components. Blood supplies
Windows readings and handles commands. The build adapts staged copies of the QML files for
Qt 6.10 and the available services. Add widgets by name in `config.yaml`.

```yaml
bars:
  desktop:
    edge: top
    widgets:
      left: [ActiveWindow]
      center: [Clock]
      right: [Cpu, Memory, NetworkTraffic, Volume, Microphone, Language, PowerPlan]
```

| Widget | Qt Quick features and limits |
| --- | --- |
| Clock | Calendar, repeating alarms, timers and snooze. Uses local time or UTC and the system beep. Deadlines are saved in `blood-clock.json` in the config directory. Alerts run while the app is open. |
| Cpu, Memory | Graphs and totals. Frequency and swap depend on Windows counters. Cache uses the system cache working set. No per-core breakdown. |
| Disk | Capacity and read/write rates for fixed and removable local volumes. |
| NetworkTraffic | Default adapter, IPv4, throughput, totals and history for the current session. |
| Battery | Charge, estimated time and session history. Energy saver opens Windows Settings. No per-app breakdown. |
| ActiveWindow | Title, monitor filtering, process details and JavaScript regex rewrites. App names are derived from executables. Window icons are unavailable. |
| Language | Keyboard layouts, switching for the last foreground app and Caps Lock state. |
| Bin | Item count and size, open and empty with Windows confirmation. |
| PowerPlan | List and select Windows power plans. |
| Volume, Microphone | Levels, mute and device selection. Volume also controls individual output sessions. Session buttons use speaker glyphs. Device switching depends on a private Windows interface and can be unavailable. |
| Gpu | Usage and memory of any adapter from Windows' counters. Temperature, fan and power need NVIDIA's driver; AMD's are not read. Hidden without an adapter. |
| Media | Windows media sessions: title, artwork, position, seek, shuffle, repeat, switching players and the app's volume. |
| Weather | Open-Meteo forecast and place search. Places are saved in `blood-weather.json` in the config directory; the forecast is fetched again at each start. |
| Github | Notifications, filters, mark as read and device sign-in. The sign-in uses YASB's own GitHub OAuth app, so GitHub names YASB when asking for approval. The token is encrypted for your Windows account in `%LOCALAPPDATA%\YASB-Blood`. |
| ServerMonitor | Status, response time and days left on the certificate. No Windows notifications. Servers are set in QML, as below. |
| GlazewmWorkspaces | Workspaces, clicking, scrolling and optional icons, over GlazeWM's WebSocket on port 6123. |
| PowerMenu | Account, uptime and every power action. |
| WindowSwitcher | Icons and titles of open windows, switch and close. `preview` shows live thumbnails. |
| Taskbar | Pinned apps and open windows, start, minimize, restore and close, live previews, Peek, drag to reorder or pin, and menus with folders, terminal profiles and private windows. Pins start from YASB 3's and are saved in `%LOCALAPPDATA%\YASB-Blood`. |
| Systray | Notification icons with clicks, tips, pinning and drag to reorder. Uses a hidden tray window; the hook into Explorer (`useHook`) is not here. Places start from YASB 3's and are saved in `%LOCALAPPDATA%\YASB-Blood`. |
| WindowsDesktops | Switch, scroll, add, rename and remove desktops, move and pin windows, wallpapers. Uses Windows' private interfaces, which updates can change. |
| Brightness | Brightness and contrast over DDC/CI, a laptop's panel, and automatic levels by the time of day. Hidden where the display under the bar can't be set. |
| Dnd | Do not disturb: off, priority only and alarms only. |
| Launchpad | Start's apps with search, groups, drag to reorder, hiding, and running as administrator. The order starts from YASB 3's and is saved in `%LOCALAPPDATA%\YASB-Blood`, with the icons. |
| KomorebiWorkspaces | Workspaces, clicking, scrolling, layer and optional icons. Needs `komorebic` on PATH. |
| Obs | Recording, streaming, virtual camera, studio mode and the scene, over OBS's WebSocket server. Hidden while OBS is closed. |
| Network | Connection, address, signal, and joining and leaving Wi-Fi networks. |
| Bluetooth | Paired devices with their batteries, nearby devices, connecting and disconnecting, and the radio's switch. Pairing is left to Windows Settings. |
| Notifications | Windows' notifications by app: open, dismiss, clear, and do not disturb. Windows must allow the app under Settings > Privacy & security > Notifications. |
| Updates | Windows Update, winget and Scoop: what is available, updating and skipping a version. |
| AudioVisualizer | The sound that plays, in every style of the original. |
| Logitech | Batteries of Logitech mice, keyboards and headsets, over HID++. |
| Wallpapers | Gallery of your folders, random and timed changes, with the transitions of the original. |
| QuickLaunch | All 26 providers. Apps come from the same list as Launchpad's. Processes, ports and Control Panel items have a common icon. Emoji pins, snippets, recent apps and world clock pins start from YASB 3's and are saved in `%LOCALAPPDATA%\YASB-Blood\quick`. |

QuickLaunch's providers are JavaScript (`qml/ui/Yasb/quick`), as are the requests that Weather, Github,
GlazewmWorkspaces and QuickLaunch make with Qt's network classes, so the bar never waits for them.
What providers need of Windows they ask of Blood, and `windows/quick.cpp` answers. Windows' COM and WinRT interfaces are called from the C++ files in `windows`. The rest is Blood.

The bar menu supports reload, starting with Windows and exit. Native popup blur is unavailable.
Default popups have an opaque background for readability.

To load **trusted** QML from your config folder, start `.\BloodSB.exe --user-qml`. QML runs code in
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

A widget of your own can set what an original one shows. `widgets/Servers/Servers.qml`, for example:

```qml
import Yasb.Widgets

ServerMonitor {
    settings.servers: ["example.com", { name: "Router", url: "http://192.168.1.1" }]
    settings.updateInterval: 60
}
```

Shortcuts are set the same way, such as `Launchpad { settings.hotkey: "alt+space" }`. They work in every app, unless
another app took the combination first; the log then says so.

A widget receives a required `BarBase bar`. A theme derives from `Yasb.Themes.Theme`.
Widgets that require other Python services still need adapters. The original widgets use their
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

- Energy saver and power mode controls, and GlazeWM's tiling direction and binding mode.
- Other popups and context menu actions, custom layouts, addon management, cloud, the updater,
  and the rest of `yasbc`.

## Building

Blood has no Windows compiler yet. Linux emits LLVM IR for Windows, and Windows compiles and links it.
`.github/workflows/blood.yaml` does both, runs the bar on Windows, and uploads both builds.
The Windows step needs the Windows SDK and MSVC for the C++ helpers in `windows`.
Use Blood 0.0.19 and clang 21 to reproduce it locally.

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
./windows/link.ps1 -Ir out/yasb -Out bin/BloodSB.exe -Subsystem WINDOWS
./windows/link.ps1 -Ir out/yasbc -Out bin/yasbc.exe
./windows/native.ps1 -Ir out/yasbc -Out out/native/player.exe
./windows/smoke.ps1 -Bin bin -Out smoke
```

For Qt, check out the `blood-qt` commit listed in `package.lock`. With Qt 6.10.2 MSVC x64 and its WebSockets module on PATH
and `Qt6_ROOT` set to that kit, run the following after the Windows commands above.

```powershell
./windows/qt.ps1 -Bridge C:\src\blood-qt
./windows/smoke.ps1 -Bin qt-bin -Out qt-smoke -Player out/native/player.exe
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
| `home` | The config folder, the log, and `yasb-exits.log`, which keeps why runs ended early |
| `runtime` | Shared bar state, placement, config reload, readings and commands |
| `app` | Blood UI renderer and event loop |
| `qml` | Qt Quick renderer, service adapters, QML staging and test fixtures |
| `cli` | `yasbc.exe` |
| `windows` | C++ helpers for COM and WinRT and their test, linking, manifest and Windows desktop tests |
