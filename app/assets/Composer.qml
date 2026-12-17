import bb.cascades 1.4
import bb.system 1.2

// The chat's own composer row: Emoji | field | Attach | Send | ⋮. The system TextInputActionItem has no layout control and takes no text
// style, so emoji past Unicode 6 were boxes while typing.
// Enter submits whatever the page makes of it and the field keeps the focus. The Q10 has no on-screen submit key, so Send is the touch path,
// and Record while the field is empty: a tap starts, the next one sends. The phone's own send and delete icons are read at run time, not shipped.
// The four buttons are reached by the Classic's trackpad: FocusPolicy.Key, not KeyAndTouch, since a touch that took the focus would drop the
// field's (and the keyboard with it, see the field's focusRetentionPolicyFlags). A focused one is lit as the pressed colour, and a click
// (Enter) does what a tap does. On a channel (readOnly) the three dimmed ones take no focus.
Container {
    id: bar
    property alias field: field
    property bool mic
    property bool recording
    // A channel (chat.kind == 3): nothing to write, only the menu.
    property bool readOnly
    signal emoji
    signal discard
    signal attach
    signal send
    signal submitted
    // Forwarded: field.text notifies only when committed (as SearchBar's field), this follows the keys.
    signal changing(string text)
    signal menu
    // On the Classic the row is a fifth bigger, text and icons: it is the Q10's 720 x 720 at 8 px a du, not 9, which is how it is told from the
    // Q10 here. The other phones keep 1.
    // ponytail: the 72 and 81 px icons are scaled up on the Passport; draw them at 2x if they look soft.
    property real big: screenWidth == 720 && screenHeight == 720 && ui.du(1) < 9 ? 1.2 : 1
    horizontalAlignment: HorizontalAlignment.Fill
    attachedObjects: SystemToast {
        id: longPressToast
        function showAction(label) {
            body = qsTr("Test action: %1").arg(label)
            show()
        }
    }
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        preferredHeight: ui.px(1)
        minHeight: ui.px(1)
        background: Color.Gray
    }
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        background: Color.create(settings.theme == 1 ? "#f0f0f0" : "#282828")
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Container {
            id: emojiBtn
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: zoom * ui.du(9 * bar.big)
            minHeight: zoom * ui.du(9 * bar.big)
            opacity: bar.readOnly ? 0.4 : 1
            layout: DockLayout {}
            focusPolicy: bar.readOnly ? FocusPolicy.None : FocusPolicy.Key
            background: emojiBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
            gestureHandlers: TapHandler {
                onTapped: if (!bar.readOnly) bar.recording ? bar.discard() : bar.emoji()
            }
            keyListeners: KeyListener {
                onKeyReleased: {
                    if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                        if (!bar.readOnly) bar.recording ? bar.discard() : bar.emoji()
                    }
                }
            }
            ImageView {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: zoom * ui.du(8 * bar.big)
                preferredHeight: zoom * ui.du(8 * bar.big)
                scalingMethod: ScalingMethod.AspectFit
                imageSource: bar.recording ? "file:///usr/share/icons/bb_action_delete.png"
                                           : "asset:///images/emoji.png"
                filterColor: ui.palette.textOnPlain
            }
        }
        Container {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            verticalAlignment: VerticalAlignment.Fill
            background: Color.create(settings.theme == 1 ? "#ffffff" : "#000000")
            topPadding: zoom * ui.du(0.5)
            bottomPadding: zoom * ui.du(0.5)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            TextArea {
                id: field
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                verticalAlignment: VerticalAlignment.Center
                hintText: qsTr("Message")
                textFormat: TextFormat.Plain
                textStyle.base: nav.emojiStyle
                textStyle.fontSize: FontSize.PercentageValue
                textStyle.fontSizeValue: (100 * bar.big) * zoom
                // Our colour, not the theme's: with no field background the selection blue goes navy over the black box and the theme drew the selected
                // text dark on it.
                textStyle.color: ui.palette.textOnPlain
                backgroundVisible: false
                focusHighlightEnabled: false
                // A tap on Send, Attach or Emoji (FocusPolicy.Key: a touch doesn't focus them) leaves the focus here, so the next key
                // still goes through the input method (bb10-pitfalls).
                focusRetentionPolicyFlags: FocusRetentionPolicy.LoseToFocusable
                enabled: !bar.readOnly
                autoSize.maxLineCount: 5
                input {
                    submitKey: SubmitKey.Send
                    submitKeyFocusBehavior: SubmitKeyFocusBehavior.Keep
                    onSubmitted: bar.submitted()
                }
                onTextChanging: bar.changing(text)
                onFocusedChanged: if (focused) textMenu.watch(field)
                // Try the native long-press side menu alongside the floating selection menu.
                contextActions: [
                    ActionSet {
                        ActionItem {
                            id: testAttach
                            title: qsTr("Attach")
                            imageSource: "asset:///images/attach_action.png"
                            onTriggered: longPressToast.showAction(testAttach.title)
                        }
                        ActionItem {
                            id: testDeleteAll
                            title: qsTr("Delete all text")
                            imageSource: "file:///usr/share/icons/bb_action_delete.png"
                            onTriggered: longPressToast.showAction(testDeleteAll.title)
                        }
                    }
                ]
            }
            Container {
                id: attachBtn
                verticalAlignment: VerticalAlignment.Bottom
                preferredWidth: zoom * ui.du(8 * bar.big)
                minHeight: zoom * ui.du(8 * bar.big)
                opacity: bar.readOnly ? 0.4 : 1
                layout: DockLayout {}
                focusPolicy: bar.readOnly ? FocusPolicy.None : FocusPolicy.Key
                background: attachBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
                gestureHandlers: TapHandler {
                    onTapped: if (!bar.readOnly) bar.attach()
                }
                keyListeners: KeyListener {
                    onKeyReleased: {
                        if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                            if (!bar.readOnly) bar.attach()
                        }
                    }
                }
                ImageView {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(6 * bar.big)
                    preferredHeight: zoom * ui.du(6 * bar.big)
                    scalingMethod: ScalingMethod.AspectFit
                    imageSource: "asset:///images/attach_action.png"
                    filterColor: ui.palette.textOnPlain
                }
            }
            Container {
                id: sendBtn
                verticalAlignment: VerticalAlignment.Bottom
                preferredWidth: zoom * ui.du(8 * bar.big)
                minHeight: zoom * ui.du(8 * bar.big)
                opacity: bar.readOnly ? 0.4 : 1
                layout: DockLayout {}
                focusPolicy: bar.readOnly ? FocusPolicy.None : FocusPolicy.Key
                background: sendBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
                gestureHandlers: TapHandler {
                    onTapped: if (!bar.readOnly) bar.send()
                }
                keyListeners: KeyListener {
                    onKeyReleased: {
                        if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                            if (!bar.readOnly) bar.send()
                        }
                    }
                }
                ImageView {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: zoom * ui.du(6 * bar.big)
                    preferredHeight: zoom * ui.du(6 * bar.big)
                    scalingMethod: ScalingMethod.AspectFit
                    imageSource: bar.mic ? "asset:///images/record.png"
                                         : "file:///usr/share/icons/bb_action_sendtextmessage.png"
                    filterColor: ui.palette.textOnPlain
                }
            }
        }
        // Always live: a channel needs it too.
        Container {
            id: menuBtn
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: zoom * ui.du(9 * bar.big)
            minHeight: zoom * ui.du(9 * bar.big)
            layout: DockLayout {}
            focusPolicy: FocusPolicy.Key
            background: menuBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
            gestureHandlers: TapHandler {
                onTapped: bar.menu()
            }
            keyListeners: KeyListener {
                onKeyReleased: {
                    if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                        bar.menu()
                    }
                }
            }
            ImageView {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: zoom * ui.du(6 * bar.big)
                preferredHeight: zoom * ui.du(6 * bar.big)
                scalingMethod: ScalingMethod.AspectFit
                imageSource: "asset:///images/overflow_action.png"
                filterColor: ui.palette.textOnPlain
            }
        }
    }
}
