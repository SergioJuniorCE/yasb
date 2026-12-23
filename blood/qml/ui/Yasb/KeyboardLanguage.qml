import QtQuick

QtObject {
    property int updateInterval
    readonly property bool capsLock: !!Blood.state.capsLock
    readonly property var layouts: (Blood.state.layouts ?? []).map(k => ({
        id: k.id, name: k.name, code: k.code.toUpperCase(), current: k.current,
        layout: k.native + " · " + k.tag
    }))
    readonly property var language: {
        const k = Blood.state.layouts?.find(k => k.current)
        return k ? { language_code: k.code, country_code: k.country, full_name: k.name,
            native_lang_name: k.native, layout_name: k.tag } : {}
    }
    function rememberWindow() { Blood.send("keyboard-remember") }
    function refresh() { Blood.send("keyboard-refresh") }
    function activate(id) { Blood.send("keyboard " + id) }
}
