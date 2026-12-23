import QtQuick
// A shortcut that works in every app. An Item, to know the bar it is in, though it shows nothing.
Item {
    id: root
    property string keys: ""
    // Whose bar answers: that of the active window's screen, the cursor's or the primary one
    property string screen: "active"
    readonly property string on: Window.window?.modelData?.screen ?? ""
    signal activated()
    visible: false
    onKeysChanged: Shortcuts.update()
    onScreenChanged: Shortcuts.update()
    Component.onCompleted: Shortcuts.add(root)
    Component.onDestruction: Shortcuts.remove(root)
}
