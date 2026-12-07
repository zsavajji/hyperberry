import bb.cascades 1.4

// Search in a chat: Enter, or ▲, goes to the next older match, ▼ to the next newer one. The search runs on Enter, not on each key: a jump can
// load days of messages. Typing drops the last search, so the first Enter after it searches again and lands on the newest match.
Container {
    id: bar
    property string jid
    // The ids found, newest first, and the one the page is on (-1 before the first jump).
    property variant matches: []
    property int at: -1
    property bool searched: false
    // The field's keys also reach the page's KeyListener, which would hand them to the composer.
    property bool typing: field.focused
    // Whether ▲ and ▼ have a match their way; one with none is dimmed. Before a search, ▲ (as Enter) searches once there is text. Set from
    // textChanging: the field's text notifies only when it is committed.
    property bool hasText: false
    property bool canOlder: searched ? at + 1 < matches.length : hasText
    property bool canNewer: at > 0
    signal jump(string id)
    signal closed()
    visible: false
    horizontalAlignment: HorizontalAlignment.Fill
    background: ui.palette.plain
    leftPadding: zoom * ui.du(1.5)
    topPadding: zoom * ui.du(0.5)
    bottomPadding: zoom * ui.du(0.5)
    layout: StackLayout {
        orientation: LayoutOrientation.LeftToRight
    }
    function open() {
        visible = true
        field.requestFocus()
    }
    // The Q10 has no Escape: the ✕ is the way out, and closed() takes the tint off.
    function close() {
        field.text = ""
        matches = []
        at = -1
        searched = false
        visible = false
        closed()
    }
    function older() {
        if (field.text.trim() == "") {
            return
        }
        if (!searched) {
            matches = chats.findMessages(jid, field.text)
            searched = true
            at = -1
        }
        if (at + 1 < matches.length) {
            at = at + 1
            jump(matches[at])
        }
    }
    function newer() {
        if (at > 0) {
            at = at - 1
            jump(matches[at])
        }
    }
    Container {
        verticalAlignment: VerticalAlignment.Center
        layoutProperties: StackLayoutProperties {
            spaceQuota: 1
        }
        background: nav.fieldColor
        leftPadding: settings.theme == 1 ? zoom * ui.du(1) : 0
        TextField {
            id: field
            horizontalAlignment: HorizontalAlignment.Fill
            backgroundVisible: settings.theme != 1
            hintText: qsTr("Search in chat")
            input {
                submitKey: SubmitKey.Search
                submitKeyFocusBehavior: SubmitKeyFocusBehavior.Keep
                onSubmitted: bar.older()
            }
            onTextChanging: {
                bar.hasText = text.trim() != ""
                bar.matches = []
                bar.at = -1
                bar.searched = false
            }
        }
    }
    Label {
        verticalAlignment: VerticalAlignment.Center
        leftMargin: zoom * ui.du(1)
        text: !bar.searched ? "" : bar.matches.length == 0 ? "0/0" : (bar.at + 1) + "/" + bar.matches.length
        textFormat: TextFormat.Plain
        textStyle.color: ui.palette.secondaryTextOnPlain
    }
    // Each is a touch target the size of an action column (9 du). The Classic's trackpad reaches them: FocusPolicy.Key, not KeyAndTouch, so a
    // touch leaves the focus, and the keyboard, in the field.
    Container {
        id: olderBtn
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: zoom * ui.du(9)
        preferredHeight: zoom * ui.du(9)
        layout: DockLayout {
        }
        focusPolicy: FocusPolicy.Key
        background: olderBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
        gestureHandlers: TapHandler {
            onTapped: bar.older()
        }
        keyListeners: KeyListener {
            onKeyReleased: {
                if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                    bar.older()
                }
            }
        }
        Label {
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            text: "▲"
            textFormat: TextFormat.Plain
            textStyle.color: bar.canOlder ? ui.palette.textOnPlain : ui.palette.secondaryTextOnPlain
            opacity: bar.canOlder ? 1 : 0.4
        }
    }
    Container {
        id: newerBtn
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: zoom * ui.du(9)
        preferredHeight: zoom * ui.du(9)
        layout: DockLayout {
        }
        focusPolicy: FocusPolicy.Key
        background: newerBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
        gestureHandlers: TapHandler {
            onTapped: bar.newer()
        }
        keyListeners: KeyListener {
            onKeyReleased: {
                if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                    bar.newer()
                }
            }
        }
        Label {
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            text: "▼"
            textFormat: TextFormat.Plain
            textStyle.color: bar.canNewer ? ui.palette.textOnPlain : ui.palette.secondaryTextOnPlain
            opacity: bar.canNewer ? 1 : 0.4
        }
    }
    Container {
        id: closeBtn
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: zoom * ui.du(9)
        preferredHeight: zoom * ui.du(9)
        layout: DockLayout {
        }
        focusPolicy: FocusPolicy.Key
        background: closeBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
        gestureHandlers: TapHandler {
            onTapped: bar.close()
        }
        keyListeners: KeyListener {
            onKeyReleased: {
                if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                    bar.close()
                }
            }
        }
        Label {
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            text: "✕"
            textFormat: TextFormat.Plain
            textStyle.color: ui.palette.secondaryTextOnPlain
        }
    }
}
