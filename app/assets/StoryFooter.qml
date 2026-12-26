import bb.cascades 1.4

// The story viewer's bottom block: the caption, the emoji picker, the reply row (field, emoji, heart) and, for our own stories, the viewers button.
Container {
    id: footer
    property variant story: ({})
    property bool own
    property bool picking
    property bool hearted
    property int views
    // The caption scrolls past this height.
    property real captionMax
    property alias reply: replyField
    property alias picker: pickerSlot
    signal captionTapped(real x)
    signal replySubmitted()
    signal replyFocusMoved()
    signal emojiToggled()
    signal heartTapped()
    signal viewersTapped()
    signal emojiPicked(string emoji)
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Bottom
    onPickingChanged: {
        if (!picking && pickerSlot.control) {
            pickerSlot.control.endSearch()
        }
    }
    function pick(emoji) {
        footer.emojiPicked(emoji)
    }
    Container {
        visible: (footer.story.kind == 1 || footer.story.kind == 2) && !!footer.story.text && !footer.picking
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
            preferredHeight: capFrame.layoutFrame.height > 0 ? Math.min(capFrame.layoutFrame.height, footer.captionMax) : footer.captionMax
            Label {
                horizontalAlignment: HorizontalAlignment.Fill
                multiline: true
                text: emojis.drawable(footer.story.text ? footer.story.text : "")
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
            onTapped: footer.captionTapped(event.x)
        }
    }
    // On a ground of its own: over a story the picker would otherwise be emoji on a picture.
    Container {
        visible: footer.picking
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
                    control.picked.connect(footer.pick)
                }
            }
        }
    }
    Container {
        visible: !footer.own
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
            id: replyField
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            hintText: qsTr("Reply")
            input.submitKey: SubmitKey.Send
            input.onSubmitted: footer.replySubmitted()
            onFocusedChanged: footer.replyFocusMoved()
        }
        // The five buttons here and in the header (emoji, heart, viewers, Back, delete) are reached by the Classic's trackpad: lit with a pale
        // veil, and a click (Enter) does what a tap does. The emoji and the heart sit beside the Reply field, so they are FocusPolicy.Key: a
        // touch leaves the focus (and the keyboard) in the field.
        StoryIconButton {
            focusPolicy: FocusPolicy.Key
            imageSource: "asset:///images/emoji.png"
            filterColor: footer.picking ? ui.palette.primary : Color.White
            iconOpacity: footer.picking ? 1.0 : 0.75
            onClicked: footer.emojiToggled()
        }
        StoryIconButton {
            focusPolicy: FocusPolicy.Key
            imageSource: "asset:///images/heart.png"
            filterColor: footer.hearted ? Color.create("#E53935") : Color.White
            iconOpacity: footer.hearted ? 1.0 : 0.75
            onClicked: footer.heartTapped()
        }
    }
    Container {
        id: viewersBtn
        visible: footer.own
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
                text: "" + footer.views
                textFormat: TextFormat.Plain
                textStyle.fontSize: FontSize.PercentageValue
                textStyle.fontSizeValue: nav.bodySize
                textStyle.color: Color.White
            }
        }
        gestureHandlers: TapHandler {
            onTapped: footer.viewersTapped()
        }
        keyListeners: KeyListener {
            onKeyReleased: {
                if (event.key == 13 || event.key == 10) {
                    footer.viewersTapped()
                }
            }
        }
    }
}
