import bb.cascades 1.4

// One square of an album: the member's thumbnail, and a play mark on a video. The size is set by the card or the grid. thumb is always an Image, empty without a thumbnail, so a recycled tile never keeps the previous row's picture.
// A tap is the grid's own `triggered`, which is also the Classic's trackpad click: a TapHandler here fired for a touch only.
Container {
    id: tile
    // Context properties aren't visible in a list item (AlbumPage's grid): the view hands zoom over.
    property real zoom: tile.ListItem.view.rowZoom
    property variant member
    property string more: ""
    property string loadingId: ""
    layout: DockLayout {
    }
    background: ui.palette.background
    ImageView {
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        image: tile.member.thumb
        scalingMethod: ScalingMethod.AspectFill
        loadEffect: ImageViewLoadEffect.None
    }
    ImageView {
        visible: tile.member.media == "video"
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: zoom * ui.du(6)
        preferredHeight: zoom * ui.du(6)
        imageSource: "asset:///images/play.png"
        opacity: 0.85
    }
    ActivityIndicator {
        visible: tile.loadingId == tile.member.id
        running: tile.loadingId == tile.member.id
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
    }
    Container {
        visible: tile.more != ""
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        background: Color.create("#99000000")
        layout: DockLayout {
        }
        Label {
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            text: tile.more
            textFormat: TextFormat.Plain
            textStyle.fontSize: FontSize.XXLarge
            textStyle.fontWeight: FontWeight.Bold
            textStyle.color: Color.White
        }
    }
}
