import QtQuick

QtObject {
    readonly property real itemCount: Blood.state.bin?.count ?? 0
    readonly property real sizeBytes: Blood.state.bin?.bytes ?? 0
    function open() { Blood.send("bin-open") }
    function empty() { if (itemCount > 0) Blood.send("bin-empty") }
}
