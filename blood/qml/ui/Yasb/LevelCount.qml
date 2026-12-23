pragma Singleton
import QtQuick

QtObject {
    property int last: 0
    function take() { return ++last }
}
