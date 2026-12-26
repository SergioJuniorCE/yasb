<div align="center">

# 🩸 BloodSB

**The YASB status bar, bled dry of Python.**

A Windows status bar with 36 widgets, written in [Blood](https://github.com/anomalyco/blood). An unofficial port of [YASB](https://github.com/amnweb/yasb).

[![Build](https://img.shields.io/github/actions/workflow/status/SergioJuniorCE/BloodSB/blood.yaml?branch=blood-rewrite&label=build)](https://github.com/SergioJuniorCE/BloodSB/actions/workflows/blood.yaml)
![Windows x64](https://img.shields.io/badge/Windows-x64-17191d)
![36 widgets](https://img.shields.io/badge/widgets-36-d3213c)
![No Python](https://img.shields.io/badge/Python-none-17191d)
[![License](https://img.shields.io/github/license/SergioJuniorCE/BloodSB?color=17191d)](LICENSE)

<img src="docs/assets/readme/bloodsb.png" width="880" alt="The BloodSB bar with network, processor, memory, disk and keyboard readings, above its Launchpad, calendar and QuickLaunch popups">

<sub>Real windows from the Qt build, captured by CI and arranged on a backdrop.</sub>

</div>

## Faster off the line

The same eight-widget bar in each build, on the same GitHub Windows runner:

| Build | Bar drawn | Private memory | Idle CPU, one core | On disk |
| --- | ---: | ---: | ---: | ---: |
| YASB 3.0, Python | 918 ms | 30.1 MB | 0.70% | 142 MB |
| **BloodSB, Qt Quick** | **336 ms** | **17.3 MB** | **0.47%** | 134 MB |
| **BloodSB, Blood UI** | **126 ms** | **3.8 MB** | 0.83% | **2.2 MB** |

<sub>Medians from [this run](https://github.com/SergioJuniorCE/BloodSB/actions/runs/51872894511) on 2026-12-26. YASB 3 is still in development. Reproduce it with [`bench.ps1`](blood/bench/bench.ps1).</sub>

## Pick your build

| | Qt Quick | Blood UI |
| --- | --- | --- |
| **Looks like** | The original YASB 3 bar, themes and popups | A plain, tiny bar |
| **Widgets** | All 36 | 12 |
| **Download** | `yasb-qt-windows-x64` | `yasb-windows-x64` |

Most people want **Qt Quick**.

## Get it

There is no installer or release yet. Builds come from CI, and GitHub asks you to sign in to download them.

1. Open the latest green [Blood run](https://github.com/SergioJuniorCE/BloodSB/actions/workflows/blood.yaml?query=branch%3Ablood-rewrite+is%3Asuccess) and download a build from **Artifacts**.
2. Extract the whole archive into its own folder.
3. Open PowerShell there and try it with a separate config folder:

```powershell
$env:YASB_CONFIG_HOME = "$env:LOCALAPPDATA\yasb-blood-preview"
.\BloodSB.exe
```

> [!IMPORTANT]
> Without `YASB_CONFIG_HOME`, BloodSB uses the same config folder as YASB. Only one of the two can run at a time.

You need a CPU with AVX2. The files aren't code-signed, so Windows SmartScreen may warn you.

## What's on the bar

| | |
| --- | --- |
| **System** | Cpu, Memory, Gpu, Disk, Battery, NetworkTraffic, PowerPlan, Updates, ServerMonitor |
| **Windows** | Taskbar, Systray, ActiveWindow, WindowSwitcher, WindowsDesktops, Notifications, Dnd, Bin, Language, PowerMenu |
| **Launch** | Launchpad, QuickLaunch |
| **Sound and screen** | Volume, Microphone, Media, AudioVisualizer, Brightness, Wallpapers |
| **Connections** | Network, Bluetooth, Logitech |
| **Everything else** | Clock, Weather, Github, Obs, GlazewmWorkspaces, KomorebiWorkspaces |

Some have limits compared with YASB. The [port guide](blood/README.md) lists them widget by widget, along with configuration, themes, your own QML widgets and what is missing.

```yaml
bars:
  desktop:
    edge: top
    widgets:
      left: [Launchpad, ActiveWindow]
      center: [Clock]
      right: [Cpu, Memory, NetworkTraffic, Volume]
```

Save the file and the bar reloads.

## How it works

Blood reads Windows, handles the config and runs the commands. The Qt build draws YASB's own QML through [blood-qt](https://github.com/SergioJuniorCE/blood-qt), and small C++ helpers call Windows' COM and WinRT interfaces.

The port lives in [`blood/`](blood). [`src/`](src) is YASB's Python application, which supplies the QML. To build it yourself, see [Building](blood/README.md#building).

## Credits

BloodSB exists because of [YASB](https://github.com/amnweb/yasb) and [everyone who built it](https://github.com/amnweb/yasb/graphs/contributors). It isn't affiliated with the YASB project, so please don't report BloodSB bugs there. For the original, see the [YASB docs](https://docs.yasb.dev/preview) and [Discord](https://discord.gg/qkeunvBFgX).

## License

[MIT](LICENSE), the same as YASB.

---

<div align="center">

**More in Blood** 🩸

[Bloodshot](https://github.com/SergioJuniorCE/Bloodshot) screenshots · [BloodSB](https://github.com/SergioJuniorCE/BloodSB) status bar · [NanoCast](https://github.com/SergioJuniorCE/nanocast) launcher · [blood-qt](https://github.com/SergioJuniorCE/blood-qt) Qt Quick bindings

</div>
