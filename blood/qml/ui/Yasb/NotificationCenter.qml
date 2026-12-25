import QtQuick

QtObject {
    readonly property var now: Blood.state.notifications ?? {}
    readonly property var icons: Blood.state.notificationIcons ?? {}
    // Windows' own count, which can include some that can't be read
    readonly property int count: now.count ?? 0
    readonly property bool allowed: now.allowed ?? true
    readonly property var notifications: Array.from(now.items ?? []).map(item => ({
        id: item.id, appId: item.appId, appName: item.appName, title: item.title, body: item.body, attribution: item.attribution,
        time: sent(item.stamp) || item.created, icon: icons[item.appId] ?? "",
        logo: url(item.logo), logoCircle: item.logoCircle, hero: url(item.hero), image: url(item.image) }))
    readonly property DoNotDisturb quiet: DoNotDisturb {}
    readonly property bool doNotDisturbAvailable: quiet.available
    readonly property bool doNotDisturb: quiet.active

    // The time a notification gives itself. Without a zone it is UTC. Most give none, and Qt takes milliseconds to find that
    // no text is no date, as it asks Windows for every time zone
    function sent(stamp) {
        if (!stamp) return 0
        return Date.parse(/T.*(Z|[+-]\d\d:?\d\d)$/i.test(stamp) || !stamp.includes("T") ? stamp : stamp + "Z") || 0
    }
    function url(path) { return path ? "file:///" + path.replace(/\\/g, "/").split("/").map((part, i) => i ? encodeURIComponent(part) : part).join("/") : "" }

    function refresh() { Blood.send("notifications refresh") }
    function clearAll() { Blood.send("notifications clear") }
    function clearApp(id) { Blood.send("notifications-clear " + id) }
    function dismiss(id) { Blood.send("notification-dismiss " + id) }
    function activate(id) { Blood.send("notification-open " + id) }
    function setDoNotDisturb(on) { quiet.setStatus(on ? "priority" : "disabled") }
    function openNotificationCenter() { Blood.send("notifications center") }
}
