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

        function localFile(path) {
            const normalized = path.replace(/\\/g, "/").replace(/^\/\/?\?\//, "")
            const absolute = normalized.startsWith("/") ? normalized : "/" + normalized
            const escaped = absolute.split("/").map(part =>
                /^[A-Za-z]:$/.test(part) ? part : encodeURIComponent(part)).join("/")
            return "file://" + escaped + "?revision=" + modelData.id
        }

        function loadTheme() {
            if (!modelData.themeFile) return fallback
            const component = Qt.createComponent(localFile(modelData.themeFile), Component.PreferSynchronous, win)
            const custom = component.status === Component.Ready ? component.createObject(win) : null
            if (custom instanceof Theme) return custom
            console.warn("Cannot load theme", modelData.themeFile, component.errorString())
            return fallback
        }

        Theme {
            id: fallback
            colors.text: win.modelData.text
            colors.accent: win.modelData.accent
            bar.background: win.modelData.background
            bar.font.family: win.modelData.font
            bar.font.pixelSize: win.modelData.fontSize
        }

        function slots() {
            const slots = {}
            const vertical = modelData.edge === "left" || modelData.edge === "right"
            for (const item of modelData.items) {
                const kind = item.kind
                const path = kind === "Face" ? "Face.qml"
                    : vertical ? "SideMonitor.qml" : "Yasb/Widgets/" + kind + "/" + kind + ".qml"
                if (!slots[item.slot]) slots[item.slot] = []
                slots[item.slot].push({ index: item.index, color: item.color, name: kind, url: item.file ? localFile(item.file) : Qt.resolvedUrl(path) })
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
                theme: win.loadTheme()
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
                const custom = bar.centerSlot.content.children[0].item
                const label = bar.centerSlot.content.children[1].item
                if (label.face.text === "12:30" && custom.text === "#ffcc00") {
                    cpu.togglePopup()
                    Blood.send(cpu.text + " " + memory.text)
                }
            }
        }
    }
}
