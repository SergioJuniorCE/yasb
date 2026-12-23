import QtQuick

QtObject {
    readonly property var apps: LaunchpadStore.apps
    readonly property LaunchpadLayout layout: LaunchpadStore.layout
    readonly property bool loading: LaunchpadStore.loading
    // Icons are files that are there before the apps are
    readonly property int iconRevision: 0
    readonly property var names: ["launch", "run_as_admin", "open_file_location", "uninstall"]

    function launch(id) { Blood.send("start-run 0 " + id) }
    function actions(id) {
        const app = apps.find(app => app.id === id)
        return app?.kind === "desktop" && /:\\.*\.exe$/i.test(app.target) ? names.slice(1) : ["uninstall"]
    }
    function run(id, action) { if (actions(id).includes(action)) Blood.send("start-run " + names.indexOf(action) + " " + id) }
    function takeFocus(window) { window?.requestActivate() }
}
