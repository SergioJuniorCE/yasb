pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Lies over a bar while its widgets are dragged into another order.
Item {
    id: arranger
    required property Item bar
    required property var items
    signal moved(var items)
    signal done(bool keep)

    // What is dragged: its place in the config, or -1
    property int held: -1
    property var target: null
    readonly property bool vertical: bar.vertical

    // Every widget that shows: {place, name, slot, from, to} along the bar
    function shown() {
        const out = []
        for (const slot of bar.slots) {
            for (const child of slot.content.children) {
                if (!child.modelData || !child.visible) continue
                const at = child.mapToItem(arranger, 0, 0)
                const from = vertical ? at.y : at.x
                const length = vertical ? child.height : child.width
                if (length > 0) out.push({ place: child.modelData.place, name: child.modelData.name, slot: slot.name, from, to: from + length })
            }
        }
        return out
    }
    // The nearest place to drop it: {slot, before, at}, where `before` is a widget's place, or -1 for the slot's end
    function nearest(along) {
        const widgets = shown()
        const gaps = []
        for (const slot of bar.slots) {
            const others = widgets.filter(widget => widget.slot === slot.name && widget.place !== held)
            const half = bar.spacing / 2
            for (const widget of others) gaps.push({ slot: slot.name, before: widget.place, at: widget.from - half })
            if (others.length) gaps.push({ slot: slot.name, before: -1, at: others[others.length - 1].to + half })
            else {
                const at = slot.mapToItem(arranger, 0, 0)
                const from = vertical ? at.y : at.x, length = vertical ? slot.height : slot.width
                gaps.push({ slot: slot.name, before: -1, at: from + length * ({ left: 0, top: 0, center: 0.5 }[slot.alignment] ?? 1) })
            }
        }
        return gaps.reduce((best, gap) => Math.abs(gap.at - along) < Math.abs(best.at - along) ? gap : best)
    }
    function place(which, to) {
        const mine = items.find(item => item.place === which)
        if (!mine || !to) return
        const rest = items.filter(item => item !== mine)
        const put = Object.assign({}, mine, { slot: to.slot })
        const index = to.before < 0 ? -1 : rest.findIndex(item => item.place === to.before)
        if (index < 0) rest.push(put)
        else rest.splice(index, 0, put)
        moved(rest)
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border { width: 2; color: arranger.bar.theme.colors.accent }
    }
    // Where it would go
    Rectangle {
        visible: arranger.held >= 0 && !!arranger.target
        readonly property real at: arranger.target?.at ?? 0
        x: arranger.vertical ? 4 : Math.max(0, Math.min(parent.width - 3, at - 1))
        y: arranger.vertical ? Math.max(0, Math.min(parent.height - 3, at - 1)) : 4
        width: arranger.vertical ? parent.width - 8 : 3
        height: arranger.vertical ? 3 : parent.height - 8
        radius: 1.5
        color: arranger.bar.theme.colors.accent
    }
    Rectangle {
        id: ghost
        property string name: ""
        visible: arranger.held >= 0
        x: Math.max(0, Math.min(parent.width - width, area.mouseX - width / 2))
        y: Math.max(0, Math.min(parent.height - height, area.mouseY - height / 2))
        width: Math.min(parent.width, label.implicitWidth + 16)
        height: 24
        radius: 6
        opacity: 0.9
        color: arranger.bar.theme.colors.accent
        Label {
            id: label
            anchors.centerIn: parent
            text: ghost.name
            color: arranger.bar.theme.dark ? "black" : "white"
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        cursorShape: arranger.held >= 0 ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        function along(mouse) { return arranger.vertical ? mouse.y : mouse.x }
        onPressed: mouse => {
            if (mouse.button !== Qt.LeftButton) return
            const at = along(mouse), found = arranger.shown().find(widget => at >= widget.from && at <= widget.to)
            if (!found) return
            ghost.name = found.name
            arranger.held = found.place
            arranger.target = null
        }
        onPositionChanged: mouse => { if (arranger.held >= 0) arranger.target = arranger.nearest(along(mouse)) }
        onReleased: {
            const held = arranger.held, target = arranger.target
            arranger.held = -1
            arranger.target = null
            if (held >= 0) arranger.place(held, target)
        }
        onCanceled: { arranger.held = -1; arranger.target = null }
        // Also keeps the bar's menu closed
        ContextMenu.onRequested: {}
    }
    Window {
        id: hint
        readonly property point corner: arranger.mapToGlobal(0, 0)
        title: "Reorder Widgets"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        transientParent: null
        visible: true
        color: arranger.bar.theme.popup.background
        width: row.implicitWidth + 24
        height: row.implicitHeight + 16
        x: arranger.bar.edge === "left" ? corner.x + arranger.width + 8 : arranger.bar.edge === "right" ? corner.x - width - 8
            : corner.x + (arranger.width - width) / 2
        y: arranger.bar.edge === "top" ? corner.y + arranger.height + 8 : arranger.bar.edge === "bottom" ? corner.y - height - 8
            : corner.y + (arranger.height - height) / 2
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Drag the widgets where you want them")
                color: arranger.bar.theme.colors.text
            }
            Button { text: qsTr("Done"); onClicked: arranger.done(true) }
            Button { text: qsTr("Cancel"); onClicked: arranger.done(false) }
        }
    }
}
