pragma Singleton
import QtQuick

QtObject {
    readonly property var last: ({ id: 0 })
    function nextId() { return ++last.id }
}
