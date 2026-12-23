pragma Singleton
import QtQuick

QtObject {
    id: store
    property var alarms: []
    property var timers: []
    property var queue: []
    property real now: Date.now()
    property int serial: 0
    property int soundSeconds: 60
    property int soundInterval: 3000
    property real soundUntil: 0
    property real nextSound: 0

    Component.onCompleted: {
        const saved = Blood.state.clockData ?? {}
        if (Array.isArray(saved.alarms))
            alarms = saved.alarms.filter(a => a && Array.isArray(a.days) && Number.isFinite(a.next))
        if (Array.isArray(saved.timers))
            timers = saved.timers.filter(t => t && t.duration > 0 && (t.endsAt > 0 || t.paused > 0))
        for (const row of alarms.concat(timers)) serial = Math.max(serial, Number(row.id) || 0)
        tick(Date.now())
    }
    function persist() {
        if (Blood.state.testing) return
        if (!Blood.send("clock-save " + JSON.stringify({ alarms, timers })))
            console.warn("Could not queue alarm changes")
    }
    // Days run Monday (0) to Sunday (6). Construct local dates across DST boundaries.
    function nextTime(hour, minute, days, after) {
        const d = new Date(after)
        for (let i = 0; i <= 7; ++i) {
            const next = new Date(d.getFullYear(), d.getMonth(), d.getDate() + i, hour, minute)
            if (next.getTime() > after && (!days.length || days.includes((next.getDay() + 6) % 7)))
                return next.getTime()
        }
        return 0
    }
    function saveAlarm(id, hour, minute, days, name) {
        const row = { id: id || ++serial, hour, minute, days: Array.from(days), name, on: true,
            snoozedUntil: 0, next: nextTime(hour, minute, days, Date.now()) }
        alarms = alarms.filter(a => a.id !== id).concat([row]).sort((a, b) =>
            a.hour * 60 + a.minute - b.hour * 60 - b.minute)
        persist()
    }
    function removeAlarm(id) {
        alarms = alarms.filter(a => a.id !== id)
        queue = queue.filter(r => r.id !== id)
        persist()
    }
    function turnAlarm(id, on) {
        alarms = alarms.map(a => a.id !== id ? a : Object.assign({}, a, {
            on, snoozedUntil: 0, next: nextTime(a.hour, a.minute, a.days, Date.now())
        }))
        if (!on) queue = queue.filter(r => r.id !== id)
        persist()
    }
    function order(rows) {
        return rows.sort((a, b) => (a.endsAt || Infinity) - (b.endsAt || Infinity))
    }
    function runTimer(seconds, name) {
        if (!(seconds > 0)) return
        now = Date.now()
        timers = order(timers.concat([{ id: ++serial, name, duration: seconds, paused: 0, endsAt: now + seconds * 1000 }]))
        persist()
    }
    function pauseTimer(id) {
        timers = order(timers.map(t => t.id !== id || !t.endsAt ? t : Object.assign({}, t, {
            paused: Math.max(1, Math.ceil((t.endsAt - Date.now()) / 1000)), endsAt: 0
        })))
        persist()
    }
    function resumeTimer(id) {
        now = Date.now()
        timers = order(timers.map(t => t.id !== id || !t.paused ? t : Object.assign({}, t, {
            endsAt: now + t.paused * 1000, paused: 0
        })))
        persist()
    }
    function cancelTimer(id) {
        timers = timers.filter(t => t.id !== id)
        persist()
    }
    function stop() {
        queue = queue.slice(1)
        startSound()
    }
    function snooze(minutes) {
        const ring = queue[0]
        if (!ring) return
        if (ring.kind === "timer") runTimer(minutes * 60, ring.name)
        else {
            const next = Date.now() + minutes * 60000
            alarms = alarms.map(a => a.id === ring.id ? Object.assign({}, a, { on: true, next, snoozedUntil: next }) : a)
            persist()
        }
        stop()
    }
    function startSound() {
        soundUntil = Date.now() + soundSeconds * 1000
        nextSound = 0
    }
    function tick(at) {
        now = at
        const due = []
        if (alarms.some(a => a.on && a.next <= at)) {
            alarms = alarms.map(a => {
                if (!a.on || a.next > at) return a
                due.push({ kind: "alarm", id: a.id, name: a.name, at: a.next })
                return Object.assign({}, a, { on: a.days.length > 0, snoozedUntil: 0,
                    next: nextTime(a.hour, a.minute, a.days, at) })
            })
        }
        if (timers.some(t => t.endsAt && t.endsAt <= at)) {
            timers = timers.filter(t => {
                if (!t.endsAt || t.endsAt > at) return true
                due.push({ kind: "timer", id: t.id, name: t.name, duration: t.duration, at: t.endsAt })
                return false
            })
        }
        if (due.length) {
            if (!queue.length) startSound()
            queue = queue.concat(due.filter(r => at - r.at < 300000))
            persist()
        }
        if (queue.length && at < soundUntil && at >= nextSound && !Blood.state.testing) {
            Blood.send("alarm-beep")
            nextSound = at + Math.max(500, soundInterval)
        }
    }
    readonly property Timer ticker: Timer {
        interval: 500
        repeat: true
        running: store.alarms.some(a => a.on) || store.timers.length > 0 || store.queue.length > 0
        onTriggered: store.tick(Date.now())
    }
}
