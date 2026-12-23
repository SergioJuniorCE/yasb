import QtQuick
import Yasb.Bar

// A vertical slot stretches its contents to the bar width. Keep the actual widget
// at its implicit width so its icon and popup anchor stay centered.
Item {
    id: root
    required property BarBase bar
    implicitHeight: monitor.implicitHeight
    implicitWidth: monitor.implicitWidth
    Loader {
        id: monitor
        anchors.centerIn: parent
        Component.onCompleted: {
            const kind = root.parent.modelData.name
            setSource("Yasb/Widgets/" + kind + "/" + kind + ".qml", { bar: root.bar })
        }
        onLoaded: {
            if ("label" in item.settings) item.settings.label = ""
            if ("alternateLabel" in item.settings) item.settings.alternateLabel = ""
        }
    }
}
