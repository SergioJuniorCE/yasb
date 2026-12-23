import QtQuick

QtObject {
    readonly property var sample: Blood.state.user ?? ({})
    readonly property string name: sample.name ?? ""
    readonly property string email: sample.email ?? ""
    readonly property string accountType: sample.administrator ? "Administrator" : "Standard User"
    readonly property string picture: {
        const path = (sample.picture ?? "").replace(/\\/g, "/")
        return path ? "file:///" + path.split("/").map((part, i) => i ? encodeURIComponent(part) : part).join("/") : ""
    }
}
