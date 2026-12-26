import bb.cascades 1.4

// An emoji's PNG in the picker's grids (the groups, the search). side: the picture's, px.
Container {
    id: cell
    property int side: 54
    property alias source: picture.imageSource
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill
    layout: DockLayout {}
    ImageView {
        id: picture
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        preferredWidth: ui.px(cell.side)
        preferredHeight: ui.px(cell.side)
        // An asset is otherwise read and decoded on the UI thread, a row of cells at a time as the grid scrolls.
        loadEffect: ImageViewLoadEffect.DefaultDeferred
    }
}
