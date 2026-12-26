import bb.cascades 1.4

// The story viewer's top bar: the progress segments, Back, the poster's picture, name and time, and delete for our own stories.
Container {
    id: header
    property variant poster: ({})
    property string time
    property bool own
    // The page adds its segments here and clears them.
    property alias segments: bar
    signal back()
    signal deleteRequested()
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
        StoryIconButton {
            imageSource: "asset:///images/back_action.png"
            iconSize: 5
            onClicked: header.back()
        }
        Container {
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: zoom * ui.du(6)
            preferredHeight: zoom * ui.du(6)
            background: Color.create(header.poster.color ? header.poster.color : "#087099")
            layout: DockLayout {}
            Label {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                text: header.poster.initials
                textFormat: TextFormat.Plain
                textStyle.base: nav.emojiStyle
                textStyle.fontSize: FontSize.PercentageValue
                textStyle.fontSizeValue: 100 * zoom
                textStyle.color: Color.White
            }
            ImageView {
                visible: !!header.poster.photo
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                imageSource: header.poster.photo ? "file://" + header.poster.photo : ""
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
                text: emojis.drawable(header.poster.name)
                textFormat: TextFormat.Plain
                textStyle.base: nav.emojiStyle
                textStyle.fontSize: FontSize.PercentageValue
                textStyle.fontSizeValue: nav.bodySize
                textStyle.color: Color.White
                bottomMargin: 0
            }
            Label {
                text: header.time
                textFormat: TextFormat.Plain
                textStyle.fontSize: FontSize.PercentageValue
                textStyle.fontSizeValue: nav.smallSize
                textStyle.color: Color.create("#CCCCCC")
                topMargin: 0
            }
        }
        StoryIconButton {
            visible: header.own
            imageSource: "asset:///images/delete_action.png"
            iconSize: 5
            onClicked: header.deleteRequested()
        }
    }
}
