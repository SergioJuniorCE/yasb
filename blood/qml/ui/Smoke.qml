import QtQuick
import Yasb
import "Yasb/forecast.js" as Forecast
import "Yasb/github.js" as GitHub
import "Yasb/taskbar.js" as Taskbar
import "Yasb/tray.js" as Tray
import "Yasb/keys.js" as Keys
import "Yasb/sha256.js" as Sha
import "Yasb/quick/figures.js" as Figures
import "Yasb/quick/files.js" as Files
import "Yasb/quick/web.js" as Net

Item {
    id: probe
    property var bar
    function check(target) { bar = target; timer.start() }
    function verify(what, ok) {
        if (!ok) throw new Error("QML check failed for " + what)
    }
    function service(widget, type) {
        const found = Array.from(widget.resources).concat(Array.from(widget.children)).find(entry => entry instanceof type)
        verify(type + " in " + widget, !!found)
        return found
    }
    // Two days from midnight, raining at noon, in Open-Meteo's form
    function sampleForecast() {
        const time = []
        for (const day of ["2026-03-01", "2026-03-02"])
            for (let hour = 0; hour < 24; ++hour) time.push(day + "T" + String(hour).padStart(2, "0") + ":00")
        const hourly = { time }
        for (const key of Object.values(Forecast.HOURLY)) hourly[key] = time.map(() => 1)
        hourly.weather_code = time.map((_, i) => i === 12 ? 61 : 0)
        hourly.rain = time.map((_, i) => i === 12 ? 2 : 0)
        hourly.precipitation_probability = time.map((_, i) => i === 12 ? 70 : 90)
        const daily = { time: ["2026-03-01", "2026-03-02"] }
        for (const key of Object.values(Forecast.DAILY)) daily[key] = [1, 2]
        daily.sunrise = ["2026-03-01T06:41", "2026-03-02T06:40"]
        daily.sunset = ["2026-03-01T18:05", "2026-03-02T18:06"]
        const current = { time: "2026-03-01T13:15" }
        for (const key of Object.values(Forecast.CURRENT)) current[key] = 1
        Object.assign(current, { temperature_2m: 21.5, weather_code: 0, is_day: 0 })
        return { current, hourly, daily, current_units: { wind_speed_10m: "mp/h" } }
    }
    function weatherChecks(weather) {
        const service = probe.service(weather, WeatherForecast)
        verify("no forecast yet", weather.values.location === "Lisbon" && weather.values.temp === "--" && !service.ready)
        service.feed.fetchedAt = Date.now()
        service.feed.data = sampleForecast()
        verify("forecast", service.ready && weather.text === "21.5°C" && service.condition === "clearNight")
        verify("rain by the hour", weather.values.rain_chance === "70%" && weather.values.wind === "1 mph")
        verify("hours", service.upcoming[0].timeText === "13:00" && service.upcoming.length === 24 && service.hours[1].length === 24)
        verify("sun", weather.values.sunrise === "06:41" && Forecast.clock("2026-03-01T00:05", "12h") === "12:05 AM")
        verify("week", service.days[0].weekday === 0 && service.days[1].weekday === 1)
        weather.settings.hideDecimal = true
        verify("whole degrees", weather.text === "22°C")
        verify("places", Forecast.found([{ name: "Zürich", admin1: "Zürich", country: "Schweiz", latitude: 1, longitude: 2 },
            { name: "Paris", admin1: "Texas", country: "United States", latitude: 1, longitude: 2 }], " texas").length === 1
            && Forecast.fold("Zürich") === "zurich")
        WeatherStore.move("weather", { name: "Porto", latitude: 41.1, longitude: -8.6 })
        verify("a new place drops the old forecast", !service.ready && weather.values.location === "Porto")
        service.feed.data = sampleForecast()
    }
    function githubChecks(github) {
        const service = probe.service(github, GitHubNotifications)
        verify("sign-in", service.needsSignIn && service.unreadCount === 0)
        const item = (id, type, number, unread, reason) => ({ id, unread, reason, updated_at: "2026-03-01T00:00:00Z",
            repository: { full_name: "a/b", html_url: "https://github.com/a/b" },
            subject: { title: "T" + id, type, url: "https://api.github.com/repos/a/b/" + (type === "PullRequest" ? "pulls/" : "issues/") + number } })
        const rows = GitHub.rows([item(1, "PullRequest", 7, true, "review_requested"), item(2, "Issue", 8, false, "mention")])
        verify("query", GitHub.details(rows, true).includes('n0: repository(owner: "a", name: "b") { pullRequest(number: 7)'))
        service.items = GitHub.enrich(rows, { n0: { pullRequest: { state: "MERGED", mergedAt: "x", comments: { totalCount: 1 }, reviewThreads: { totalCount: 2 } } },
            n1: { issue: { state: "OPEN" } } })
        verify("notifications", service.unreadCount === 1 && service.notifications[0].statusKey === "pr-merged"
            && service.notifications[0].details === "a/b · Review requested · 3 comments"
            && service.notifications[0].url === "https://github.com/a/b/pull/7" && service.notifications[1].statusKey === "issue-open")
        service.reasonFilters = ["mention"]
        verify("reasons", service.notifications.length === 1 && service.unreadCount === 0)
        service.reasonFilters = []
        verify("next page", GitHub.nextPage('<https://api.github.com/x?page=1>; rel="prev", <https://api.github.com/x?page=3>; rel="next"') === "https://api.github.com/x?page=3"
            && GitHub.nextPage('<https://example.com/x>; rel="next"') === "")
    }
    function glazeChecks(glaze) {
        const model = glaze.model
        verify("GlazeWM offline", !model.connected && model.workspaces.length === 0)
        const space = (name, hasFocus, isDisplayed, children) => ({ type: "workspace", name, hasFocus, isDisplayed, children })
        const window = { type: "window", handle: 11, title: "First", state: { type: "tiling" } }
        const monitors = [{ handle: 65537, children: [space("10", false, false, []), space("2", true, true, [{ type: "split", children: [window] }])] },
            { handle: 9, children: [space("1", false, true, [])] }]
        model.screenName = "Test"
        let rows = model.list(monitors)
        verify("workspaces of this screen", rows.map(r => r.name + r.status).join() === "2focused_populated,10empty")
        model.monitorExclusive = false
        rows = model.list(monitors)
        verify("every workspace", rows.map(r => r.name).join() === "1,2,10" && rows[0].status === "empty")
        model.appIcons = { enabledActive: true }
        verify("workspace icons", model.list(monitors)[1].icons[0].source.startsWith("data:"))
    }
    function serverChecks(servers) {
        const service = probe.service(servers, ServerChecks)
        verify("no servers", !service.configured)
        service.configure(["example.com", { name: "B", url: "http://b" }], true, true, 99, 1, 30, false, false)
        verify("checks", service.loading && service.servers[0].url === "https://example.com" && service.options.timeout === 30 && service.options.interval === 10)
        service.answers = { 0: { code: 404, ms: 12, ssl: 40 } }
        service.finish()
        verify("server states", !service.loading && service.results[0].status === "Online" && service.results[0].ssl === 40
            && service.results[1].status === "Offline" && service.results[1].response_code === null && servers.offlineCount === 1)
    }
    function taskbarChecks(taskbar) {
        const apps = service(taskbar, TaskbarApps)
        const ids = () => apps.apps.map(app => app.id).join()
        verify("pinned apps come first", ids() === "aumid:B,aumid:WindowsTerminal,path:C:\\a.exe" && apps.apps[0].windows[0].minimized)
        verify("buttons", taskbar.buttons.length === 3)
        const dialog = { title: "Game", className: "G", process: "g.exe", canMinimize: false, fullscreen: false, minimized: false }
        verify("borderless games are no dialogs", !apps.shown(dialog) && apps.shown(Object.assign({}, dialog, { fullscreen: true }))
            && apps.shown(Object.assign({}, dialog, { minimized: true })))
        apps.strictFiltering = false
        verify("every window", apps.apps.length === 4 && ids().endsWith("path:C:\\c.exe,path:C:\\a.exe"))
        apps.onlyVisible = true
        verify("this desktop", apps.apps.length === 3)
        apps.screenName = "Test"
        verify("this screen", apps.apps.length === 3 && apps.apps[0].windows.length === 0 && apps.apps[2].windows.length === 1)
        verify("app name", apps.jumpList("path:C:\\a.exe").name === "Editor" && apps.jumpList("aumid:B").name === "Bee")
        const shells = apps.jumpList("aumid:WindowsTerminal").items
        verify("terminal profiles", shells.length === 1 && shells[0].text === "Shell" && shells[0].arguments === "-p {1}"
            && shells[0].icon === "file:///C:/T/a//b.png")
        verify("folders", Taskbar.jumpList("explorer:C:\\", Blood.state).map(item => item.target).join() === "explorer:C:\\Docs," + Taskbar.THIS_PC)
        verify("private windows", Taskbar.jumpList("aumid:MSEdge", {})[1].arguments === "--inprivate"
            && Taskbar.jumpList("path:C:\\firefox.exe", {})[1].arguments === "-private-window")
        apps.move("aumid:B", 1)
        verify("a moved pin", ids().startsWith("aumid:WindowsTerminal,aumid:B"))
        apps.pin("path:C:\\a.exe", 0)
        verify("a new pin", ids().startsWith("path:C:\\a.exe,") && Blood.state.pins[0].name === "Editor" && apps.apps[0].pinned)
        apps.unpin("aumid:B")
        verify("a removed pin", apps.apps.length === 2)
        const strip = Array.from(taskbar.children).find(item => item.objectName === "buttons")
        const button = Array.from(strip.children).find(item => item.key === "path:C:\\a.exe")
        verify("a menu for each button", taskbar.menuEntries(button).map(entry => entry.action ?? entry.type).join() === "launch,unpin,separator,close")
    }
    function moreChecks(widgets) {
        const [gpu, media, weather, github, servers, glaze, power, switcher, taskbar] = widgets
        taskbarChecks(taskbar)
        verify("GPU", gpu.visible && gpu.text === "42%" && gpu.format("{info[mem_used]}/{info[mem_total]}") === "2.0G/8.0G")
        const player = service(media, NowPlaying)
        verify("media", media.label === "Song" && player.position === 30 && player.repeat === "list" && player.thumbnail.startsWith("data:"))
        verify("media volume", media.app?.volume === 28)
        weatherChecks(weather)
        githubChecks(github)
        serverChecks(servers)
        glazeChecks(glaze)
        for (const widget of [gpu, media, weather, github, servers]) widget.togglePopup()
        verify("uptime", power.uptimeText(service(power, PowerSession).uptime) === "Up 1 d 2 h")
        verify("account", service(power, User).name === "Sam" && service(power, User).accountType === "Administrator")
        power.open()
        verify("power menu", power.opened !== null)
        switcher.toggle()
        verify("switcher", switcher.order.join() === "11,12" && switcher.current === 1)
    }
    function trayChecks(systray) {
        const model = Array.from(systray.children).find(item => item instanceof SystrayModel)
        const ids = list => Array.from({ length: list.count }, (_, i) => list.get(i).iconId).join()
        verify("notification icons", ids(model.unpinnedIcons) === "5,6" && ids(model.pinnedIcons) === "")
        verify("a program's name as its tip", model.unpinnedIcons.get(0).tip === "Chat" && model.unpinnedIcons.get(0).source.startsWith("data:"))
        model.showVolume = true
        verify("Windows' own icons", ids(model.unpinnedIcons) === "4,5,6")
        model.showVolume = false
        model.hideIcons = ["chat"]
        verify("a hidden program", ids(model.unpinnedIcons) === "6")
        model.hideIcons = []
        model.togglePinned(6)
        verify("a pinned icon", ids(model.pinnedIcons) === "6" && ids(model.unpinnedIcons) === "5")
        model.moveIcon(5, true, 0)
        verify("a dropped icon", ids(model.pinnedIcons) === "5,6" && model.unpinnedIcons.count === 0)
        model.load()
        verify("saved places", ids(model.pinnedIcons) === "5,6")
        Blood.state.tray = Blood.state.tray.filter(icon => icon.id !== 5)
        verify("an app that closed", ids(model.pinnedIcons) === "6")
        Blood.state.trayPlaces = { ours: {}, theirs: { [model.screenId]: { "C:\\Clip.exe": { is_pinned: false, index: 0 } } } }
        model.load()
        verify("places from YASB 3", ids(model.unpinnedIcons) === "6")
        const places = Tray.saved({ a: { is_pinned: true, index: 0 }, gone: { is_pinned: true, index: 1 }, b: { is_pinned: true, index: 2 } }, ["b", "a"], ["c"])
        verify("icons that are away keep their place", places.b.index === 0 && places.gone.index === 1 && places.a.index === 2 && !places.c.is_pinned)
        verify("a screen's name", Tray.screenId({ manufacturer: "Dell Inc.", name: "\\\\.\\DISPLAY1", serialNumber: "x-1" }) === "DELLINCDISPLAY1X1")
    }
    function systemChecks(widgets) {
        const [systray, desktops, brightness, dnd] = widgets
        trayChecks(systray)
        systray.togglePopup()
        const spaces = desktops.service
        verify("desktops", spaces.desktops.length === 2 && spaces.current === 1 && desktops.labelFor(spaces.desktops[0]).length > 0)
        verify("no window yet", !spaces.hasWindow)
        spaces.readForeground()
        verify("the front window", spaces.hasWindow && spaces.appPinned && !spaces.windowPinned)
        verify("a wallpaper's path", spaces.localPath("file:///C:/My%20Pictures/a.png") === "C:\\My Pictures\\a.png"
            && spaces.localPath("file://nas/a.png") === "\\\\nas\\a.png")
        desktops.openMenu(1)
        verify("desktop menu", desktops.openedMenu !== null)
        desktops.openRename(2)
        const control = service(brightness, DisplayBrightness)
        verify("brightness", brightness.visible && brightness.percent === 40 && control.displays.count === 2
            && control.displays.get(0).subtitle === "Monitor 1 · HDMI" && control.displays.get(1).contrast === 50)
        const at = (h, m) => new Date(2026, 0, 1, h, m)
        verify("night", control.isNight("22:00", "06:30", at(23, 0)) && control.isNight("22:00", "06:30", at(6, 0))
            && !control.isNight("22:00", "06:30", at(12, 0)) && control.isNight("01:00", "05:00", at(3, 0)) && !control.isNight("x", "05:00", at(3, 0)))
        brightness.togglePopup()
        verify("do not disturb", dnd.status === "disabled")
        Blood.state.quiet = 2
        verify("priority only", dnd.status === "priority" && service(dnd, DoNotDisturb).active)
    }
    function launchpadChecks(launchpad) {
        const layout = launchpad.layout
        const order = () => JSON.stringify(layout.items.map(item => item.apps ?? item))
        const rows = () => JSON.stringify(Array.from({ length: layout.count }, (_, i) => layout.get(i).group ? JSON.parse(layout.get(i).appIds) : layout.get(i).appId))
        const verifyOrder = (what, wanted) => verify("launchpad: " + what, order() === JSON.stringify(wanted) && rows() === order())
        verifyOrder("saved order", ["c!App", ["b", "a"], "d"])
        verify("an icon's file", launchpad.iconOf(launchpad.byId.a) === "file:///C:/My%20Icons/a.png")
        verify("app actions", launchpad.library.actions("a").length === 3 && launchpad.library.actions("c!App").join() === "uninstall")
        launchpad.open()
        launchpad.query = "ta"
        verify("search", launchpad.results.map(app => app.name).join() === "Beta,Delta")
        launchpad.query = ""
        layout.shift(0, 3)
        verifyOrder("moved last", [["b", "a"], "d", "c!App"])
        verify("grouped", layout.group(2, 1) === 1)
        verifyOrder("a new group", [["b", "a"], ["d", "c!App"]])
        layout.takeOut(1, "d", 0)
        verifyOrder("a group of one is an app", ["d", ["b", "a"], "c!App"])
        layout.moveInGroup(1, "a", 0)
        layout.renameGroup(1, " Pair ")
        verify("renamed", layout.nameOf(1) === "Pair" && layout.appsOf(1).join() === "a,b")
        layout.hide(["a", "d"])
        verifyOrder("hidden apps", ["b", "c!App"])
        verify("hidden list", layout.hidden.join() === "a,d")
        layout.unhide(["d", "a"])
        verifyOrder("shown again", ["b", "c!App", "a", "d"])
        verify("group a selection", layout.groupApps(["a", "c!App"]) === 1)
        verifyOrder("in the first one's place", ["b", ["c!App", "a"], "d"])
        layout.ungroup(1)
        verifyOrder("ungrouped", ["b", "c!App", "a", "d"])
        layout.sync(["a", "b", "new"])
        verifyOrder("installed and removed", ["b", "a", "new"])
    }
    function keyChecks(launchpad) {
        const same = (text, modifiers, key) => { const keys = Keys.parse(text); return keys?.modifiers === modifiers && keys?.key === key }
        verify("shortcuts", same("ctrl + Shift+f1", 6, 0x70) && same("win+space", 8, 32) && same("alt+numpad3", 1, 0x63) && same("f24", 0, 0x87)
            && !Keys.parse("ctrl") && !Keys.parse("a+b") && !Keys.parse("alt+f25") && !Keys.parse(""))
        const hotkey = Array.from(launchpad.children).find(item => item instanceof Hotkey)
        verify("a shortcut knows its bar", hotkey.on === "Test")
        launchpad.settings.hotkey = "alt+q"
        let count = 0
        hotkey.activated.connect(() => ++count)
        Shortcuts.list = Shortcuts.entries()
        verify("registered", Shortcuts.list.length === 1 && Shortcuts.list[0].key === 81)
        Blood.state.shortcut = { count: 1, place: 0, monitor: "65537" }
        verify("pressed", count === 1)
        Blood.state.shortcut = { count: 2, place: 5, monitor: "65537" }
        verify("another's", count === 1)
    }
    function komorebiChecks(komorebi) {
        const model = service(komorebi, KomorebiWorkspacesModel)
        const [first, web] = model.workspaces
        verify("komorebi", model.connected && model.monitorIndex === 0 && !model.paused && model.workspaces.length === 2)
        verify("its workspaces", !first.populated && first.layout === "BSP" && web.name === "Web" && web.active && web.focused && web.windowCount === 2)
        model.appIcons = { enabledActive: true, hideFloating: true }
        verify("their icons", model.workspaces[1].icons.length === 1 && model.workspaces[1].icons[0].title === "First")
        Blood.state.komorebi = {}
        verify("komorebi closed", !model.connected && model.workspaces.length === 0)
    }
    function obsChecks(obs) {
        const studio = service(obs, ObsStudio)
        verify("SHA-256", Sha.sha256("abc") === "ungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0=" && Sha.sha256("") === "47DEQpj8HBSa+/TImW+5JCeuQeRkm5NMpJWZG3hSuFU="
            && Sha.sha256("é".repeat(40)).length === 44)
        verify("OBS closed", !studio.connected && !obs.shown)
        studio.apply("GetStreamStatus", { outputActive: true, outputDuration: 5000 })
        studio.apply("RecordStateChanged", { outputActive: true, outputState: "OBS_WEBSOCKET_OUTPUT_PAUSED" })
        studio.apply("CurrentProgramSceneChanged", { sceneName: "Desk" })
        verify("OBS", studio.streaming.duration === 5000 && studio.recording.paused && studio.scene === "Desk" && obs.recording)
        studio.answered = true
        studio.lost()
        verify("OBS password", studio.error !== "" && !studio.recording.active)
    }
    function connectChecks(widgets) {
        const [network, bluetooth, notifications] = widgets
        const wifi = service(network, WifiNetworks)
        verify("network", network.connectionName === "Home" && network.format("{name} {signal} {ip}") === "Home 75 10.0.0.2" && network.connectionStatus === "Connected, metered")
        verify("Wi-Fi networks", wifi.networks.count === 3 && wifi.networks.get(0).connected && wifi.networks.get(2).hidden)
        network.togglePopup()
        verify("Wi-Fi is watched", WifiWatch.on)
        Blood.state.wifiNetworks = [{ ssid: "Cafe", hidden: false, quality: 90, secured: false, connected: true, known: true, autoConnect: true }]
        verify("Wi-Fi networks change", wifi.networks.count === 1 && wifi.networks.get(0).quality === 90)
        Blood.state.network = {}
        verify("no network", network.primary.kind === "none" && network.format("{name}") === "Disconnected")
        const monitor = service(bluetooth, BluetoothMonitor)
        bluetooth.settings.deviceAliases = { Buds: "Headphones" }
        verify("Bluetooth", bluetooth.radioOn && bluetooth.format("{device_name} {device_count}") === "Headphones 1")
        verify("devices", monitor.devices.count === 2 && monitor.devices.get(0).profiles === "mic, audio" && monitor.nearby.get(0).name === "TV")
        bluetooth.togglePopup()
        const center = service(notifications, NotificationCenter)
        const [first, second, third] = center.notifications
        verify("notifications", center.count === 3 && first.id === 4000000000 && first.body === "one\ntwo" && first.icon.startsWith("data:"))
        verify("their times", first.time === Date.UTC(2026, 9, 23, 10) && second.time === 1700000000000 && center.sent("2026-10-23T12:00:00+02:00") === first.time)
        verify("grouped by app", notifications.groups.length === 2 && notifications.groups[0].items.length === 2)
        verify("a picture's address", center.url("C:\\My #1\\a.png") === "file:///C:/My%20%231/a.png" && third.logo === "")
        verify("quiet notifications", center.doNotDisturb)
        notifications.togglePopup()
    }
    function upkeepChecks(widgets) {
        const [updates, visualizer, logitech, wallpapers] = widgets
        const found = service(updates, AvailableUpdates)
        verify("updates", found.count === 3 && found.restartRequired && updates.shown && updates.bySource.winget === 2)
        verify("when they were checked", found.checked.getTime() === 1700000100000 && isNaN(found.sources[2].checked) && !found.sources[2].installed)
        found.skip("winget", "G.G")
        verify("a version is skipped", found.count === 2 && found.skipped[0].name === "Git" && found.skipped[0].version === "2.0")
        found.restore("winget", "G.G")
        updates.settings.exclude = ["edge"]
        verify("and restored, and another left out", found.count === 2 && found.skipped.length === 0)
        updates.togglePopup()
        const audio = service(visualizer, AudioLevels)
        verify("a silent visualizer", audio.number > 0 && !audio.playing && audio.levels.length === visualizer.count)
        Blood.state.audioLevels = { [audio.number]: { playing: true, levels: new Array(visualizer.count).fill("0.500").join() } }
        verify("a visualizer", audio.playing && visualizer.shown && visualizer.samples[3] === 0.5)
        for (const style of ["dots", "waves", "bars"]) visualizer.settings.style = style
        const monitor = service(logitech, LogitechMonitor)
        verify("Logitech", monitor.devices.count === 2 && monitor.devices.get(0).percent === 40 && monitor.devices.get(1).voltage === 3859)
        logitech.togglePopup()
        monitor.refresh()
        Blood.state.logitech = { refreshed: 1, devices: [] }
        verify("its refresh", monitor.loading && monitor.devices.count === 0)
        const library = service(wallpapers, WallpaperLibrary)
        let told = ""
        library.wallpaperSet.connect(path => told = path)
        wallpapers.toggleGallery()
        verify("looking for wallpapers", library.scanning && wallpapers.opened !== null)
        Blood.state.wallpaperImages = ["C:\\w\\one.png", "C:\\w\\Two.a.jpg"]
        Blood.state.wallpapers = { scans: 1, sets: 0, screens: 1, playing: false, current: { "65537": "c:\\w\\two.a.jpg" } }
        verify("wallpapers", !library.scanning && library.images[1].name === "Two.a" && library.currentIndex("Test") === 1 && library.currentIndex("Other") === -1)
        verify("setting one", library.setWallpaper("C:\\w\\one.png"))
        Blood.state.wallpapers = { scans: 1, sets: 1, screens: 1, path: "C:\\w\\one.png", current: {} }
        verify("it is set", told === "C:\\w\\one.png")
        const small = Qt.createQmlObject("import Yasb\nWallpaperThumbnail { path: 'a'; size: Qt.size(4, 5) }", wallpapers)
        Blood.state.wallpaperMade = { count: 1, items: [{ path: "a", width: 4, height: 5, file: "C:\\my #\\1.png" }] }
        verify("a small picture", small.source.toString() === "file:///C:/my %23/1.png")
        wallpapers.toggleGallery()
    }
    // Every provider of Quick Launch, with made-up answers from Windows
    function quickChecks(widget) {
        const search = service(widget, QuickLaunchSearch), settings = widget.settings
        const answer = (id, rows) => Blood.state.quickAnswers = { count: id, items: [{ id, rows }] }
        // Answers the newest question, and those it leads to
        const settle = (...answers) => { for (const rows of answers) answer(QuickAnswers.asked, rows); search.refresh() }
        const titles = () => search.rows.map(row => row.title)
        const find = text => { search.search(text); return titles() }
        for (const name of ["bookmarks", "calculator", "clipboardHistory", "binance", "currency", "devTools", "emoji", "hackerNews", "ipInfo", "killProcess", "portViewer", "windowsSettings",
            "snippets", "ssh", "systemCommands", "unitConverter", "vscode", "webSearch", "windowSwitcher", "windowsTerminal", "worldClock", "wsl"]) settings[name].enabled = true
        settings.bookmarks.prefix = "bm"
        settings.bookmarks.options = { browser: "chrome" }
        verify("26 providers", search.active.length === 26 && search.prefixes.length === 25)

        verify("a recent app first", find("")[0] === "Beta" && search.results.count === 4)
        const first = QuickAnswers.asked
        answer(first - 1, [["a", "Alpha - Maker"]])
        answer(first, [["Microsoft.Mouse", "Mouse", "Pointer speed"]])
        verify("a search for apps", find("al")[0] === "Alpha" && search.prediction === "alpha" && search.results.get(0).description === "Alpha - Maker"
            && search.results.get(0).icon.endsWith("My%20Icons/a.png"))
        verify("the control panel", find("mou")[0] === "Mouse" && search.contextActions(0)[1].label === "Copy canonical name")
        search.search("gam")
        search.execute(0)
        verify("what is run is remembered", find("")[0] === "Gamma" && QuickAnswers.kept.recent["Gamma::UWP::c!App"].count === 1)

        const sums = { "= 2+3*4": "14", "= 2^3^2": "512", "= -7 % 3": "2", "= sqrt(144)/5": "2.4", "= 15% of 200": "30", "= 1,000+1": "1001", "= max(1, 2)": "2", "= round(2.5)": "2",
            "= 2+": "2+", "= constructor(1)": "constructor(1)", "= 1/0": "1/0", "~ 10 kg to lb": "22.0462 Pounds", "~ 72 f to c": "22.2222 Celsius", "~ 1 gb to mb": "1,024 Megabytes" }
        for (const sum in sums) verify(sum + " is " + find(sum)[0], titles()[0] === sums[sum])
        search.host.held.binance = { at: Date.now(), value: { prices: { BTCUSDT: 50000 } } }
        verify("coins", find("crypto 2k btc")[0] === "2000 BTC = 100,000,000.00 USDT")
        QuickAnswers.kept.currency_rates = { rates: Figures.rates("<Cube currency='USD' rate='1.25'/><Cube currency='GBP' rate='0.5'/>"), timestamp: Date.now() / 1000 }
        verify("money", find("$ 100 usd gbp")[0] === "£40 GBP" && find("$ 1 abc usd")[0] === "Unknown currency: ABC")

        verify("a colour", JSON.stringify(find("c: tomato").slice(0, 5)) === JSON.stringify(["#FF6347", "rgb(255, 99, 71)", "hsl(9, 100%, 64%)", "hsv(9, 72%, 100%)", "hwb(9, 28%, 0%)"])
            && titles().length === 20 && search.results.get(0).icon.startsWith("data:image/svg"))
        for (const same of ["lab(53.23, 80.11, 67.22)", "oklch(0.628 0.2577 29.23)", "hsl(0, 100%, 50%)", "rgb(255 0 0)", "255,0,0", "#f00"]) verify(same, find("c: " + same)[0] === "#FF0000")
        verify("an old notation with alpha", find("c: rgba(255,85,0,0.5)")[0] === "#FF550080" && titles()[1] === "rgba(255, 85, 0, 0.5)")
        verify("contrast", find("c: contrast #fff vs #000")[0] === "21.00:1" && find("c: lighten red 20").length === 3 && find("c: mix red + blue").length === 7
            && find("c: harmony red").length === 11 && find("c: blind red").length === 5 && find("c: nope")[0] === "Invalid color")
        verify("emoji", find(": grinning face")[0] === "Grinning Face" && search.results.get(0).iconText === "😀")
        search.search("tz ")
        settle([["60"].concat(Array(80).fill("540"))])
        verify("city times", titles().length === 1 && titles()[0].startsWith("Tokyo - ") && search.rows[0].description.includes("UTC+9 (8h ahead) - pinned"))

        search.search("dev uuid 2")
        settle([["0f".repeat(4096)]])
        verify("UUIDs", titles().length === 2 && titles()[0] === "0f0f0f0f-0f0f-4f0f-8f0f-0f0f0f0f0f0f")
        verify("passwords", find("dev pw 20")[0].length === 20 && titles()[2] === "f".repeat(20))
        verify("Base64", find("dev base64 é")[0] === "w6k=" && find("dev base64 w6k=")[1] === "é")
        verify("a token", find("dev jwt a.eyJzdWIiOiJ4IiwiZXhwIjowfQ.b")[1] === "sub: x" && titles()[2] === "exp: 0 (1970-01-01 00:00:00 UTC)")
        verify("addresses", find("dev url a b")[0] === "a%20b" && find("dev ts 2024-01-02")[3] === "Unix: 1704153600" && find("dev").length === 0)
        verify("a list of tools", find("dev ").length === 8 && search.rows[1].query === "hash ")
        const net = (typed, title) => verify(typed, find("ip " + typed).includes(title))
        net("calc 192.168.1.77/26", "Host Range: 192.168.1.65 - 192.168.1.126")
        net("calc 10.0.0.0/255.0.0.0", "Total Hosts: 16,777,214")
        net("calc 2001:db8::/32", "Total Hosts: 79,228,162,514,264,337,593,543,950,336")
        net("check 172.20.0.1", "Type: Private")
        net("check fe80::1", "Expanded: fe80:0000:0000:0000:0000:0000:0000:0001")
        net("check 192.168.1.1", "Integer: 3232235777")
        net("check 300.1.1.1", "Invalid IP address")

        search.search("/ report")
        verify("files are awaited", search.loading)
        settle([["disk", ""], ["C:\\Docs\\Report.pdf", "0", "2048", "0", "1700000000000"], ["C:\\report", "1", "0", "0", "0"]])
        verify("files", titles().join() === "Report.pdf,report" && search.rows[0].description === "2.0 KB - C:\\Docs" && search.results.get(0).path === "C:\\Docs\\Report.pdf"
            && search.preview(0).metadata[1] === "2.0 KB" && !search.preview(0).shown && search.contextActions(1).length === 2 && !search.loading)
        search.search("bm ")
        settle([[JSON.stringify({ roots: { bookmark_bar: { type: "folder", name: "Bar", children: [{ type: "url", name: "Blood", url: "https://blood.example" }] } } })]])
        verify("bookmarks", titles()[0] === "Blood" && search.rows[0].description === "Chrome  •  Bar  •  https://blood.example" && find("bm zz")[0] === "No bookmarks matching zz")
        search.search("vsc ")
        settle([], [[JSON.stringify({ entries: [{ fileUri: "file:///c%3A/a/notes.md" }, { folderUri: "file:///c%3A/work/my%20app" }] })]])
        verify("VS Code", titles().join() === "Folders & Workspaces,my app,Files,notes.md" && search.rows[1].description === "c:\\work\\my app" && find("vsc note")[0] === "notes.md")

        search.search("; ")
        verify("a form", search.preview(0).fields.length === 2)
        search.previewAction(0, "save_snippet", { title: "Sign", content: "Hi\n{{date:%Y}}" })
        verify("a snippet", find("; ")[0] === "Sign" && search.preview(0).text === "Hi\n{{date:%Y}}" && search.contextActions(0).length === 3)
        search.runContextAction(0, "1")
        verify("is edited", search.preview(0).kind === "edit" && search.preview(0).fields[0].value === "Sign")
        search.runContextAction(0, "2")
        verify("and deleted", titles().length === 1)
        const config = "# mine\nHost web\n    HostName 10.0.0.1\n    User root\n    Port 22\n\nHost *\n    User any\n"
        search.search("ssh ")
        settle([[config]])
        verify("SSH hosts", titles().join() === "web,Add new connection" && search.rows[0].description === "10.0.0.1 · user: root · port: 22")
        verify("the SSH file", Files.rewritten(config, "web", { host: "www", hostname: "h" }) === "# mine\nHost www\n    HostName h\n\nHost *\n    User any\n"
            && Files.rewritten("Host a\n", "", { host: "b" }) === "Host a\n\nHost b\n\n")
        search.search("cb ")
        settle([["success"], ["i1", "1700000000000", "Text, HTML Format", "text", " two\nwords ", "", "", ""], ["i2", "1700000000000", "Bitmap", "image", "data:image/png;base64,AA", "4", "5", "2048"]])
        verify("the clipboard", titles().join() === "two words,Image - 4x5,Clear clipboard history" && search.preview(1).image_data.startsWith("data:") && search.contextActions(0).length === 2)

        verify("windows", find("win sec")[0] === "Second" && find("win ").length === 3)
        search.search("! chat")
        settle([["1", "Chat.exe", "1048576"], ["2", "chat.exe", "1048576"], ["3", "csrss.exe", "5"]])
        verify("processes", titles().join() === "Kill Chat.exe" && search.rows[0].description === "2 processes, 2.0 MB" && find("! csrss").length === 0)
        search.search("pv 80")
        settle([["TCP", "0.0.0.0:8080", "8080", "0.0.0.0:0", "0", "LISTENING", "9", "web.exe"], ["TCP", "10.0.0.2:80", "80", "1.1.1.1:443", "443", "ESTABLISHED", "9", "web.exe"], ["UDP", "0.0.0.0:53", "53", "*:*", "0", "", "4", "dns.exe"]])
        verify("ports", titles().join() === "TCP 0.0.0.0:8080  (web.exe)" && find("pv kill 443")[0] === "Kill web.exe" && titles().length === 1 && find("pv dns").length === 1)
        verify("system commands", find("> sleep")[0] === "Sleep" && find("> ").length === 8 && find("@ dark mode")[0] === "Colors")
        verify("the web", find("? a b")[0] === 'Search Google for "a b"' && titles().length === 10)
        search.search("wt ")
        const asked = QuickAnswers.asked
        for (const id of [asked - 1, asked]) { answer(id, []); answer(QuickAnswers.asked, []) }
        answer(asked - 2, [['{ "profiles": { "list": [ {"guid": "{1}", "name": "Shell", "commandline": "sh.exe"}, {"guid": "{2}", "name": "No", "hidden": true}, ] } }']])
        settle([["wt.exe", "0", "0"]])
        verify("Windows Terminal", titles().join() === "Shell" && search.rows[0].description === "sh.exe")
        search.search("wsl ")
        verify("WSL is awaited", search.loading && titles()[0] === "Loading WSL distributions...")
        settle([["0", ""]], [["0", "  NAME      STATE           VERSION\n* Ubuntu    Running         2\n  Debian    Stopped         2\n"]],
            [["0", "Something in any language\n\nNAME            FRIENDLY NAME\nUbuntu          Ubuntu\nkali-linux      Kali Linux Rolling\n"]])
        verify("WSL", titles().join() === "Installed Distributions,Ubuntu,Debian,Available Online,kali-linux" && search.rows[1].description === "Running · WSL2 · Default · Enter to Stop")
        verify("topics", find("hn ").length === 8 && find("hn sho")[0] === "Show HN")
        const story = Net.stories('<rss><item><title><![CDATA[A & B]]></title><description><![CDATA[<p>Points: 12</p><p># Comments: 3</p>]]></description><link>https://a.example/?x=1&amp;y=2</link><dc:creator>sam</dc:creator></item></rss>')
        verify("a story", story[0].title === "A & B" && story[0].points === 12 && story[0].comments === 3 && story[0].link === "https://a.example/?x=1&y=2" && story[0].creator === "sam")
        search.search("gh ")
        settle([["0", "%YASB_GITHUB_TOKEN%\r\n"]])
        verify("GitHub", titles()[0] === "Sign in to GitHub")

        search.deactivate()
        verify("closed", search.results.count === 0 && !search.open)
        const lens = { x: 0, y: 0, width: 100, height: 100 }
        search.excludeFromCapture(lens)
        search.colorsAround(5, 5, 1)
        answer(QuickAnswers.asked, [["#010203"]])
        verify("the picker", lens.pixels[0] === "#010203" && lens.title.startsWith("YASB"))
        settings.homePage = true
        widget.toggle()
        verify("a home page", search.results.count === 25 && search.results.get(0).title === "bm")
    }
    function exercise() {
        const cpu = bar.leftSlot.content.children[0].item
        const custom = bar.centerSlot.content.children[0].item
        const clock = bar.centerSlot.content.children[1].item
        const widgets = bar.rightSlot.content.children
        const memory = widgets[0].item
        const disk = widgets[1].item
        const language = widgets[2].item
        const battery = widgets[3].item
        const network = widgets[4].item
        const active = widgets[5].item
        const bin = widgets[6].item
        const plan = widgets[7].item
        const volume = widgets[8].item
        const mic = widgets[9].item
        const own = service(bar.centerSlot.content.children[2].item, ServerChecks)
        verify("a widget made from another", own.servers.length === 2 && own.options.interval === 60)
        verify("volume", volume.format("{device} {level}") === "Speakers 73%")
        verify("microphone", mic.format("{device} {level}") === "USB Mic mute")
        verify("CPU and memory", cpu.text === "42%" && memory.text === "75%")
        verify("custom theme", custom.text === "#ffcc00")
        verify("clock", clock.text.length > 0)
        verify("disk", disk.text === "60%")
        verify("language", language.text === "en-US")
        verify("battery", battery.shown && battery.text === "82%")
        verify("network", network.text.includes("16.0 Kbps"))
        verify("window", active.tracker.text === "Test window")
        active.tracker.toggleLabel()
        verify("alternate label", active.tracker.text.includes("Editor"))
        active.tracker.toggleLabel()
        active.settings.rewrite = [{ pattern: "(Test) window", replacement: "\\1 editor", "case": "upper" }]
        verify("title rewrite", active.tracker.text === "TEST EDITOR")
        active.settings.monitorExclusive = true
        verify("other screen", !active.tracker.hasWindow)
        active.tracker.screenName = "Other"
        verify("same screen", active.tracker.hasWindow && active.tracker.window.process.pid === 45)
        active.settings.ignoreProcesses = ["editor.exe"]
        verify("process filter", !active.tracker.hasWindow)
        verify("bin", !bin.empty && bin.description.includes("4.0 KB"))
        verify("power plan", plan.activePlan === "Balanced")
        for (const widget of [cpu, memory, disk, language, network, battery, plan, volume, mic]) widget.togglePopup()
        clock.toggleCalendar()
        ClockStore.runTimer(60, "Demo")
        const id = ClockStore.timers[0].id
        ClockStore.pauseTimer(id)
        verify("pause", ClockStore.timers[0].paused > 0)
        ClockStore.resumeTimer(id)
        ClockStore.tick(ClockStore.timers[0].endsAt)
        verify("timer", ClockStore.queue[0].name === "Demo")
        ClockStore.snooze(5)
        verify("snooze", ClockStore.timers[0].duration === 300)
        ClockStore.cancelTimer(ClockStore.timers[0].id)
        ClockStore.saveAlarm(0, 12, 15, [], "Noon")
        ClockStore.tick(ClockStore.alarms[0].next)
        verify("one-shot", !ClockStore.alarms[0].on && ClockStore.queue[0].name === "Noon")
        ClockStore.stop()
        moreChecks(Array.from(widgets).slice(10, 19).map(slot => slot.item))
        systemChecks(Array.from(widgets).slice(19, 23).map(slot => slot.item))
        const [launchpad, komorebi, obs] = Array.from(widgets).slice(23, 26).map(slot => slot.item)
        launchpadChecks(launchpad)
        keyChecks(launchpad)
        komorebiChecks(komorebi)
        obsChecks(obs)
        connectChecks(Array.from(widgets).slice(26, 29).map(slot => slot.item))
        upkeepChecks(Array.from(widgets).slice(29, 33).map(slot => slot.item))
        quickChecks(widgets[33].item)
        orderChecks()
        Qt.callLater(() => Blood.send("smoke-ok"))
    }
    function orderChecks() {
        const at = bar.Window.window
        verify("where the bar opens", at.x === 10 && at.y === 20 && at.width === 700 && at.height === 40)
        const win = bar.Window.window, before = win.items.map(item => item.place)
        win.arranging = true
        const loader = Array.from(bar.parent.children).find(child => child instanceof Loader && child.item instanceof Arranger)
        verify("reordering", !!loader)
        const arranger = loader.item, all = arranger.shown()
        verify("widgets to reorder", all.length > 2 && all.every(widget => widget.place >= 0 && widget.name && widget.to > widget.from))
        verify("the nearest place", arranger.nearest(all[1].from - 1).before === all[1].place)
        arranger.place(before[1], { slot: win.items[0].slot, before: before[0] })
        verify("a dragged widget", win.items[0].place === before[1] && win.items[1].place === before[0] && win.items.length === before.length)
        arranger.place(before[1], { slot: "right", before: -1 })
        verify("a widget in another slot", win.items[before.length - 1].place === before[1] && win.items[before.length - 1].slot === "right")
        arranger.done(false)
        verify("a cancelled order", !win.arranging && win.items.map(item => item.place).join() === before.join())
    }
    Timer {
        id: timer
        interval: 250
        onTriggered: probe.exercise()
    }
}
