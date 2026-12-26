import bb.cascades 1.4

// One tile of the Stories grid (StoriesPage), in the look of a stock Active Frame without its bar. story is a row of StoriesModel; the view
// supplies the emoji style, the sizes and the press colour. A muted poster is dimmed.
Container {
    property variant story
    // The page's zoom and pxZoom, through the view: a list item reaches the view but not those context properties (ReferenceError). They
    // shadow the global names in this file.
    property real zoom: tile.ListItem.view.tileZoom
    property real pxZoom: tile.ListItem.view.tilePxZoom
    id: tile
    opacity: tile.story.muted ? 0.5 : 1.0
    layout: DockLayout {}
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill
    background: tile.story.kind == 0 ? Color.create(tile.story.bg) : Color.create("#1A1A1A")
    ImageView {
        visible: !!tile.story.tile
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        imageSource: tile.story.tile ? "file://" + tile.story.tile : ""
        scalingMethod: ScalingMethod.AspectFill
        loadEffect: ImageViewLoadEffect.None
    }
    Label {
        visible: tile.story.kind == 0
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        multiline: true
        text: tile.ListItem.view.drawable(tile.story.text)
        textFormat: TextFormat.Plain
        textStyle.base: tile.ListItem.view.emojiStyle
        textStyle.textAlign: TextAlign.Center
        textStyle.color: tile.story.fg ? Color.create(tile.story.fg) : Color.White // only a text story has fg
        textStyle.fontSize: FontSize.PercentageValue
        textStyle.fontSizeValue: tile.ListItem.view.smallSize
    }
    ImageView {
        visible: tile.story.kind == 2
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: zoom * ui.du(6)
        preferredHeight: zoom * ui.du(6)
        imageSource: "asset:///images/play.png"
        opacity: 0.85
    }
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Bottom
        background: Color.create(0.0, 0.0, 0.0, 0.55)
        leftPadding: zoom * ui.du(1)
        rightPadding: zoom * ui.du(1)
        topPadding: zoom * ui.du(0.6)
        bottomPadding: zoom * ui.du(0.6)
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Label {
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            text: tile.ListItem.view.drawable(tile.story.name)
            textFormat: TextFormat.Plain
            textStyle.base: tile.ListItem.view.emojiStyle
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: tile.ListItem.view.smallSize
            textStyle.color: Color.White
        }
        Label {
            verticalAlignment: VerticalAlignment.Center
            leftMargin: zoom * ui.du(1)
            text: tile.story.time
            textFormat: TextFormat.Plain
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: tile.ListItem.view.smallSize
            textStyle.color: Color.create("#CCCCCC")
        }
    }
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        layout: DockLayout {}
        leftPadding: zoom * ui.du(0.8)
        topPadding: zoom * ui.du(0.8)
        rightPadding: zoom * ui.du(0.8)
        Container {
            horizontalAlignment: HorizontalAlignment.Left
            verticalAlignment: VerticalAlignment.Top
            leftPadding: pxZoom * ui.px(3)
            topPadding: pxZoom * ui.px(3)
            rightPadding: pxZoom * ui.px(3)
            bottomPadding: pxZoom * ui.px(3)
            background: tile.story.unseen > 0 ? ui.palette.primary : Color.create("#7D7D7D")
            Container {
                preferredWidth: zoom * ui.du(6)
                preferredHeight: zoom * ui.du(6)
                background: Color.create(tile.story.color)
                layout: DockLayout {}
                Label {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    text: tile.story.initials
                    textFormat: TextFormat.Plain
                    textStyle.base: tile.ListItem.view.emojiStyle
                    textStyle.fontSize: FontSize.PercentageValue
                    textStyle.fontSizeValue: 100 * zoom
                    textStyle.color: Color.White
                }
                ImageView {
                    visible: !!tile.story.photo
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Fill
                    imageSource: tile.story.photo ? "file://" + tile.story.photo : ""
                    scalingMethod: ScalingMethod.AspectFill
                    loadEffect: ImageViewLoadEffect.None
                }
            }
        }
        Container {
            visible: tile.story.unseen > 0
            horizontalAlignment: HorizontalAlignment.Right
            verticalAlignment: VerticalAlignment.Top
            minWidth: zoom * ui.du(3.4)
            minHeight: zoom * ui.du(3.4)
            leftPadding: zoom * ui.du(0.8)
            rightPadding: zoom * ui.du(0.8)
            background: ui.palette.primary
            layout: DockLayout {}
            Label {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                text: tile.story.unseen
                textStyle.fontSize: FontSize.PercentageValue
                textStyle.fontSizeValue: tile.ListItem.view.smallSize
                textStyle.color: Color.White
            }
        }
    }
    Container {
        visible: tile.ListItem.active
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        background: Color.create(1.0, 1.0, 1.0, 0.18)
    }
}
