import QtQuick

// Every bar sees the same deadlines. Only the shared store schedules and persists them.
QtObject {
    property string soundFile
    property int soundSeconds
    property int soundInterval
    readonly property var alarms: ClockStore.alarms
    readonly property var timers: ClockStore.timers
    readonly property real now: ClockStore.now
    readonly property var ringing: ClockStore.queue[0] ?? null
    onSoundSecondsChanged: ClockStore.soundSeconds = soundSeconds
    onSoundIntervalChanged: ClockStore.soundInterval = soundInterval
    function saveAlarm(id, hour, minute, days, name) { ClockStore.saveAlarm(id, hour, minute, days, name) }
    function removeAlarm(id) { ClockStore.removeAlarm(id) }
    function turnAlarm(id, on) { ClockStore.turnAlarm(id, on) }
    function runTimer(seconds, name) { ClockStore.runTimer(seconds, name) }
    function cancelTimer(id) { ClockStore.cancelTimer(id) }
    function pauseTimer(id) { ClockStore.pauseTimer(id) }
    function resumeTimer(id) { ClockStore.resumeTimer(id) }
    function stop() { ClockStore.stop() }
    function snooze(minutes) { ClockStore.snooze(minutes) }
}
