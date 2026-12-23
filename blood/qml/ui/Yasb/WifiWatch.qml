pragma Singleton
import QtQuick

// Networks are looked for while any bar's popup is open.
QtObject {
    property int count: 0
    readonly property bool on: count > 0
    onOnChanged: Blood.send("wifi " + JSON.stringify({ do: "watch", on }))
}
