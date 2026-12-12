import bb.cascades 1.4

// The chat page's button to the newest message, over the list's bottom right corner. The caller sets visible: the padding around the
// button would otherwise take the list's touches there. The Classic's trackpad reaches it: FocusPolicy.Key, not KeyAndTouch, so a touch
// leaves the focus (the composer's keyboard) where it is; a focused one is lit as the pressed colour, and a click (Enter) taps.
Container {
    id: jump
    signal tapped()
    horizontalAlignment: HorizontalAlignment.Right
    verticalAlignment: VerticalAlignment.Bottom
    rightPadding: ui.px(5)
    bottomPadding: ui.px(5)
    Container {
        id: btn
        preferredWidth: zoom * ui.du(11)
        preferredHeight: zoom * ui.du(11)
        layout: DockLayout {}
        focusPolicy: FocusPolicy.Key
        // Their card's colour on Bright, the theme's plain on Dark: it shows on the page and on our green cards.
        background: Color.create(btn.focused ? nav.pressColor : settings.theme == 1 ? "#E4E4E4" : "#323232")
        gestureHandlers: TapHandler {
            onTapped: jump.tapped()
        }
        keyListeners: KeyListener {
            onKeyReleased: {
                if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                    jump.tapped()
                }
            }
        }
        ImageView {
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: zoom * ui.du(5)
            preferredHeight: zoom * ui.du(5)
            imageSource: "asset:///images/bottom.png"
            filterColor: ui.palette.textOnPlain
        }
    }
}
