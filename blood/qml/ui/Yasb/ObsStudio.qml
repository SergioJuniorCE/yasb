import QtQuick
import QtWebSockets
import "sha256.js" as Sha

// OBS Studio through obs-websocket 5. Durations are in milliseconds.
QtObject {
    id: root
    property string host: "localhost"
    property int port: 4455
    property string password: ""

    property bool connected: false
    property string error: ""
    property var recording: idle().recording
    property var streaming: idle().streaming
    property bool virtualCam: false
    property bool studioMode: false
    property string scene: ""
    // An answer to OBS's challenge is out. OBS hangs up when it is wrong
    property bool answered: false

    function idle() {
        return { recording: { active: false, paused: false, duration: 0 },
            streaming: { active: false, reconnecting: false, duration: 0, congestion: 0, skippedFrames: 0, totalFrames: 0 } }
    }
    function request(kind, data) {
        if (!connected) return
        socket.sendTextMessage(JSON.stringify({ op: 6, d: Object.assign({ requestType: kind, requestId: kind }, data ? { requestData: data } : {}) }))
    }
    function receive(text) {
        const message = Web.json(text)
        const data = message?.d ?? {}
        switch (message?.op) {
        case 0:
            // Events about the scene, the outputs and studio mode
            const identify = { rpcVersion: 1, eventSubscriptions: (1 << 2) | (1 << 6) | (1 << 10) }
            if (data.authentication) {
                identify.authentication = Sha.authentication(password, data.authentication.salt ?? "", data.authentication.challenge ?? "")
                answered = true
            }
            socket.sendTextMessage(JSON.stringify({ op: 1, d: identify }))
            break
        case 2:
            answered = false
            error = ""
            connected = true
            for (const kind of ["GetRecordStatus", "GetStreamStatus", "GetVirtualCamStatus", "GetStudioModeEnabled", "GetCurrentProgramScene"]) request(kind)
            break
        case 5:
            apply(data.eventType, data.eventData ?? {})
            break
        case 7:
            apply(data.requestType, data.responseData ?? {})
            break
        }
    }
    function apply(kind, data) {
        switch (kind) {
        case "RecordStateChanged":
            recording = Object.assign({}, recording, { active: !!data.outputActive, paused: data.outputState === "OBS_WEBSOCKET_OUTPUT_PAUSED" })
            // Its time starts and stops with it
            request("GetRecordStatus")
            break
        case "GetRecordStatus":
            recording = { active: !!data.outputActive, paused: !!data.outputPaused, duration: data.outputDuration ?? 0 }
            break
        case "StreamStateChanged":
            streaming = Object.assign({}, streaming, { active: !!data.outputActive, reconnecting: data.outputState === "OBS_WEBSOCKET_OUTPUT_RECONNECTING" })
            request("GetStreamStatus")
            break
        case "GetStreamStatus":
            streaming = { active: !!data.outputActive, reconnecting: !!data.outputReconnecting, duration: data.outputDuration ?? 0,
                congestion: data.outputCongestion ?? 0, skippedFrames: data.outputSkippedFrames ?? 0, totalFrames: data.outputTotalFrames ?? 0 }
            break
        case "VirtualcamStateChanged":
        case "GetVirtualCamStatus":
            virtualCam = !!data.outputActive
            break
        case "StudioModeStateChanged":
        case "GetStudioModeEnabled":
            studioMode = !!data.studioModeEnabled
            break
        case "CurrentProgramSceneChanged":
        case "GetCurrentProgramScene":
            scene = data.sceneName ?? data.currentProgramSceneName ?? ""
            break
        }
    }
    function lost() {
        error = answered ? "OBS refused the password." : ""
        answered = false
        connected = false
        const none = idle()
        recording = none.recording
        streaming = none.streaming
        virtualCam = false
        studioMode = false
        scene = ""
        retry.start()
    }
    function toggleRecord() { request("ToggleRecord") }
    function toggleRecordPause() { request("ToggleRecordPause") }
    function toggleStream() { request("ToggleStream") }
    function toggleVirtualCam() { request("ToggleVirtualCam") }
    function toggleStudioMode() { request("SetStudioModeEnabled", { studioModeEnabled: !studioMode }) }

    readonly property WebSocket socket: WebSocket {
        url: "ws://" + (root.host === "localhost" ? "127.0.0.1" : root.host) + ":" + root.port
        active: true
        onStatusChanged: status => { if (status === WebSocket.Closed || status === WebSocket.Error) root.lost() }
        onTextMessageReceived: message => root.receive(message)
    }
    readonly property Timer retry: Timer {
        interval: 5000
        onTriggered: { root.socket.active = false; root.socket.active = true }
    }
    readonly property Timer times: Timer {
        interval: 1000
        repeat: true
        running: root.connected && (root.recording.active || root.streaming.active)
        onTriggered: {
            if (root.recording.active) root.request("GetRecordStatus")
            if (root.streaming.active) root.request("GetStreamStatus")
        }
    }
}
