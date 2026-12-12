import bb.cascades 1.4
import bb.multimedia 1.4

// The chat page's one voice-note player: starting a note stops the one playing, and the page's destruction ends it. While a note plays the
// proximity sensor is held, and at the ear the note moves to the handset.
MediaPlayer {
    id: player
    property string jid
    property string playingId: ""
    property string loadingId: ""
    // The voice.play request in flight: a later tap replaces it, and its reply is dropped.
    property string req: ""
    // Where a seek on a note not yet playing goes, once its file is ready (ready()): the tap starts it there.
    property int pendingMs: 0
    property bool paused: mediaState == MediaState.Paused
    property int posMs: Number(position) || 0
    property int durMs: Number(duration) || 0
    // Playing now.
    property bool held: playingId != "" && !paused
    // The handle may change while playing ("seamlessly", MediaPlayer.hpp); 0 is the default output.
    property bool atEar: held && proximity.near && settings.earSensor // off in Settings for a sensor that misreads
    // The sensor is held while a note plays and, after it ends, for as long as the phone stays at the ear: let go at once, the
    // screen came back under the cheek. The acquire and the release follow this one flag, so they stay paired; held by the
    // player itself, so its destruction with the chat page releases it (Proximity).
    property bool watching: false
    property bool near: proximity.near
    function watch() {
        var want = held || (watching && proximity.near)
        if (want != watching) {
            watching = want
            want ? proximity.acquire(player) : proximity.release(player)
        }
    }
    onHeldChanged: watch()
    onNearChanged: watch()
    // At the ear, a note playing or just ended: the page covers itself in black (ChatPage).
    property bool covered: watching && proximity.near && settings.earSensor
    // The system's Screen Input Guard is on meanwhile: at the ear the display and the touchscreen go off, where the page's
    // black cover stops only the touches inside the page.
    property bool guarded: watching && settings.earSensor
    onGuardedChanged: proximity.guard(player, guarded)
    onAtEarChanged: {
        audioManagerHandle = atEar ? proximity.earHandle() : 0
        if (!atEar) {
            proximity.dropEar()
        }
        console.log("voice: at the ear " + atEar + ", audio handle " + audioManagerHandle)
    }
    // Anything but a failed download, which the bubble shows as retry.
    signal failed
    signal offline
    statusInterval: 100
    onPlaybackCompleted: {
        stop()
        playingId = ""
    }

    function toggle(id) {
        if (playingId == id) {
            if (paused) {
                play()
            } else {
                pause()
            }
            return
        }
        stop()
        playingId = ""
        pendingMs = 0 // a seek waiting on another note is not this one's
        req = engine.request("voice.play", { "chat": jid, "id": id })
        if (req == "") {
            offline()
            return
        }
        loadingId = id
    }
    // A touch on a bubble's waveform: the note playing or paused moves there; another starts there, as a tap starts it (toggle), and pendingMs
    // holds the point only while that request is in flight.
    function seek(id, ms) {
        if (playingId == id) {
            seekTime(ms)
            return
        }
        toggle(id)
        pendingMs = loadingId == id ? ms : 0
    }
    function ready(id, path) {
        if (id != req || loadingId == "") {
            return
        }
        req = ""
        sourceUrl = "file://" + path
        playingId = loadingId
        loadingId = ""
        var at = pendingMs
        pendingMs = 0
        if (play() != MediaError.None) {
            playingId = ""
            failed()
        } else if (at > 0) {
            seekTime(at)
        }
    }
    function fail(code) {
        loadingId = ""
        req = ""
        pendingMs = 0
        if (code != "download_failed") {
            failed()
        }
    }
}
