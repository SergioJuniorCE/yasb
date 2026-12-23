import QtQuick

QtObject {
    property int updateInterval
    readonly property bool available: Blood.state.battery?.percent !== undefined
    readonly property var data: {
        const sample = Blood.state.battery
        const remaining = sample?.timeRemaining ?? -1
        const hours = Math.floor(remaining / 3600)
        const minutes = Math.floor(remaining / 60) % 60
        return { percent: sample?.percent ?? 0, charging: !!sample?.charging,
            pluggedIn: !!sample?.pluggedIn, timeUnlimited: !!sample?.pluggedIn,
            timeUnknown: remaining < 0, timeRemaining: remaining,
            timeText: hours + ":" + String(minutes).padStart(2, "0"),
            timeNatural: (hours > 0 ? hours + " h " : "") + minutes + " min" }
    }
    Component.onCompleted: Usage.observeBattery()
}
