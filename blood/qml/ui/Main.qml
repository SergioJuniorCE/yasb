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
        // Qt keeps the corners of screens in pixels, as Windows does
        screen: Qt.application.screens.find(s => s.virtualX === modelData.corner[0] && s.virtualY === modelData.corner[1]) ?? Qt.application.screens[0]
        x: modelData.corner[0] + Math.round(modelData.area[0])
        y: modelData.corner[1] + Math.round(modelData.area[1])
        width: Math.round(modelData.area[2])
        height: Math.round(modelData.area[3])
        color: "transparent"
        visible: sample?.visible ?? false
        signal pressed(point position)
        // As the config has them, or as they are being dragged
        property var items: modelData.items
        property bool arranging: false
        readonly property Item shownBar: bar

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
            popup.background: colors.background
            colors.text: win.modelData.text
            colors.accent: win.modelData.accent
            bar.background: win.modelData.background
            bar.font.family: win.modelData.font
            bar.font.pixelSize: win.modelData.fontSize
        }

        function slots() {
            const slots = {}
            const vertical = modelData.edge === "left" || modelData.edge === "right"
            for (const item of items) {
                const kind = item.kind
                const path = kind === "Face" ? "Face.qml"
                    : vertical && !["Clock", "Bin", "ActiveWindow", "Taskbar", "Systray", "WindowsDesktops", "Launchpad", "KomorebiWorkspaces",
                        "Network", "Bluetooth", "Notifications", "Updates", "Logitech", "QuickLaunch"].includes(kind) ? "SideMonitor.qml"
                    : "Yasb/Widgets/" + kind + "/" + kind + ".qml"
                if (!slots[item.slot]) slots[item.slot] = []
                slots[item.slot].push({ place: item.place, index: item.index, color: item.color, name: kind, url: item.file ? localFile(item.file) : Qt.resolvedUrl(path) })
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

        Loader {
            anchors.fill: parent
            active: win.arranging
            sourceComponent: Arranger {
                bar: win.shownBar
                items: win.items
                onMoved: items => win.items = items
                onDone: keep => {
                    win.arranging = false
                    if (keep) Blood.send("order " + win.modelData.id + " " + win.items.map(item => item.slot + ":" + item.place).join(","))
                    else win.items = win.modelData.items
                }
            }
        }

        Loader {
            active: Blood.state.testing
            source: "Smoke.qml"
            onLoaded: item.check(bar)
        }
    }
}
