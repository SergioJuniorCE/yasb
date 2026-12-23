pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Yasb
import Yasb.Bar
import Yasb.Themes

Instantiator {
    model: Blood.state.bars
    delegate: Window {
        id: win
        required property var modelData
        readonly property var sample: Blood.state.live[modelData.id]
        title: "YasbBar " + modelData.id
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
            | Qt.NoDropShadowWindowHint | (modelData.topmost ? Qt.WindowStaysOnTopHint : 0)
        width: bar.vertical ? modelData.thickness : Screen.width
        height: bar.vertical ? Screen.height : modelData.thickness
        color: "transparent"
        visible: sample?.visible ?? false
        signal pressed(point position)

        function slots() {
            const slots = {}
            for (const item of modelData.items) {
                const kind = item.kind
                const path = kind === "Face" ? "Face.qml" : "Yasb/Widgets/" + kind + "/" + kind + ".qml"
                if (!slots[item.slot]) slots[item.slot] = []
                slots[item.slot].push({ index: item.index, color: item.color, name: kind, url: Qt.resolvedUrl(path) })
            }
            return slots
        }

        Bar {
            id: bar
            anchors.fill: parent
            padding: win.modelData.padding
            spacing: win.modelData.spacing
            radius: win.modelData.radius
            context: BarContext {
                name: win.modelData.name
                screenName: win.modelData.screen
                edge: win.modelData.edge
                widgets: win.slots()
                theme: Theme {
                    colors.text: win.modelData.text
                    colors.accent: win.modelData.accent
                    bar.background: win.modelData.background
                    bar.font.family: win.modelData.font
                    bar.font.pixelSize: win.modelData.fontSize
                }
            }
            onContentImplicitLengthChanged: {
                if (win.modelData.autoSize)
                    Blood.send("length " + win.modelData.id + " " + Math.ceil(contentImplicitLength + 2 * padding))
            }
            TapHandler {
                acceptedButtons: Qt.AllButtons
                onPressedChanged: if (pressed) win.pressed(point.position)
            }
        }

        Timer {
            running: Blood.state.testing
            interval: 250
            onTriggered: {
                const cpu = bar.leftSlot.content.children[0].item
                const memory = bar.rightSlot.content.children[0].item
                Blood.send(cpu.text + " " + memory.text)
            }
        }
    }
}
