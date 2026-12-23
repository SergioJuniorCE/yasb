import QtQuick

// The workspaces Komorebi has on one bar's monitor, in its order.
QtObject {
    id: root
    property string screenName: ""
    property var appIcons: ({})
    // An event holds the state; what komorebic prints is the state itself
    readonly property var state: Blood.state.komorebi?.state ?? Blood.state.komorebi ?? null
    readonly property var monitors: state?.monitors?.elements ?? []
    readonly property bool connected: !!state?.monitors?.elements
    readonly property int monitorIndex: monitors.findIndex(monitor => String(monitor.id) === Blood.state.monitorHandles?.[screenName])
    readonly property bool floatOverride: !!state?.float_override
    readonly property bool paused: !!state?.is_paused

    // Kept while nothing here changed, as any window's title brings a new list of windows
    readonly property var last: ({ text: "", rows: [] })
    readonly property var workspaces: {
        const rows = monitorIndex < 0 ? [] : list(monitors[monitorIndex])
        const text = JSON.stringify(rows)
        if (text !== last.text) {
            last.text = text
            last.rows = rows
        }
        return last.rows
    }
    signal dataChanged()
    onWorkspacesChanged: dataChanged()
    onConnectedChanged: dataChanged()
    onPausedChanged: dataChanged()

    function windows(workspace) {
        const rows = []
        const seen = new Set()
        const add = (window, floating) => {
            if (!window?.hwnd || seen.has(window.hwnd)) return
            seen.add(window.hwnd)
            rows.push({ window, floating })
        }
        for (const container of Array.from(workspace.containers?.elements ?? []).concat([workspace.monocle_container]))
            for (const window of container?.windows?.elements ?? []) add(window, false)
        add(workspace.maximized_window, false)
        const floating = workspace.floating_windows
        for (const window of floating?.elements ?? floating ?? []) add(window, true)
        return rows
    }
    function icons(open, active) {
        if (!(active ? appIcons.enabledActive : appIcons.enabledPopulated)) return []
        const known = {}
        for (const row of Blood.state.windows ?? []) known[row.hwnd] = row
        const seen = new Set()
        const rows = []
        for (const { window, floating } of open) {
            const row = known[window.hwnd]
            if (!row?.icon || (floating && appIcons.hideFloating) || (appIcons.hideDuplicates && seen.has(row.pid))) continue
            seen.add(row.pid)
            rows.push({ hwnd: window.hwnd, title: window.title || window.exe || "", source: row.icon })
            if (appIcons.maxIcons > 0 && rows.length >= appIcons.maxIcons) break
        }
        return rows
    }
    function list(monitor) {
        const shown = monitor.workspaces?.focused ?? -1
        return Array.from(monitor.workspaces?.elements ?? []).map((workspace, index) => {
            const open = windows(workspace)
            const active = index === shown
            const layout = workspace.layout ?? {}
            return { index, name: workspace.name || "", active, focused: active && state.monitors.focused === monitorIndex,
                populated: open.length > 0, windowCount: open.length,
                layout: typeof layout.Default === "string" ? layout.Default : Object.keys(layout)[0] ?? "",
                layer: workspace.layer || "", tile: workspace.tile ?? true, monocle: !!workspace.monocle_container,
                maximized: !!workspace.maximized_window, icons: icons(open, active) }
        })
    }
    function activateWorkspace(index) {
        if (monitorIndex >= 0 && index >= 0 && index < workspaces.length) Blood.send("komorebi-focus " + monitorIndex + " " + index)
    }
    // Scrolling up goes to the previous workspace. Both ways wrap around
    function switchWorkspace(delta) {
        const at = workspaces.findIndex(workspace => workspace.active)
        if (delta && at >= 0) activateWorkspace((at + (delta > 0 ? workspaces.length - 1 : 1)) % workspaces.length)
    }
}
