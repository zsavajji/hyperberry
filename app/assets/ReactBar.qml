import bb.cascades 1.4
import bb.system 1.2

// React to a message: a bar over the composer that the card's long-press menu opens. Our reaction is underlined; tapping it again takes it back.
// The engine's answer comes as the message changing, which MessageModel reads.
Container {
    id: bar
    property string jid
    // The message being reacted to (a "msg" row of MessageModel); null when the bar is closed.
    property variant msg
    property bool picking: false
    property variant cells: []
    visible: !!msg
    horizontalAlignment: HorizontalAlignment.Fill
    layout: StackLayout {
        orientation: LayoutOrientation.TopToBottom
    }
    function open(m) {
        msg = m
        picking = false
        for (var i = 0; i < cells.length; i++) {
            cells[i].mine = !!m && m.myReaction == cells[i].emoji
        }
    }
    // The full picker's search field has the keys (ChatPage.typeKey).
    function searchTyping() {
        return picking && !!pickerSlot.control && pickerSlot.control.typing
    }
    function close() {
        msg = null
        picking = false
    }
    // Ours again is taking it back: an empty emoji.
    function react(emoji) {
        var e = emoji == msg.myReaction ? "" : emoji
        if (e != "") {
            emojis.use(emoji)
        }
        if (!engine.request("msg.react", {"chat": jid, "id": msg.id, "emoji": e})) {
            notSent.show()
        }
        close()
    }
    // A toast: who voted for a poll's option, a vote that didn't go.
    function say(text) {
        whoToast.body = text
        whoToast.show()
    }
    property string failedCmd: engine.failure.cmd || ""
    onFailedCmdChanged: {
        if (failedCmd == "poll.vote") {
            say(qsTr("Vote not sent"))
        } else if (failedCmd == "poll.create") {
            say(qsTr("Poll not sent"))
        }
    }
    onPickingChanged: {
        if (!picking) {
            if (pickerSlot.control) {
                pickerSlot.control.endSearch()
            }
            return
        }
        // ponytail: a second picker instance beside the composer's, made only when ＋ is used; share the page's if the memory (the engine is capped
        // near 30 MB) or the first open's time shows on the Q10.
        pickerSlot.delegateActive = true
        emojis.refresh()
    }
    onCreationCompleted: {
        var all = ["👍", "❤️", "😂", "😮", "😢", "🙏"]
        var made = []
        for (var i = 0; i < all.length; i++) {
            var c = cellDef.createObject()
            c.emoji = all[i]
            c.tapped.connect(bar.react)
            row.insert(i, c)
            made.push(c)
        }
        cells = made
    }
    attachedObjects: [
        ComponentDefinition {
            id: cellDef
            // A touch target the size of an action column (9 du). This and the bar's two buttons are reached by the Classic's trackpad:
            // FocusPolicy.Key, not KeyAndTouch, so a touch leaves the focus (the composer's keyboard) where it is.
            Container {
                id: cell
                property string emoji
                property alias mine: underline.visible
                signal tapped(string emoji)
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: zoom * ui.du(9)
                preferredHeight: zoom * ui.du(9)
                layout: DockLayout {
                }
                focusPolicy: FocusPolicy.Key
                background: cell.focused ? Color.create(nav.pressColor) : Color.Transparent
                gestureHandlers: TapHandler {
                    onTapped: cell.tapped(cell.emoji)
                }
                keyListeners: KeyListener {
                    onKeyReleased: {
                        if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                            cell.tapped(cell.emoji)
                        }
                    }
                }
                Label {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    text: cell.emoji
                    textFormat: TextFormat.Plain
                    textStyle.base: nav.emojiStyle
                    textStyle.fontSize: FontSize.PercentageValue
                    textStyle.fontSizeValue: Math.round(nav.bodySize * 1.3)
                }
                Container {
                    id: underline
                    visible: false
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Bottom
                    bottomMargin: zoom * ui.du(1)
                    preferredWidth: zoom * ui.du(5)
                    preferredHeight: ui.px(2)
                    background: ui.palette.primary
                }
            }
        },
        SystemToast {
            id: notSent
            body: qsTr("Not sent: HyperBerry is reconnecting. Try again in a moment.")
        },
        SystemToast {
            id: whoToast
        }
    ]
    // The row alone is grey: the full picker under it sits on the page, as the composer's does.
    Container {
        id: row
        horizontalAlignment: HorizontalAlignment.Fill
        background: ui.palette.plain
        leftPadding: zoom * ui.du(1.5)
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        // The six emoji are inserted before these two.
        Container {
            id: plusBtn
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: zoom * ui.du(9)
            preferredHeight: zoom * ui.du(9)
            layout: DockLayout {
            }
            focusPolicy: FocusPolicy.Key
            background: plusBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
            gestureHandlers: TapHandler {
                onTapped: bar.picking = !bar.picking
            }
            keyListeners: KeyListener {
                onKeyReleased: {
                    if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                        bar.picking = !bar.picking
                    }
                }
            }
            Label {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                text: "＋"
                textFormat: TextFormat.Plain
                textStyle.color: ui.palette.secondaryTextOnPlain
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
    ControlDelegate {
        id: pickerSlot
        source: "EmojiPicker.qml"
        delegateActive: false
        visible: bar.picking
        horizontalAlignment: HorizontalAlignment.Fill
        onControlChanged: {
            if (control) {
                control.picked.connect(bar.react)
            }
        }
    }
}
