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
    readonly property bool hasWindow: !!win.title && !!win.title.trim()
        && (!monitorExclusive || !screenName || screenName === win.monitor)
        && !["FolderView", "Program Manager", "Search", "Start", "python3", "pythonw3"].includes(win.title.trim())
        && !["WorkerW", "TopLevelWindowForOverflowXamlIsland", "Shell_TrayWnd",
             "Shell_SecondaryTrayWnd", "Windows.UI.Core.CoreWindow"].includes(win.className)
        && !["SearchHost.exe", "komorebi.exe", "yasb.exe", "BloodSB.exe", "Flow.Launcher.exe"].includes(win.exe)
        && !ignoreTitles.includes(win.title.trim()) && !ignoreClasses.includes(win.className)
        && !ignoreProcesses.includes(win.exe)

    function applyRules(value) {
        for (const rule of rewrite ?? []) {
            if (!rule?.pattern || !rule.replacement) continue
            let regex
            try { regex = new RegExp(rule.pattern, "g") }
            catch (e) { continue }
            if (!regex.test(value)) continue
            regex.lastIndex = 0
            // Accept numbered Python capture references in QML settings.
            const replacement = rule.replacement.replace(/\\(\d+)/g, (_, n) => "$" + n)
            value = value.replace(regex, replacement)
            switch (rule.case) {
            case "lower": return value.toLowerCase()
            case "upper": return value.toUpperCase()
            case "capitalize": return value.charAt(0).toUpperCase() + value.slice(1).toLowerCase()
            case "title": return value.toLowerCase().replace(/\b\w/g, ch => ch.toUpperCase())
            }
        }
        return value
    }

    readonly property var window: {
        if (!hasWindow) return {}
        const title = Array.from(applyRules(win.title))
        const exe = win.exe ?? ""
        return {
            title: maxLength > 0 && title.length > maxLength ? title.slice(0, maxLength).join("") + ellipsis : title.join(""),
            class_name: win.className, hwnd: win.hwnd, monitor: win.monitor,
            process: { name: applyRules(exe), pid: win.pid, path: win.path },
            app_name: applyRules(exe.replace(/\.exe$/i, ""))
        }
    }
    readonly property string text: {
        if (!window?.process) return noWindowLabel
        const fields = {
            title: window.title, class_name: window.class_name, hwnd: window.hwnd, app_name: window.app_name,
            "monitor_info][device": window.monitor, "process][name": window.process.name,
            "process][path": window.process.path, "process][pid": window.process.pid
        }
        return (alternate ? alternateLabel : label).replace(/\{win\[([^}]+)\]\}/g,
            (match, key) => Object.prototype.hasOwnProperty.call(fields, key) ? fields[key] ?? match : match)
    }
    function toggleLabel() { alternate = !alternate }
}
