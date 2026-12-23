import QtQuick
// Every widget here defaults to no global shortcut.
QtObject {
    property string keys
    property string screen
    signal activated()
    onKeysChanged: if (keys) console.warn("Global shortcuts are unavailable in the Qt preview")
}
