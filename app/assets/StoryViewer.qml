import bb.cascades 1.4
import bb.multimedia 1.4
import bb.system 1.2
import hyperberry 1.0

// The video plays through MediaPlayer into a ForeignWindowControl, which sits under Cascades' hole: the segments and the header draw over it.
Page {
    id: sheet
    actionBarVisibility: ChromeVisibility.Hidden
    signal finished()
    property bool closing: false
    property variant poster: ({})
    property variant queue: []
    property variant done: []
    property variant items: []
    property int index: -1
    property variant cur: sheet.index >= 0 && sheet.index < sheet.items.length ? sheet.items[sheet.index] : ({})
    property real progress: 0
    // A JS array held in a property: only whole-array writes stick.
    property variant segs: []
    property string marked: ","
    property bool paused: false
    // A touch elsewhere takes the field's focus at touch-down, so the tap that follows is only the finger leaving the keyboard, not a move to the next story.
    property real lostAt: 0
    property string lastReply: ""
    property string reacted: ","
    property bool hearted: sheet.reacted.indexOf("," + sheet.cur.id + ",") >= 0
    property real seconds: 5
    property bool videoShown: sheet.cur.kind == 2 && !!sheet.cur.video
    // Until the video is on screen its thumbnail stays and the spinner turns: the player takes a second or so to prepare.
    property bool playing: false
    property bool picking: false
    property bool own: sheet.poster.poster == "me"
    property int views: 0

    function start(row, startId) {
        bar.removeAll()
        sheet.marked = ","
        sheet.poster = row
        sheet.items = storyList.storiesOf(row.poster)
        var first = 0
        for (var i = sheet.items.length - 1; i >= 0; i--) {
            if (!sheet.items[i].seen) {
                first = i
            }
        }
        for (var k = 0; startId && k < sheet.items.length; k++) {
            if (sheet.items[k].id == startId) {
                first = k
            }
        }
        var made = []
        for (var j = 0; j < sheet.items.length; j++) {
            var seg = segDef.createObject()
            bar.add(seg)
            made.push(seg)
        }
        sheet.segs = made
        sheet.show(first)
    }
    function countViews() {
        sheet.views = sheet.own && sheet.cur.id ? storyList.viewCount(sheet.cur.id) : 0
    }
    function showViewers() {
        if (sheet.index < 0 || sheet.closing) {
            return
        }
        sheet.paused = true
        var p = viewersDef.createObject()
        p.load(sheet.cur.id)
        storiesNav.push(p)
    }
    function uncovered() {
        if (!sheet.closing) {
            sheet.paused = reply.focused || sheet.picking
        }
    }
    // Cascades gives the Reply field the focus during the push, and a focused field holds the story (its focus change sets paused).
    function pushed() {
        reply.loseFocus()
    }
    // Runs once: the ticker could ask again during the pop's slide.
    function close() {
        if (sheet.closing) {
            return
        }
        sheet.closing = true
        ticker.stop()
        player.stop()
        sheet.finished()
    }
    function show(i) {
        if (i >= sheet.items.length) {
            var rest = sheet.queue
            if (rest.length == 0) {
                sheet.close()
                return
            }
            sheet.done = sheet.done.concat([sheet.poster])
            sheet.queue = rest.slice(1)
            sheet.start(rest[0])
            return
        }
        if (i < 0 && sheet.done.length > 0) {
            var gone = sheet.done
            sheet.queue = [sheet.poster].concat(sheet.queue)
            sheet.done = gone.slice(0, -1)
            sheet.start(gone[gone.length - 1])
            return
        }
        i = Math.max(i, 0)
        player.stop()
        sheet.playing = false
        sheet.picking = false
        reply.text = ""
        sheet.index = i
        sheet.progress = 0
        for (var j = 0; j < sheet.segs.length; j++) {
            sheet.segs[j].fill = j < i ? 1 : 0
        }
        var s = sheet.items[i]
        if (sheet.marked.indexOf("," + s.id + ",") < 0) {
            sheet.marked += s.id + ","
            if (!s.seen) {
                storyList.markSeen(sheet.poster.poster, s.id)
            }
        }
        if (!s.ready) {
            storyList.fetch(sheet.poster.poster, s.id)
        } else if (s.kind == 2) {
            sheet.playVideo(s.video)
        } else if (s.kind == 1) {
            storyList.prepare(sheet.poster.poster, s.id)
        }
        var ahead = sheet.items[i + 1]
        if (ahead && ahead.kind == 2 && !ahead.ready) {
            storyList.fetch(sheet.poster.poster, ahead.id)
        } else if (ahead && ahead.kind == 1 && ahead.ready) {
            storyList.prepare(sheet.poster.poster, ahead.id)
        }
        sheet.countViews()
        ticker.start()
    }
    function next() {
        sheet.show(sheet.index + 1)
    }
    function sendReply() {
        var text = reply.text.replace(/^\s+|\s+$/g, "")
        if (text == "" || sheet.index < 0) {
            return
        }
        sheet.lastReply = text
        storyList.reply(sheet.poster.poster, sheet.cur.id, text)
        reply.text = ""
        reply.loseFocus()
    }
    function heart() {
        sheet.react("\u2764\uFE0F")
    }
    function react(emoji) {
        sheet.picking = false
        sheet.paused = reply.focused
        if (sheet.index < 0 || sheet.hearted) {
            return
        }
        sheet.reacted += sheet.cur.id + ","
        storyList.react(sheet.poster.poster, sheet.cur.id, emoji)
        emojis.use(emoji)
    }
    function togglePicker() {
        if (!pickerSlot.delegateActive) {
            pickerSlot.delegateActive = true
        }
        sheet.picking = !sheet.picking
        sheet.paused = sheet.picking || reply.focused
        if (sheet.picking) {
            reply.loseFocus()
        }
    }
    function replyFailed(p, id) {
        if (p == sheet.poster.poster) {
            reply.text = sheet.lastReply
            sendFailed.body = qsTr("Couldn't send the reply")
            sendFailed.show()
        }
    }
    function reactFailed(p, id) {
        if (p == sheet.poster.poster) {
            sheet.reacted = sheet.reacted.split("," + id + ",").join(",")
            sendFailed.body = qsTr("Couldn't send the heart")
            sendFailed.show()
        }
    }
    function tapped(x) {
        // With the field focused a tap only leaves it: the story's Containers take no focus, so Cascades doesn't.
        if (reply.focused) {
            reply.loseFocus()
            return
        }
        if (new Date().getTime() - sheet.lostAt < 500) {
            return
        }
        if (x < area.layoutFrame.width / 3) {
            sheet.prev()
        } else {
            sheet.next()
        }
    }
    function prev() {
        sheet.show(sheet.index - 1)
    }
    function playVideo(path) {
        player.stop()
        player.sourceUrl = "file://" + path
        var e = player.play()
        if (e != 0) {
            console.log("story video: play() " + e)
        }
    }
    function setProgress(p) {
        sheet.progress = Math.min(p, 1)
        if (sheet.index >= 0 && sheet.index < sheet.segs.length) {
            sheet.segs[sheet.index].fill = sheet.progress
        }
    }
    function tick() {
        if (sheet.paused || sheet.index < 0) {
            return
        }
        // A video's position comes once a second (mm-renderer's status interval): in between the ticker moves its segment.
        if (sheet.cur.kind == 2) {
            if (player.mediaState == MediaState.Started && player.duration > 0) {
                sheet.setProgress(sheet.progress + 100 / player.duration)
            }
            return
        }
        sheet.setProgress(sheet.progress + 0.1 / sheet.seconds)
        if (sheet.progress >= 1) {
            sheet.next()
        }
    }
    function ready(p, id) {
        if (p != sheet.poster.poster) {
            return
        }
        for (var i = 0; i < sheet.items.length; i++) {
            if (sheet.items[i].id == id) {
                var all = sheet.items
                all[i] = storyList.storyOf(p, id)
                sheet.items = all
                if (i == sheet.index && all[i].kind == 2 && all[i].video) {
                    sheet.playVideo(all[i].video)
                }
                // The shown photo and the next get their sharp picture; when it is made this comes again and finds it there.
                if (all[i].kind == 1 && (i == sheet.index || i == sheet.index + 1)) {
                    storyList.prepare(p, id)
                }
                return
            }
        }
    }
    function failed(p, id) {
        if (p == sheet.poster.poster) {
            loadFailed.show()
        }
    }
    onCreationCompleted: {
        // Not a Connections: Cascades' QML has none.
        storyList.storyReady.connect(sheet.ready)
        storyList.storyFailed.connect(sheet.failed)
        storyList.replyFailed.connect(sheet.replyFailed)
        storyList.reactFailed.connect(sheet.reactFailed)
        storyList.viewsChanged.connect(sheet.countViews)
    }
    onPausedChanged: {
        if (sheet.videoShown) {
            if (sheet.paused) {
                player.pause()
            } else {
                player.play()
            }
        }
    }
    attachedObjects: [
        ComponentDefinition {
            id: viewersDef
            source: "StoryViewersPage.qml"
        },
        Timer {
            id: ticker
            interval: 100
            onTimeout: sheet.tick()
        },
        MediaPlayer {
            id: player
            videoOutput: VideoOutput.PrimaryDisplay
            windowId: surface.windowId
            windowGroupId: surface.windowGroup
            onMediaStateChanged: sheet.playing = (mediaState == MediaState.Started || mediaState == MediaState.Paused)
            onPositionChanged: {
                // The player's word corrects the ticker's guess: always when ahead, when behind only past half a
                // second (a stall), so the segment doesn't step back a little every second.
                var p = player.duration > 0 ? player.position / player.duration : 0
                if (sheet.cur.kind == 2 && player.duration > 0 && !sheet.paused
                        && (p > sheet.progress || sheet.progress - p > 500 / player.duration)) {
                    sheet.setProgress(p)
                }
            }
            onPlaybackCompleted: sheet.next()
            onError: console.log("story video: error " + mediaError + " at " + position)
        },
        SystemToast {
            id: loadFailed
            body: qsTr("Couldn't load the story")
        },
        SystemToast {
            id: sendFailed
        },
        SystemDialog {
            id: confirmDelete
            property string storyId: ""
            title: qsTr("Delete this story?")
            body: qsTr("It is taken back from everyone who saw it.")
            confirmButton.label: qsTr("Delete")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                sheet.paused = false
                if (result == SystemUiResult.ConfirmButtonSelection) {
                    engine.request("story.delete", {"id": confirmDelete.storyId})
                    sheet.close()
                }
            }
        },
        ComponentDefinition {
            id: segDef
            Container {
                id: seg
                property real fill: 0
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                leftMargin: ui.px(2)
                rightMargin: ui.px(2)
                preferredHeight: pxZoom * ui.px(4)
                background: Color.create(1.0, 1.0, 1.0, 0.35)
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                Container {
                    verticalAlignment: VerticalAlignment.Fill
                    layoutProperties: StackLayoutProperties {
                        spaceQuota: Math.max(seg.fill, 0.001)
                    }
                    background: Color.White
                }
                Container {
                    layoutProperties: StackLayoutProperties {
                        spaceQuota: Math.max(1 - seg.fill, 0.001)
                    }
                }
            }
        }
    ]
    Container {
        id: stage
        layout: DockLayout {}
        background: Color.Black
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        attachedObjects: LayoutUpdateHandler {
            id: area
        }
        // Four lines of the caption's text, unseen and under everything: the caption scrolls past this height.
        Label {
            opacity: 0
            touchPropagationMode: TouchPropagationMode.None
            multiline: true
            text: "A\nB\nC\nD"
            textFormat: TextFormat.Plain
            textStyle.base: nav.emojiStyle
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: nav.bodySize
            attachedObjects: LayoutUpdateHandler {
                id: fourLines
            }
        }
        // Hidden while the video plays: its window is under the Cascades layer, and a picture over its hole would cover it.
        ImageView {
            visible: sheet.cur.kind == 1 || (sheet.cur.kind == 2 && !sheet.playing)
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            imageSource: sheet.cur.pic ? "file://" + sheet.cur.pic : ""
            scalingMethod: ScalingMethod.AspectFit
            loadEffect: ImageViewLoadEffect.None
        }
        Container {
            visible: sheet.cur.kind == 0
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            background: Color.create(sheet.cur.bg ? sheet.cur.bg : "#000000")
            layout: DockLayout {}
            leftPadding: zoom * ui.du(3)
            rightPadding: zoom * ui.du(3)
            Label {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                multiline: true
                text: sheet.cur.text
                textFormat: TextFormat.Plain
                textStyle.base: nav.emojiStyle
                textStyle.textAlign: TextAlign.Center
                textStyle.color: Color.create(sheet.cur.fg ? sheet.cur.fg : "#FFFFFF")
                textStyle.fontSize: FontSize.XLarge
            }
        }
        ForeignWindowControl {
            id: surface
            windowId: "storyVideo"
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            property real vw: sheet.cur.width > 0 && sheet.cur.height > 0 ? sheet.cur.width : 9
            property real vh: sheet.cur.width > 0 && sheet.cur.height > 0 ? sheet.cur.height : 16
            property real fit: Math.min(area.layoutFrame.width / vw, area.layoutFrame.height / vh)
            preferredWidth: vw * fit
            preferredHeight: vh * fit
            visible: boundToWindow && sheet.videoShown
            updatedProperties: WindowProperty.Size | WindowProperty.Position | WindowProperty.Visible
        }
        ActivityIndicator {
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: zoom * ui.du(9)
            preferredHeight: zoom * ui.du(9)
            running: (sheet.cur.kind == 1 && !sheet.cur.ready) || (sheet.cur.kind == 2 && !sheet.playing)
            visible: running
        }
        // Under the header, which takes its own taps.
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            gestureHandlers: TapHandler {
                onTapped: sheet.tapped(event.x)
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Bottom
            Container {
                visible: (sheet.cur.kind == 1 || sheet.cur.kind == 2) && !!sheet.cur.text && !sheet.picking
                horizontalAlignment: HorizontalAlignment.Fill
                background: Color.create(0.0, 0.0, 0.0, 0.55)
                leftPadding: zoom * ui.du(2)
                rightPadding: zoom * ui.du(2)
                topPadding: zoom * ui.du(1)
                bottomPadding: zoom * ui.du(1)
                // As tall as the caption, at most four lines: a ScrollView alone takes all the room it's given.
                ScrollView {
                    horizontalAlignment: HorizontalAlignment.Fill
                    // Never focused: it took the focus at the push, and when the next story had no caption Cascades
                    // handed it on to the Reply field, which holds the story.
                    focusPolicy: FocusPolicy.None
                    navigation.focusPolicy: NavigationFocusPolicy.NotFocusable
                    preferredHeight: capFrame.layoutFrame.height > 0 ? Math.min(capFrame.layoutFrame.height, fourLines.layoutFrame.height) : fourLines.layoutFrame.height
                    Label {
                        horizontalAlignment: HorizontalAlignment.Fill
                        multiline: true
                        text: sheet.cur.text ? sheet.cur.text : ""
                        textFormat: TextFormat.Plain
                        textStyle.base: nav.emojiStyle
                        textStyle.textAlign: TextAlign.Center
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: nav.bodySize
                        textStyle.color: Color.White
                        attachedObjects: LayoutUpdateHandler {
                            id: capFrame
                        }
                    }
                }
                gestureHandlers: TapHandler {
                    onTapped: sheet.tapped(event.x)
                }
            }
            // On a ground of its own: over a story the picker would otherwise be emoji on a picture.
            Container {
                visible: sheet.picking
                horizontalAlignment: HorizontalAlignment.Fill
                background: Color.create("#161616")
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    preferredHeight: ui.px(1)
                    background: Color.create("#3A3A3A")
                }
                ControlDelegate {
                    id: pickerSlot
                    source: "EmojiPicker.qml"
                    delegateActive: false
                    horizontalAlignment: HorizontalAlignment.Fill
                    onControlChanged: {
                        if (control) {
                            control.picked.connect(sheet.react)
                        }
                    }
                }
            }
            Container {
                visible: !sheet.own
                horizontalAlignment: HorizontalAlignment.Fill
                background: Color.create(0.0, 0.0, 0.0, 0.55)
                leftPadding: zoom * ui.du(1)
                rightPadding: zoom * ui.du(0.5)
                topPadding: zoom * ui.du(1)
                bottomPadding: zoom * ui.du(1)
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                TextField {
                    id: reply
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties {
                        spaceQuota: 1
                    }
                    hintText: qsTr("Reply")
                    input.submitKey: SubmitKey.Send
                    input.onSubmitted: sheet.sendReply()
                    onFocusedChanged: {
                        if (reply.focused) {
                            sheet.picking = false
                        }
                        sheet.paused = reply.focused || sheet.picking
                        if (!reply.focused) {
                            sheet.lostAt = new Date().getTime()
                        }
                    }
                }
                // The five buttons here and in the header (emoji, heart, viewers, Back, delete) are reached by the Classic's trackpad: lit with a pale
                // veil, and a click (Enter) does what a tap does. The emoji and the heart sit beside the Reply field, so they are FocusPolicy.Key: a
                // touch leaves the focus (and the keyboard) in the field.
                Container {
                    id: emojiBtn
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(10)
                    preferredHeight: zoom * ui.du(10)
                    layout: DockLayout {}
                    focusPolicy: FocusPolicy.Key
                    background: emojiBtn.focused ? Color.create("#33ffffff") : Color.Transparent
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(5.5)
                        preferredHeight: zoom * ui.du(5.5)
                        imageSource: "asset:///images/emoji.png"
                        filterColor: sheet.picking ? ui.palette.primary : Color.White
                        opacity: sheet.picking ? 1.0 : 0.75
                    }
                    gestureHandlers: TapHandler {
                        onTapped: sheet.togglePicker()
                    }
                    keyListeners: KeyListener {
                        onKeyReleased: {
                            if (event.key == 13 || event.key == 10) {
                                sheet.togglePicker()
                            }
                        }
                    }
                }
                Container {
                    id: heartBtn
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(10)
                    preferredHeight: zoom * ui.du(10)
                    layout: DockLayout {}
                    focusPolicy: FocusPolicy.Key
                    background: heartBtn.focused ? Color.create("#33ffffff") : Color.Transparent
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(5.5)
                        preferredHeight: zoom * ui.du(5.5)
                        imageSource: "asset:///images/heart.png"
                        filterColor: sheet.hearted ? Color.create("#E53935") : Color.White
                        opacity: sheet.hearted ? 1.0 : 0.75
                    }
                    gestureHandlers: TapHandler {
                        onTapped: sheet.heart()
                    }
                    keyListeners: KeyListener {
                        onKeyReleased: {
                            if (event.key == 13 || event.key == 10) {
                                sheet.heart()
                            }
                        }
                    }
                }
            }
            Container {
                id: viewersBtn
                visible: sheet.own
                horizontalAlignment: HorizontalAlignment.Fill
                preferredHeight: zoom * ui.du(10)
                background: viewersBtn.focused ? Color.create("#80555555") : Color.create(0.0, 0.0, 0.0, 0.55)
                focusPolicy: FocusPolicy.KeyAndTouch
                layout: DockLayout {}
                Container {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    ImageView {
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(5.5)
                        preferredHeight: zoom * ui.du(5.5)
                        imageSource: "asset:///images/eye.png"
                        filterColor: Color.White
                    }
                    Label {
                        verticalAlignment: VerticalAlignment.Center
                        leftMargin: zoom * ui.du(1)
                        text: "" + sheet.views
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: nav.bodySize
                        textStyle.color: Color.White
                    }
                }
                gestureHandlers: TapHandler {
                    onTapped: sheet.showViewers()
                }
                keyListeners: KeyListener {
                    onKeyReleased: {
                        if (event.key == 13 || event.key == 10) {
                            sheet.showViewers()
                        }
                    }
                }
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Top
            background: Color.create(0.0, 0.0, 0.0, 0.45)
            topPadding: zoom * ui.du(0.6)
            Container {
                id: bar
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: zoom * ui.du(0.5)
                rightPadding: zoom * ui.du(0.5)
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                Container {
                    id: backBtn
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(10)
                    preferredHeight: zoom * ui.du(10)
                    layout: DockLayout {}
                    focusPolicy: FocusPolicy.KeyAndTouch
                    background: backBtn.focused ? Color.create("#33ffffff") : Color.Transparent
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(5)
                        preferredHeight: zoom * ui.du(5)
                        imageSource: "asset:///images/back_action.png"
                        filterColor: Color.White
                    }
                    gestureHandlers: TapHandler {
                        onTapped: sheet.close()
                    }
                    keyListeners: KeyListener {
                        onKeyReleased: {
                            if (event.key == 13 || event.key == 10) {
                                sheet.close()
                            }
                        }
                    }
                }
                Container {
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(6)
                    preferredHeight: zoom * ui.du(6)
                    background: Color.create(sheet.poster.color ? sheet.poster.color : "#087099")
                    layout: DockLayout {}
                    Label {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                        text: sheet.poster.initials
                        textFormat: TextFormat.Plain
                        textStyle.base: nav.emojiStyle
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: 100 * zoom
                        textStyle.color: Color.White
                    }
                    ImageView {
                        visible: !!sheet.poster.photo
                        horizontalAlignment: HorizontalAlignment.Fill
                        verticalAlignment: VerticalAlignment.Fill
                        imageSource: sheet.poster.photo ? "file://" + sheet.poster.photo : ""
                        scalingMethod: ScalingMethod.AspectFill
                        loadEffect: ImageViewLoadEffect.None
                    }
                }
                Container {
                    verticalAlignment: VerticalAlignment.Center
                    leftMargin: zoom * ui.du(1.2)
                    layoutProperties: StackLayoutProperties {
                        spaceQuota: 1
                    }
                    Label {
                        text: sheet.poster.name
                        textFormat: TextFormat.Plain
                        textStyle.base: nav.emojiStyle
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: nav.bodySize
                        textStyle.color: Color.White
                        bottomMargin: 0
                    }
                    Label {
                        text: sheet.cur.time ? sheet.cur.time : ""
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: nav.smallSize
                        textStyle.color: Color.create("#CCCCCC")
                        topMargin: 0
                    }
                }
                Container {
                    id: deleteBtn
                    visible: sheet.own
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(10)
                    preferredHeight: zoom * ui.du(10)
                    layout: DockLayout {}
                    focusPolicy: FocusPolicy.KeyAndTouch
                    background: deleteBtn.focused ? Color.create("#33ffffff") : Color.Transparent
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(5)
                        preferredHeight: zoom * ui.du(5)
                        imageSource: "asset:///images/delete_action.png"
                        filterColor: Color.White
                    }
                    gestureHandlers: TapHandler {
                        onTapped: {
                            sheet.paused = true
                            confirmDelete.storyId = sheet.cur.id
                            confirmDelete.show()
                        }
                    }
                    keyListeners: KeyListener {
                        onKeyReleased: {
                            if (event.key == 13 || event.key == 10) {
                                sheet.paused = true
                                confirmDelete.storyId = sheet.cur.id
                                confirmDelete.show()
                            }
                        }
                    }
                }
            }
        }
    }
}
