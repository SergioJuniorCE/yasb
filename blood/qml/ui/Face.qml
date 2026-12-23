import QtQuick
import QtQuick.Controls
import Yasb.Bar

// WidgetSlot supplies bar and its Loader owns the model entry.
Item {
    id: root
    required property BarBase bar
    readonly property var entry: parent?.modelData
    readonly property var face: entry ? Window.window?.sample?.values[entry.index] : null
    readonly property color ink: entry?.color ?? bar.theme.colors.text
    visible: face?.shown ?? false
    implicitWidth: visible ? row.implicitWidth : 0
    implicitHeight: visible ? row.implicitHeight : 0

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.face?.icon ?? ""
            visible: text.length > 0
            font: root.bar.theme.bar.iconFont
            color: root.ink
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: root.face?.text ?? ""
            visible: !root.bar.vertical || !root.face?.icon
            color: root.ink
        }
    }
    MouseArea {
        anchors.fill: parent
        onClicked: Blood.send("click " + root.Window.window.modelData.id + " " + root.entry.index)
    }
}
