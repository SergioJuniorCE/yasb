import QtQuick

QtObject {
    id: root
    property string path: ""
    property size size: Qt.size(0, 0)
    property url source: ""
    readonly property var made: Blood.state.wallpaperMade
    onPathChanged: Qt.callLater(ask)
    onSizeChanged: Qt.callLater(ask)
    onMadeChanged: {
        const mine = Array.from(made?.items ?? []).find(item => item.path === path && item.width === size.width && item.height === size.height)
        if (mine) source = mine.file ? "file:///" + mine.file.replace(/\\/g, "/").split("/").map((part, i) => i ? encodeURIComponent(part) : part).join("/") : ""
    }
    function ask() {
        source = ""
        if (path && size.width > 0 && size.height > 0) Blood.send("wallpaper-small " + JSON.stringify({ path, width: size.width, height: size.height }))
    }
}
