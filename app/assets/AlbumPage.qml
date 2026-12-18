import bb.cascades 1.4

// members are the album's messages' maps, oldest first; view is the chat page's list, whose openMedia opens one. Both are set right after createObject().
// Nothing here reads an id of the page that made it: it outlives that page's list items.
// The membership is a snapshot. Individual previews can finish while the grid is open.
Page {
    id: page
    property variant view
    property variant members
    onViewChanged: {
        if (view) view.chatCtl.messages.albumPreview.connect(page.preview)
    }
    function preview(member) {
        for (var i = 0; i < album.size(); ++i) {
            if (album.value(i).id == member.id) {
                album.replace(i, member)
                return
            }
        }
    }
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
            function resolve(member) {
                if (!member || !page.view) return member
                var current = page.view.chatCtl.messages.albumMember(member.id)
                return current.id ? current : member
            }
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
                        member: cell.ListItem.view.resolve(ListItemData)
                        loadingId: cell.ListItem.view.loadingId
                        background: cell.ListItem.view.pageBackground
                    }
                }
            ]
        }
    }
}
