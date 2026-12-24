import QtQuick

// An item, as only those know their window
Item {
    id: root
    property string source: "auto"
    property int bands: 24
    property bool stereo: false
    property string monoChannel: "average"
    property bool reverse: false
    property int sensitivity: 50
    property int smoothness: 55
    property bool autoGain: true
    property int freqMin: 50
    property int freqMax: 12000
    property int framerate: 60
    property int idleAfter: 2000
    property bool running: true

    property int number: 0
    readonly property var now: Blood.state.audioLevels?.[number]
    // Stays the same when only another visualizer's changed
    readonly property string text: now?.levels ?? ""
    readonly property var levels: text ? text.split(",").map(Number) : new Array(Math.max(2, bands)).fill(0)
    // Nobody sees the levels of a hidden bar
    readonly property bool seen: Window.window?.visible ?? true
    readonly property bool playing: now?.playing ?? false
    readonly property string order: JSON.stringify({ id: number, source, bands, stereo, monoChannel, reverse, sensitivity, smoothness, autoGain,
        freqMin, freqMax, framerate, idleAfter, running: running && seen })
    onOrderChanged: Qt.callLater(tell)

    function tell() { if (number) Blood.send("audio-levels " + order) }
    Component.onCompleted: number = LevelCount.take()
    Component.onDestruction: {
        Blood.send("audio-levels-end " + number)
        number = 0
    }
}
