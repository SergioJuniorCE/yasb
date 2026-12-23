import QtQuick
// The CPU widget defaults to no global shortcut.
QtObject {
    property string keys
    signal activated()
    onKeysChanged: if (keys) console.warn("Global shortcuts are unavailable in the Qt preview")
}
