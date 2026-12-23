import QtQuick

QtObject {
    property int updateInterval
    readonly property var drives: (Blood.state.drives ?? []).map(d => ({
        letter: d.letter, name: d.name, type: d.type, model: "",
        total: d.total, free: d.free, used: d.total - d.free, read: d.read, write: d.write,
        percent: d.total ? 100 * (d.total - d.free) / d.total : 0,
        temperature: -1, temperature_limit: -1, written: -1, power_on: -1, health: -1
    }))
}
