pragma Singleton
import QtQuick
QtObject {
    property int count: 0
    function next() { return ++count }
}
