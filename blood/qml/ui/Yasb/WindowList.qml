import QtQuick

QtObject {
    // Cloaked windows are on other virtual desktops, or belong to suspended Store apps
    readonly property var windows: (Blood.state.windows ?? []).filter(window => !window.cloaked)
    function inFront(hwnd) { return windows.some(window => window.hwnd === hwnd && window.active) }
    function switchTo(hwnd) { Blood.send("window-switch " + hwnd) }
    function close(hwnd) { Blood.send("window-close " + hwnd) }
    // Only a global shortcut opens the switcher with a key held, and there are none here
    function keyboardModifiers() { return 0 }
    function takeFocus(window) { window.requestActivate() }
}
