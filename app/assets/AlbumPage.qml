import bb.cascades 1.4

// All of an album's photos and videos, two to a row (step 6.5g), from the card's "+N". members are
// the album's messages' maps, oldest first; view is the chat page's list, whose openMedia opens one
// (a photo in the viewer, pushed over this page, so Back returns here). Both are set right after
// createObject() (nav.showAlbum).
// Nothing here reads an id of the page that made it: it outlives that page's list items.
// ponytail: the page shows the album as it was when opened; reopen it to see a later change.
Page {
    id: page
    property variant view
    property variant members
    // One by one: append() with a whole array might take it as one item.
    onMembersChanged: {
        album.clear()
        for (var i = 0; i < members.length; i++) {
            album.append(members[i])
        }
    }
    titleBar: TitleBar {
        title: qsTr("Album")
    }
    Container {
        // The page colour the user picked (Settings > Appearance > Dark background).
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ListView {
            id: grid
            // The tiles reach the chat list through this page's list (ListItem.view).
            function open(msg) {
                page.view.openMedia(msg)
            }
            property string loadingId: page.view ? page.view.mediaLoadingId : ""
            // The page colour for the tiles, which see no nav (Settings > Appearance > Dark background).
            property variant pageBackground: nav.pageBackground
            property real rowZoom: zoom // the rows' zoom (list items can't see context properties)
            dataModel: ArrayDataModel {
                id: album
            }
            layout: GridListLayout {
                columnCount: 2
                cellAspectRatio: 1
            }
            // A tap, or the Classic's trackpad click, opens the member (the user, 2026-11-20).
            onTriggered: grid.open(album.data(indexPath))
            listItemComponents: [
                ListItemComponent {
                    AlbumTile {
                        id: cell
                        member: ListItemData
                        loadingId: cell.ListItem.view.loadingId
                        background: cell.ListItem.view.pageBackground
                    }
                }
            ]
        }
    }
}
