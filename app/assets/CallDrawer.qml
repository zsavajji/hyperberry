import bb.cascades 1.4
import hyperberry 1.0

// The people drawer of a group call, in the look of the stock BB10 TabbedPane sidebar, but not a TabbedPane, whose rows would swap out the video
// windows. Like the stock one it reveals: the sidebar (CallSidebar) stays still at the left and CallSheet's callPage slides right by its width.
// It does not depend on the video's controls (sheet.controlsShown): they may hide while it is open. Sizes are the Q10's px, scaled by sheet.px().
Container {
    id: drawer
    property real reach: sheet.px(548)
    property bool allowed: sheet.group && !sheet.ringing && !sheet.ended
    // shown: any of it is on screen, also while it comes or goes.
    property bool open: false
    property bool shown: false
    // moved: the finger has gone past the slop, so it is a drag. pos runs from -reach (shut) to 0 (out); the page's shift is pos + reach. A glide
    // (the 200 ms slide) ignores touches until it settles.
    property bool dragging: false
    property bool moved: false
    property bool animating: false
    property real startX: 0
    property real startAt: 0
    property real pos: -sheet.px(548)
    property real slop: sheet.px(10)
    property bool buttonShown: allowed && (!sheet.isVideo || sheet.controlsShown)
    property bool active: sheet.group && sheet.phase == "active"
    property string hintedFor: ""
    visible: allowed
    // It covers the whole call screen, the drawer shut too: without this it took every touch under it, and the controls could not come back
    // nor be pressed. Its own parts still take theirs.
    overlapTouchPolicy: OverlapTouchPolicy.Allow
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill
    layout: DockLayout {}
    onAllowedChanged: {
        if (!allowed) {
            reset()
        }
    }
    onActiveChanged: {
        var callId = sheet.call.id || ""
        if (active && hintedFor != callId) {
            hintedFor = callId
            if (settings.callHints < 2) {
                settings.callHints = settings.callHints + 1
                hint.show(5000)
            }
        }
    }
    // Settles the glide if its animation never reports the end.
    attachedObjects: Timer {
        id: backstop
        interval: 400
        singleShot: true
        onTimeout: {
            if (drawer.animating) {
                drawer.settled()
            }
        }
    }
    // Set, not bound: the slide's transition runs over it, and a finger sets it as it moves.
    function place() {
        callPage.translationX = pos + reach
        dim.opacity = 1 + pos / reach
    }
    function reset() {
        slide.stop()
        fade.stop()
        backstop.stop()
        open = false
        shown = false
        dragging = false
        moved = false
        animating = false
        pos = -reach
        place()
        hint.hide()
    }
    function dragTouch(event, from) {
        if (event.isDown()) {
            if (!animating) {
                startX = event.windowX
                startAt = from
                moved = false
                dragging = true
            }
        } else if (dragging && event.isMove()) {
            follow(event.windowX)
        } else if (dragging && (event.isUp() || event.isCancel())) {
            release()
        }
    }
    function follow(x) {
        if (!moved && Math.abs(x - startX) < slop) {
            return
        }
        moved = true
        if (!shown) {
            sidebar.sync(sheet.call.people)
            shown = true
        }
        hint.hide()
        pos = Math.max(-reach, Math.min(0, startAt + x - startX))
        place()
    }
    function release() {
        dragging = false
        if (!moved) {
            return
        }
        glide(startAt == 0 ? pos > -reach / 3 : pos > -reach * 2 / 3)
    }
    // Slides to out (on) or shut, from where the page is: 200 ms, as the stock sidebar's.
    function glide(on) {
        if (animating) {
            return
        }
        var from = pos
        animating = true
        open = on
        if (on) {
            sidebar.sync(sheet.call.people)
            shown = true
            hint.hide()
        }
        pos = on ? 0 : -reach
        slide.fromX = from + reach
        slide.toX = pos + reach
        fade.fromOpacity = 1 + from / reach
        fade.toOpacity = 1 + pos / reach
        slide.play()
        fade.play()
        backstop.start()
    }
    function settled() {
        animating = false
        place()
        if (sheet.isVideo) {
            callVideo.logWindows(open ? "drawer open" : "drawer shut")
        }
        if (!open) {
            shown = false
        }
    }
    function toggle() {
        if (animating) {
            return
        }
        glide(!open)
    }
    // call.tiles takes the four jids.
    function pick(p) {
        if (sheet.isVideo && p) {
            if (p.tile >= 0) {
                videoView.focusTile = p.tile == videoView.solo ? -1 : p.tile
            } else if (p.video) {
                var t = videoView.solo >= 0 ? videoView.solo : 3
                var jids = ["", "", "", ""]
                var people = sheet.call.people
                for (var i = 0; people && i < people.length; i++) {
                    if (people[i].tile >= 0 && people[i].tile < 4) {
                        jids[people[i].tile] = people[i].jid
                    }
                }
                jids[t] = p.jid
                engine.request("call.tiles", {"id": sheet.call.id, "jids": jids})
                videoView.focusTile = t
            }
        }
        glide(false)
    }
    // Near the top: our camera's viewfinder is a window above Cascades from y 248 at the right, and a hint in the middle went under it. Its
    // chevrons fall at the left edge, clear of it. Under the edge strip, so that a swipe that starts on them still opens the drawer.
    Hint {
        id: hint
        verticalAlignment: VerticalAlignment.Top
        topPadding: sheet.px(70)
        text: qsTr("Swipe from the left edge to see who is in the call")
        arrowRotation: 90
        arrowAtLeft: true
    }
    // Transparent (no background: it lies over the video). A finger gets no more touches once it leaves the node it went down on, so the strip
    // takes the whole width while a finger is down on it (onTouchExit lets go, should the finger leave anyway). It lies over the left 30 px of
    // the People button (CallSheet's, 72 px, in the page), so a tap in that corner is passed on to it.
    Container {
        visible: !drawer.open
        implicitLayoutAnimationsEnabled: false
        horizontalAlignment: HorizontalAlignment.Left
        verticalAlignment: VerticalAlignment.Fill
        preferredWidth: drawer.dragging ? sheet.px(720) : sheet.px(30)
        onTouch: drawer.dragTouch(event, -drawer.reach)
        onTouchExit: {
            if (drawer.dragging) {
                drawer.release()
            }
        }
        gestureHandlers: TapHandler {
            onTapped: {
                if (drawer.buttonShown && event.y < sheet.px(72)) {
                    drawer.toggle()
                }
            }
        }
    }
}
