import QtQuick
import QtQuick.Shapes

// Gives back a window's graphics each time it hides, as YASB 3 does.
QtObject {
    id: graphics
    property Window window
    property bool released: false

    function release() { if (window && !window.visible) released = Blood.releaseGraphics(window) }
    // Qt may not draw a curve again after that until its renderer changes
    function redraw(item) {
        for (const child of item?.children ?? []) {
            if (child instanceof Shape && child.preferredRendererType === Shape.CurveRenderer) {
                child.preferredRendererType = Shape.GeometryRenderer
                child.preferredRendererType = Shape.CurveRenderer
            }
            redraw(child)
        }
    }
    readonly property Connections watcher: Connections {
        target: graphics.window
        function onVisibleChanged() {
            // Not inside the frame that hid it
            if (!graphics.window.visible) Qt.callLater(graphics.release)
            else if (graphics.released) {
                graphics.released = false
                graphics.redraw(graphics.window.contentItem)
            }
        }
    }
}
