import QtQuick

QtObject {
    id: root
    // None for Pictures
    property var folders: []
    property string transition: ""
    property int transitionDuration: 800
    readonly property var now: Blood.state.wallpapers ?? {}
    property var images: []
    readonly property bool scanning: scans < asked
    // Those asked for by any widget, as they end in turn
    property int asked: 0
    readonly property int scans: now.scans ?? 0
    readonly property int sets: now.sets ?? 0
    readonly property var current: now.current ?? {}
    property bool random: false
    property string setting: ""
    signal wallpaperSet(string path)

    onScansChanged: {
        if (!asked || scans < asked) return
        asked = 0
        const paths = Array.from(Blood.state.wallpaperImages ?? [])
        if (paths.length !== images.length || paths.some((path, i) => path !== images[i].path))
            images = paths.map(path => ({ path, name: path.replace(/^.*[\\/]/, "").replace(/\.[^.]*$/, "") }))
        if (random) {
            random = false
            pick()
        }
    }
    onSetsChanged: {
        const mine = setting !== "" && now.path === setting
        setting = ""
        if (mine) wallpaperSet(now.path)
    }

    function refresh() {
        asked = WallpaperCount.next(scans)
        Blood.send("wallpapers-scan " + Array.from(folders).join("\n"))
    }
    function currentIndex(screenName) {
        const path = current[Blood.state.monitorHandles?.[screenName]]?.toLowerCase()
        return path ? images.findIndex(image => image.path.toLowerCase() === path) : -1
    }
    function screenCount() { return now.screens ?? 0 }
    function set(path, screen) {
        // Not while a transition still plays
        if (now.playing) return false
        setting = path
        return Blood.send("wallpaper-set " + JSON.stringify({ path, screen, transition, duration: transitionDuration }))
    }
    function setWallpaper(path) { return set(path, -1) }
    function setWallpaperOn(path, screen) { return set(path, screen) }
    function setRandomWallpaper() {
        random = true
        refresh()
    }
    function pick() {
        const others = images.filter(image => image.path !== WallpaperCount.last)
        const all = others.length ? others : images
        if (!all.length) return
        const path = all[Math.floor(Math.random() * all.length)].path
        if (setWallpaper(path)) WallpaperCount.last = path
    }
}
