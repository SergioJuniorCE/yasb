import QtQuick

QtObject {
    property int hours
    property bool includePluggedIn
    readonly property var levels: Usage.levels.filter(x => x.stamp >= Date.now() - hours * 3600000)
    readonly property var apps: []
    readonly property bool loading: false
    readonly property string error: qsTr("Per-app battery use is unavailable in this build.")
}
