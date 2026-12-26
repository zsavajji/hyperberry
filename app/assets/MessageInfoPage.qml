import bb.cascades 1.4

// Who reacted to a message (reactions), or when ours was sent, delivered and read: by whom, in a group.
Page {
    id: page
    property variant view // the chat's MessageList: openPerson opens a person's page
    property string chat
    property string msgId
    property bool reactions: false
    property int count: 0
    property string shown: ""
    function load(list, id, reactions) {
        page.view = list
        page.chat = list.jid
        page.msgId = id
        page.reactions = reactions
        page.fill()
    }
    // ponytail: a change clears and fills the list, which takes it back to the top; replace rows in place if a long list jumps.
    function fill() {
        var rows = page.reactions ? chats.reactors(page.chat, page.msgId) : chats.receipts(page.chat, page.msgId)
        var now = JSON.stringify(rows)
        if (now == page.shown) {
            return
        }
        page.shown = now
        people.clear()
        if (rows.length > 0) {
            people.append(rows)
        }
        page.count = rows.length
    }
    function changed(chat, ids) {
        if (chat == page.chat) {
            page.fill()
        }
    }
    onCreationCompleted: {
        // Not a Connections: Cascades' QML has none.
        engine.msgsChanged.connect(page.changed)
    }
    titleBar: TitleBar {
        title: page.reactions ? qsTr("Reactions (%1)").arg(page.count) : qsTr("Message info")
    }
    attachedObjects: [
        ArrayDataModel {
            id: people
        }
    ]
    Container {
        background: nav.pageBackground
        layout: DockLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ListView {
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            property variant emojiStyle: nav.emojiStyle
            function drawable(text) {
                return emojis.drawable(text)
            }
            property int bodySize: nav.bodySize
            property int smallSize: nav.smallSize
            property real rowZoom: zoom // ContactRow's zoom and Compact (list items can't see context properties)
            property bool rowCompact: settings.compact
            property string pressColor: nav.pressColor
            property variant lineColor: nav.lineColor
            dataModel: people
            function itemType(data, indexPath) {
                return data.line ? "line" : "person"
            }
            onTriggered: {
                var row = dataModel.data(indexPath)
                if (row.jid) { // not a line, not us
                    page.view.openPerson(row.jid, row.name)
                }
            }
            listItemComponents: [
                ListItemComponent {
                    type: "person"
                    ContactRow {
                        contact: ListItemData
                    }
                },
                // "Read, 12:25", or the heading of the people under it.
                ListItemComponent {
                    type: "line"
                    Container {
                        id: line
                        property real zoom: line.ListItem.view.rowZoom
                        horizontalAlignment: HorizontalAlignment.Fill
                        topPadding: zoom * ui.du(1.5)
                        bottomPadding: zoom * ui.du(1.5)
                        leftPadding: zoom * ui.du(1.5)
                        rightPadding: zoom * ui.du(1.5)
                        layout: StackLayout {
                            orientation: LayoutOrientation.LeftToRight
                        }
                        Label {
                            verticalAlignment: VerticalAlignment.Center
                            layoutProperties: StackLayoutProperties {
                                spaceQuota: 1
                            }
                            text: ListItemData.line
                            textFormat: TextFormat.Plain
                            textStyle.fontSize: FontSize.PercentageValue
                            textStyle.fontSizeValue: line.ListItem.view.bodySize
                            textStyle.color: ui.palette.primary
                        }
                        Label {
                            verticalAlignment: VerticalAlignment.Center
                            text: ListItemData.time
                            textFormat: TextFormat.Plain
                            textStyle.fontSize: FontSize.PercentageValue
                            textStyle.fontSizeValue: line.ListItem.view.bodySize
                        }
                    }
                }
            ]
        }
        Label {
            visible: page.count == 0
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            textStyle.color: ui.palette.secondaryTextOnPlain
            text: page.reactions ? qsTr("No reactions") : qsTr("Not sent yet")
        }
    }
}
