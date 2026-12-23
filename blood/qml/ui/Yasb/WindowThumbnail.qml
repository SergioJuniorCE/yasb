import QtQuick

// A live picture of another window. Windows draws it over the scene and knows nothing of QML, so where this item is,
// its opacity and what its parents clip are looked at in each frame.
Item {
    id: root
    property var hwnd: 0
    readonly property int pictureId: Thumbnails.nextId()
    readonly property var size: Blood.state.thumbnails?.[pictureId] ?? [0, 0]
    readonly property real sourceWidth: size[0]
    readonly property real sourceHeight: size[1]
    property string sent: ""

    function look() {
        const into = Blood.windowId(Window.window)
        if (into === "0" || !hwnd) return
        const own = mapToItem(null, 0, 0, width, height)
        let [left, top, right, bottom] = [own.x, own.y, own.x + own.width, own.y + own.height]
        let shown = visible ? 1 : 0
        for (let item = root; item; item = item.parent) {
            shown *= item.opacity
            if (item === root || !item.clip) continue
            const clip = item.mapToItem(null, 0, 0, item.width, item.height)
            left = Math.max(left, clip.x)
            top = Math.max(top, clip.y)
            right = Math.min(right, clip.x + clip.width)
            bottom = Math.min(bottom, clip.y + clip.height)
        }
        if (right <= left || bottom <= top) { right = left; bottom = top; shown = 0 }
        const scale = Window.window.devicePixelRatio ?? Screen.devicePixelRatio
        const part = (at, start, length) => length > 0 ? Math.round((at - start) / length * 10000) : 0
        const message = ["thumbnail", pictureId, into, hwnd]
            .concat([left, top, right, bottom].map(at => Math.round(at * scale)))
            .concat([part(left, own.x, own.width), part(top, own.y, own.height), part(right, own.x, own.width), part(bottom, own.y, own.height)])
            .concat(Math.round(shown * 255)).join(" ")
        // Tried again in the next frame when the queue is full
        if (message !== sent && Blood.send(message)) sent = message
    }

    onVisibleChanged: look()
    Connections {
        target: root.Window.window
        function onAfterAnimating() { root.look() }
    }
    Component.onDestruction: if (sent) Blood.send("thumbnail-off " + pictureId)
}
