import QtQuick
import QtQuick.Controls

Window {
    id: menu
    required property Item bar
    required property point position
    required property rect area
    flags: Qt.Popup | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    x: Math.min(position.x, area.x + area.width - width)
    y: Math.min(position.y, area.y + area.height - height)
    width: 170
    height: actions.implicitHeight
    visible: true
    // Settings and yasbc can change it too
    Component.onCompleted: Blood.send("autostart")
    onVisibleChanged: if (!visible) destroy()
    Column {
        id: actions
        width: parent.width
        Button {
            width: parent.width
            text: qsTr("Reload Bar")
            onClicked: { Blood.send("reload"); menu.close() }
        }
        Button {
            width: parent.width
            text: qsTr("Reorder Widgets")
            onClicked: { menu.bar.Window.window.arranging = true; menu.close() }
        }
        Button {
            width: parent.width
            text: Blood.state.autostart ? qsTr("Don't Start with Windows") : qsTr("Start with Windows")
            onClicked: { Blood.send(Blood.state.autostart ? "autostart off" : "autostart on"); menu.close() }
        }
        Button {
            width: parent.width
            text: qsTr("Exit")
            onClicked: { Blood.send("stop"); menu.close() }
        }
    }
}
