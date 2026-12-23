import QtQuick

QtObject {
    readonly property var modes: ["unknown", "disabled", "priority", "alarms"]
    readonly property string status: modes[Blood.state.quiet ?? 0]
    readonly property bool available: status !== "unknown"
    readonly property bool active: status === "priority" || status === "alarms"
    function setStatus(mode) {
        const number = modes.indexOf(mode)
        if (available && number > 0) Blood.send("quiet " + number)
    }
    function toggle(mode) { setStatus(status === "disabled" ? mode : "disabled") }
    function cycle() { setStatus({ disabled: "priority", priority: "alarms", alarms: "disabled" }[status]) }
}
