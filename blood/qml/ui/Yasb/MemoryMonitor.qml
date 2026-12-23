import QtQuick

QtObject {
    property int updateInterval
    readonly property var data: {
        const m = Blood.state.memory
        const total = m?.total ?? 0
        const available = m?.available ?? 0
        const used = total - available
        return {
            virtual: { total, used, free: available, available, percent: total ? 100 * used / total : 0 },
            cached_bytes: m?.cached ?? NaN,
            swap: m?.swap ?? { used: NaN, free: NaN, total: NaN, percent: NaN }
        }
    }
}
