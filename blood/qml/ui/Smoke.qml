import QtQuick
import Yasb

Item {
    id: probe
    property var bar
    function check(target) { bar = target; timer.start() }
    function verify(what, ok) {
        if (!ok) throw new Error("QML check failed for " + what)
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
        Qt.callLater(() => Blood.send("smoke-ok"))
    }
    Timer {
        id: timer
        interval: 250
        onTriggered: probe.exercise()
    }
}
