pragma Singleton
import QtQuick
import "keys.js" as Keys

// Every Hotkey the widgets declare. Blood registers them and says which was pressed.
QtObject {
    id: root
    property var hotkeys: []
    // What was sent last: an entry for each combination
    property var list: []
    readonly property var pressed: Blood.state.shortcut ?? null

    function add(hotkey) { hotkeys = hotkeys.concat([hotkey]); settle.start() }
    function remove(hotkey) { hotkeys = hotkeys.filter(other => other !== hotkey); settle.start() }
    function update() { settle.start() }
    function entries() {
        const rows = []
        for (const hotkey of hotkeys) {
            if (!hotkey.keys) continue
            const keys = Keys.parse(hotkey.keys)
            if (!keys) console.warn("Not a key combination:", hotkey.keys)
            else if (!rows.some(row => row.key === keys.key && row.modifiers === keys.modifiers))
                rows.push({ keys: hotkey.keys, modifiers: keys.modifiers, key: keys.key, place: Math.max(0, ["active", "cursor", "primary"].indexOf(hotkey.screen)) })
        }
        return rows
    }
    function matching(entry, monitor) {
        const same = hotkeys.filter(hotkey => {
            const keys = Keys.parse(hotkey.keys)
            return keys && keys.key === entry.key && keys.modifiers === entry.modifiers
        })
        const here = same.filter(hotkey => Blood.state.monitorHandles?.[hotkey.on] === monitor)
        // One bar answers even when none is on that screen
        return here.length ? here : same.slice(0, 1)
    }
    onPressedChanged: {
        const entry = list[pressed?.place]
        if (entry) for (const hotkey of matching(entry, pressed.monitor)) hotkey.activated()
    }
    // Widgets come and go together on a reload
    readonly property Timer settle: Timer {
        interval: 50
        onTriggered: {
            const rows = root.entries()
            if (JSON.stringify(rows) === JSON.stringify(root.list)) return
            root.list = rows
            Blood.send("shortcuts " + JSON.stringify(rows))
        }
    }
}
