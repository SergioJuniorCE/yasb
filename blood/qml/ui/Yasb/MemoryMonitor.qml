import QtQuick

QtObject {
    property int updateInterval
    readonly property var data: {
        const m = Blood.state.memory
        const total = m?.total ?? 0
        const available = m?.available ?? 0
        const used = total - available
        const swap = m?.swap ?? { total: 0, used: 0 }
        return {
            virtual: { total, used, free: available, available, percent: total ? 100 * used / total : 0 },
            cached_bytes: m?.cached ?? 0,
            swap: { total: swap.total, used: swap.used, free: swap.total - swap.used,
                    percent: swap.total ? 100 * swap.used / swap.total : 0 }
        }
    }
}
