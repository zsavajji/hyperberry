import bb.cascades 1.4

// The story viewer's square icon button: lit while the Classic's trackpad is on it, and a tap or a click (Enter) emits clicked().
Container {
    id: button
    property alias imageSource: icon.imageSource
    property alias filterColor: icon.filterColor
    property alias iconOpacity: icon.opacity
    // In du.
    property real iconSize: 5.5
    signal clicked()
    verticalAlignment: VerticalAlignment.Center
    preferredWidth: zoom * ui.du(10)
    preferredHeight: zoom * ui.du(10)
    layout: DockLayout {}
    focusPolicy: FocusPolicy.KeyAndTouch
    background: button.focused ? Color.create("#33ffffff") : Color.Transparent
    ImageView {
        id: icon
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: zoom * ui.du(button.iconSize)
        preferredHeight: zoom * ui.du(button.iconSize)
        filterColor: Color.White
    }
    gestureHandlers: TapHandler {
        onTapped: button.clicked()
    }
    keyListeners: KeyListener {
        onKeyReleased: {
            if (event.key == 13 || event.key == 10) {
                button.clicked()
            }
        }
    }
}
