import QtQuick
import Yasb
import "Yasb/forecast.js" as Forecast
import "Yasb/github.js" as GitHub
import "Yasb/taskbar.js" as Taskbar
import "Yasb/tray.js" as Tray

Item {
    id: probe
    property var bar
    function check(target) { bar = target; timer.start() }
    function verify(what, ok) {
        if (!ok) throw new Error("QML check failed for " + what)
    }
    function service(widget, type) {
        const found = Array.from(widget.resources).find(entry => entry instanceof type)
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
        Qt.callLater(() => Blood.send("smoke-ok"))
    }
    Timer {
        id: timer
        interval: 250
        onTriggered: probe.exercise()
    }
}
