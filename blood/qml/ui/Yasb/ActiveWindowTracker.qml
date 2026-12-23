import QtQuick

QtObject {
    property string screenName
    property bool monitorExclusive
    property string label
    property string alternateLabel
    property string noWindowLabel
    property int maxLength
    property string ellipsis
    property var rewrite
    property list<string> ignoreTitles
    property list<string> ignoreClasses
    property list<string> ignoreProcesses
    property bool alternate: false
    readonly property var win: Blood.state.foreground ?? {}
    readonly property string icon: ""
    readonly property bool hasWindow: !!win.title && !ignoreTitles.includes(win.title)
        && !ignoreClasses.includes(win.className) && !ignoreProcesses.includes(win.exe)
    readonly property string text: {
        if (!hasWindow) return noWindowLabel
        const fields = { title: win.title, class_name: win.className, hwnd: win.hwnd, "process][name": win.exe }
        const value = (alternate ? alternateLabel : label).replace(/\{win\[([^\}]+)\]\}/g,
            (match, key) => fields[key] ?? match)
        const chars = Array.from(value)
        return maxLength > 0 && chars.length > maxLength
            ? chars.slice(0, Math.max(0, maxLength - ellipsis.length)).join("") + ellipsis : value
    }
    function toggleLabel() { alternate = !alternate }
}
