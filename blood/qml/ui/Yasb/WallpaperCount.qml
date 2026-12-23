pragma Singleton
import QtQuick

QtObject {
    property int asked: 0
    property string last: ""
    // Which scan answers one asked for now, when so many ended
    function next(ended) { return asked = Math.max(asked, ended) + 1 }
}
