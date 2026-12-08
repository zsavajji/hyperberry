import bb.cascades 1.4
import hyperberry 1.0

// The sticker page, opened from the emoji picker's Stickers button: Favourites then Recent in four columns, all of it StickerGrid in C++
// (StickerPicker holds the data). A tap on a sticker sends it and closes the page (the chat does both: picked); a long press previews it.
Page {
    id: page
    // A tap on a sticker, or Send in the preview: its hash, which sticker.send takes.
    signal picked(string hash)
    titleBar: TitleBar {
        title: qsTr("Stickers")
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        StickerGrid {
            link: engine
            pressColor: nav.pressColor
            onPicked: page.picked(hash)
        }
    }
}
