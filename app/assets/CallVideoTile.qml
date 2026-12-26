import bb.cascades 1.4

// One tile of a call's video: the native window CallVideo draws one sender's picture into, and over its foot the sender's name. The window
// sits under Cascades' hole, so neither this container nor the control may have a background; only the name's band has one, and it covers just
// the name. cell is x, y, width, height in the frame's px.
Container {
    id: tile
    property int index: 0
    property alias windowId: control.windowId
    property variant cell: [0, 0, 0, 0]
    property string name: ""
    signal tapped
    layoutProperties: AbsoluteLayoutProperties {
        positionX: tile.cell[0]
        positionY: tile.cell[1]
    }
    preferredWidth: cell[2]
    preferredHeight: cell[3]
    layout: DockLayout {}
    // The control is the tile's size and CallVideo crops the picture to its aspect (Screen's source viewport).
    ForeignWindowControl {
        id: control
        updatedProperties: WindowProperty.Size | WindowProperty.Position | WindowProperty.Visible
        // Shown while the people drawer is out too: hiding it turned the page black.
        visible: tile.visible
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        attachedObjects: LayoutUpdateHandler {
            onLayoutFrameChanged: {
                if (layoutFrame.width > 0 && layoutFrame.height > 0) {
                    callVideo.setTileViewSize(tile.index, layoutFrame.width, layoutFrame.height)
                }
            }
        }
    }
    Container {
        visible: tile.name != ""
        horizontalAlignment: HorizontalAlignment.Left
        verticalAlignment: VerticalAlignment.Bottom
        maxWidth: tile.cell[2]
        leftPadding: pxZoom * ui.px(8)
        rightPadding: pxZoom * ui.px(8)
        background: Color.create("#99000000")
        Label {
            multiline: false
            text: emojis.drawable(tile.name)
            textFormat: TextFormat.Plain
            textStyle.base: nav.emojiStyle
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: nav.smallSize
            textStyle.color: Color.White
        }
    }
    gestureHandlers: TapHandler {
        onTapped: tile.tapped()
    }
}
