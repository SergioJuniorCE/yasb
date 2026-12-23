import QtQuick
import QtWebSockets

QtObject {
    id: root
    property string serverUri: "ws://localhost:6123"
    property string screenName
    property bool monitorExclusive: true
    property var appIcons: ({})
    property var monitors: []
    readonly property bool connected: socket.status === WebSocket.Open
    readonly property var workspaces: connected ? list(monitors) : []

    readonly property WebSocket socket: WebSocket {
        // GlazeWM listens on IPv4 only, and Windows is slow to refuse ::1
        url: root.serverUri.replace("//localhost", "//127.0.0.1")
        active: true
        onStatusChanged: status => {
            if (status === WebSocket.Open) {
                sendTextMessage("sub -e workspace_activated workspace_deactivated workspace_updated focus_changed focused_container_moved "
                    + "window_managed window_unmanaged monitor_added monitor_removed monitor_updated user_config_changed")
                sendTextMessage("query monitors")
            } else if (status === WebSocket.Closed || status === WebSocket.Error) {
                root.monitors = []
                root.retry.start()
            }
        }
        onTextMessageReceived: message => {
            const answer = Web.json(message)
            if (answer?.messageType === "event_subscription") root.settle.start()
            else if (answer?.messageType === "client_response" && answer.success !== false
                     && answer.clientMessage === "query monitors" && Array.isArray(answer.data?.monitors))
                root.monitors = answer.data.monitors
        }
    }
    readonly property Timer retry: Timer {
        interval: 4000
        onTriggered: { root.socket.active = false; root.socket.active = true }
    }
    // One change sends several events
    readonly property Timer settle: Timer {
        interval: 16
        onTriggered: if (root.connected) root.socket.sendTextMessage("query monitors")
    }

    function windows(parent) {
        const rows = []
        for (const child of parent.children ?? []) {
            if (child.type === "window") rows.push(child)
            else if (child.type === "split") rows.push(...windows(child))
        }
        return rows
    }
    function icons(open, status) {
        const on = status.startsWith("focused_") ? appIcons.enabledFocused ?? appIcons.enabledActive
            : status.startsWith("active_") ? appIcons.enabledActive : appIcons.enabledPopulated
        if (!on) return []
        const known = {}
        for (const row of Blood.state.windows ?? []) known[row.hwnd] = row
        const seen = new Set()
        const rows = []
        for (const window of open) {
            const row = known[window.handle]
            if (!row?.icon || (appIcons.hideFloating && window.state?.type === "floating")
                || (appIcons.hideDuplicates && seen.has(row.pid))) continue
            seen.add(row.pid)
            rows.push({ hwnd: window.handle, title: window.title || window.processName || "", source: row.icon })
            if (appIcons.maxIcons > 0 && rows.length >= appIcons.maxIcons) break
        }
        return rows
    }
    function list(monitors) {
        const handle = (Blood.state.monitorHandles ?? {})[screenName]
        const rows = []
        for (const monitor of monitors) {
            if (monitorExclusive && String(monitor.handle) !== handle) continue
            for (const workspace of monitor.children ?? []) {
                if (workspace.type !== "workspace") continue
                const open = windows(workspace)
                const status = (workspace.hasFocus ? "focused_" : monitorExclusive && workspace.isDisplayed ? "active_" : "")
                    + (open.length ? "populated" : "empty")
                rows.push({ name: workspace.name ?? "", displayName: workspace.displayName ?? "", focused: !!workspace.hasFocus,
                    displayed: !!workspace.isDisplayed, windowCount: open.length, status, icons: icons(open, status) })
            }
        }
        return rows.sort((a, b) => order(a.name, b.name))
    }
    // "2" comes before "10"
    function order(a, b) {
        const x = a.toLowerCase().split(/(\d+)/), y = b.toLowerCase().split(/(\d+)/)
        for (let i = 0; i < Math.min(x.length, y.length); ++i) {
            if (x[i] === y[i]) continue
            return i % 2 ? Number(x[i]) - Number(y[i]) : x[i] < y[i] ? -1 : 1
        }
        return x.length - y.length
    }
    function activateWorkspace(name) { if (connected) socket.sendTextMessage("command focus --workspace " + name) }
    function switchWorkspace(direction) {
        if (connected && direction)
            socket.sendTextMessage("command focus --" + (direction > 0 ? "prev" : "next") + "-active-workspace" + (monitorExclusive ? "-on-monitor" : ""))
    }
}
