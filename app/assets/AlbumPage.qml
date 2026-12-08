import bb.cascades 1.4

// members are the album's messages' maps, oldest first; view is the chat page's list, whose openMedia opens one. Both are set right after createObject().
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
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ListView {
            id: grid
            function open(msg) {
                page.view.openMedia(msg)
            }
            property string loadingId: page.view ? page.view.mediaLoadingId : ""
            property variant pageBackground: nav.pageBackground
            property real rowZoom: zoom // the rows' zoom (list items can't see context properties)
            dataModel: ArrayDataModel {
                id: album
            }
            layout: GridListLayout {
                columnCount: 2
                cellAspectRatio: 1
            }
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
