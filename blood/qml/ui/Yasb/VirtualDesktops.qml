import QtQuick

// Windows' virtual desktops, and what can be done with them.
QtObject {
    readonly property var desktops: Blood.state.desktops ?? []
    readonly property var now: Blood.state.desktopState ?? {}
    // 0 while Explorer isn't answering
    readonly property int current: now.current ?? 0
    readonly property bool wallpaperSupported: now.wallpaper ?? false
    // The window in front when readForeground() last ran
    property var front: ({})
    readonly property bool hasWindow: (front.window ?? "0") !== "0"
    readonly property bool windowPinned: front.windowPinned ?? false
    readonly property bool appPinned: front.appPinned ?? false

    function run(what, more) { Blood.send("desktop " + JSON.stringify(Object.assign({ do: what }, more))) }
    function readForeground() { front = now }
    function switchTo(number) {
        if (desktops.some(desktop => desktop.number === number)) run("switch", { number })
        else console.warn("There is no desktop " + number)
    }
    function step(offset) {
        const count = desktops.length
        if (count && current) switchTo((current - 1 + offset + count) % count + 1)
    }
    function create() { run("create") }
    function remove(number) { run("remove", { number: number || current }) }
    function rename(number, name) { run("rename", { number, text: name.trim() }) }
    function moveWindowTo(number) { if (hasWindow) run("move", { number, window: front.window }) }
    function moveFrontWindowTo(number) { if ((now.window ?? "0") !== "0") run("move", { number, window: now.window }) }
    function toggleWindowPin() { if (hasWindow) run("pin-window", { window: front.window }) }
    function toggleAppPin() { if (hasWindow) run("pin-app", { window: front.window }) }
    function localPath(url) {
        const path = decodeURIComponent(String(url).replace(/^file:/, ""))
        // Three slashes before a drive, two before a server
        return path.replace(/^\/\/\/(?=[A-Za-z]:)/, "").replace(/\//g, "\\")
    }
    function setWallpaper(number, image) { run("wallpaper", { number, text: localPath(image) }) }
    function setWallpaperAll(image) { run("wallpapers", { text: localPath(image) }) }
}
