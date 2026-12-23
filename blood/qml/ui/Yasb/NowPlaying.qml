import QtQuick

QtObject {
    id: root
    property int positionInterval: 1000
    readonly property var state: Blood.state.media ?? ({})
    readonly property var player: (state.players ?? []).find(p => p.appId === state.current) ?? null
    readonly property bool available: !!player
    readonly property int sessionCount: state.players?.length ?? 0
    readonly property string appId: player?.appId ?? ""
    readonly property string appName: player?.appName ?? ""
    readonly property string process: player?.process ?? ""
    readonly property string title: player?.title ?? ""
    readonly property string artist: player?.artist ?? ""
    readonly property string albumTitle: player?.album ?? ""
    readonly property string thumbnail: player?.art && Blood.state.mediaArt?.id === player.art ? Blood.state.mediaArt.url : ""
    readonly property bool playing: player?.playing ?? false
    readonly property real duration: player?.duration ?? 0
    readonly property bool canPlayPause: player?.canPlayPause ?? false
    readonly property bool canPrevious: player?.canPrevious ?? false
    readonly property bool canNext: player?.canNext ?? false
    readonly property bool canSeek: player?.canSeek ?? false
    readonly property bool canShuffle: player?.canShuffle ?? false
    readonly property bool canRepeat: player?.canRepeat ?? false
    readonly property bool shuffle: player?.shuffle ?? false
    readonly property string repeat: player?.repeat ?? "none"

    // Players report a position now and then. The rest is the clock's.
    property real position: 0
    function advance() {
        let at = player?.position ?? 0
        if (playing && player.positionTime > 0) at += (Date.now() - player.positionTime) / 1000 * player.rate
        position = Math.max(0, duration > 0 ? Math.min(at, duration) : at)
    }
    onPlayerChanged: advance()
    readonly property Timer ticker: Timer {
        interval: Math.max(50, root.positionInterval)
        repeat: true
        running: root.playing && root.player.positionTime > 0
        onTriggered: root.advance()
    }

    function send(command, value) { if (available) Blood.send("media " + command + " " + value + " " + appId) }
    function playPause() { send("toggle", 0) }
    function previous() { send("previous", 0) }
    function next() { send("next", 0) }
    function seek(seconds) { send("seek", Math.max(0, Math.round(seconds * 1000))) }
    function toggleShuffle() { send("shuffle", 0) }
    function cycleRepeat() { send("repeat", 0) }
    function switchSession(direction) { send(direction > 0 ? "forward" : "back", 0) }
    function openApp() { send("open", 0) }
}
