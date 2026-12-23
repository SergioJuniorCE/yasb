import QtQuick

QtObject {
    id: root
    property int gpuIndex: 0
    property int updateInterval: 2000
    readonly property var none: ({ index: 0, name: "", utilization: 0, mem_total: 0, mem_used: 0, mem_free: 0,
        mem_shared_total: 0, mem_shared_used: 0, temp: 0, fan_speed: 0, power_draw: 0 })
    readonly property bool available: !!Blood.state.gpus?.[gpuIndex]
    property var data: none
    function sample() { if (available) data = Blood.state.gpus[gpuIndex] }
    onAvailableChanged: sample()
    onGpuIndexChanged: sample()
    // Blood samples every two seconds. A longer interval shows fewer of them.
    readonly property Timer timer: Timer {
        interval: Math.max(2000, Math.min(60000, root.updateInterval))
        repeat: true
        running: root.available
        onTriggered: root.sample()
    }
}
