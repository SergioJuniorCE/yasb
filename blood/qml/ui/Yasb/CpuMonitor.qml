import QtQuick

QtObject {
    property int updateInterval
    readonly property var data: {
        const sample = Blood.state.cpu
        return {
            percent: { total: sample?.percent.total ?? 0, core: [] },
            cores: { total: sample?.cores.total ?? 0, physical: sample?.cores.physical ?? "—" },
            freq: { current: sample?.current ?? NaN, max: sample?.maximum ?? NaN }
        }
    }
}
