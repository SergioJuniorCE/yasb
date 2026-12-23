import QtQuick
import "rows.js" as Rows
import "tray.js" as Tray

// The notification icons of one bar, on the bar and in its popup, in the order they were put.
Item {
    id: root
    property string screenName: ""
    property bool showBattery: false
    property bool showVolume: false
    property bool showNetwork: false
    property var hideIcons: []
    // Upstream's other way in is a library loaded into Explorer. This one always takes the messages with a window
    property bool useHook: false

    readonly property ListModel pinnedIcons: ListModel {}
    readonly property ListModel unpinnedIcons: ListModel {}
    // A clicked icon's app may be showing its menu, which keeps the popup open
    property bool menuOpen: false

    property var lists: ({ pinned: [], unpinned: [] })
    property var places: ({})
    readonly property var icons: Array.from(Blood.state.tray ?? [])
    readonly property string screenId: {
        const screens = Array.from(Application.screens)
        return Tray.screenId(screens.find(screen => screen.name === screenName) ?? screens[0])
    }
    property bool ready: false

    Component.onCompleted: {
        ready = true
        load()
    }
    onScreenIdChanged: load()
    onIconsChanged: arrange()
    onShowBatteryChanged: publish()
    onShowVolumeChanged: publish()
    onShowNetworkChanged: publish()
    onHideIconsChanged: publish()

    function load() {
        if (!ready) return
        const all = Blood.state.trayPlaces
        places = all?.ours?.[screenId] ?? all?.theirs?.[screenId] ?? {}
        lists = { pinned: [], unpinned: [] }
        arrange()
    }
    function arrange() {
        if (!ready) return
        const now = new Map(icons.map(icon => [icon.id, icon]))
        const next = {}
        for (const side of ["pinned", "unpinned"])
            next[side] = lists[side].filter(icon => now.has(icon.id)).map(icon => now.get(icon.id))
        const known = new Set(next.pinned.concat(next.unpinned).map(icon => icon.id))
        for (const icon of icons) if (!known.has(icon.id)) Tray.place(icon, next, places)
        lists = next
        publish()
    }
    function shown(icon) {
        return !(icon.hidden || (icon.key === Tray.BATTERY && !showBattery) || (icon.key === Tray.VOLUME && !showVolume)
            || (icon.key === Tray.NETWORK && !showNetwork)
            || Array.from(hideIcons).some(name => name.toLowerCase() === icon.exe.toLowerCase()))
    }
    function publish() {
        if (!ready) return
        const row = icon => ({ iconId: icon.id, tip: icon.tip, source: icon.source })
        Rows.update(pinnedIcons, lists.pinned.filter(shown).map(row), "iconId")
        Rows.update(unpinnedIcons, lists.unpinned.filter(shown).map(row), "iconId")
    }

    function togglePinned(id) { moveIcon(id, !lists.pinned.some(icon => icon.id === id), -1) }
    // Before the shown icon at index, which counts the moved one too, or to the end
    function moveIcon(id, pinned, index) {
        const icon = lists.pinned.concat(lists.unpinned).find(icon => icon.id === id)
        if (!icon) return
        const side = pinned ? "pinned" : "unpinned"
        const before = lists[side].filter(shown)[index]
        if (before === icon) return
        const next = { pinned: lists.pinned.filter(other => other !== icon), unpinned: lists.unpinned.filter(other => other !== icon) }
        next[side].splice(before ? next[side].indexOf(before) : next[side].length, 0, icon)
        lists = next
        publish()
        save()
    }
    function save() {
        const keys = list => list.filter(shown).map(icon => icon.key)
        const all = Blood.state.trayPlaces ?? {}
        // Another bar on this screen may have saved since
        places = Tray.saved(Object.assign({}, all.ours?.[screenId], places), keys(lists.pinned), keys(lists.unpinned))
        const ours = Object.assign({}, all.ours, { [screenId]: places })
        Blood.state.trayPlaces = { ours, theirs: all.theirs ?? {} }
        Blood.send("tray-save " + JSON.stringify(ours))
    }

    function click(id, button) {
        // Only the popup waits for a menu
        if (lists.unpinned.some(icon => icon.id === id)) {
            Blood.state.trayFront = 2
            watch.seen = false
            watch.missing = 0
            watch.since = Date.now()
            menuOpen = true
            watch.restart()
        }
        Blood.send("tray-click " + id + " " + button)
    }
    function doubleClick(id) { click(id, 8) }
    function refresh() { Blood.send("tray-refresh") }

    Timer {
        id: watch
        property bool seen: false
        property real since: 0
        property real missing: 0
        interval: 100
        repeat: true
        function end() {
            stop()
            root.menuOpen = false
            Blood.send("tray-done")
        }
        // The numbers are those of yasb_tray_front
        onTriggered: {
            const now = Date.now()
            switch (Blood.state.trayFront) {
            case 1:
                seen = true
                missing = 0
                break
            case 3:
                // The app showed no menu, has not answered, or the popup has the focus again
                if (seen || now - since > 2000) end()
                break
            case 4:
                end()
                break
            case 5:
                if (!missing) missing = now
                else if (now - missing >= (seen ? 200 : 1000)) end()
                break
            }
        }
    }
}
