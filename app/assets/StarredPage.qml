import bb.cascades 1.4

// The starred messages (the phone's and ours), newest first, from chats.starred(). A tap opens the chat at that message, and Back comes here.
// ponytail: a star that arrives while this page is on top shows when it is uncovered next; refill on msgsChanged if that matters.
Page {
    id: page
    property int count: 0
    attachedObjects: [
        ArrayDataModel {
            id: rows
        },
        ComponentDefinition {
            id: chatDef
            source: "ChatPage.qml"
        }
    ]
    titleBar: TitleBar {
        title: qsTr("Starred messages")
        scrollBehavior: TitleBarScrollBehavior.Sticky
    }
    function fill() {
        var list = chats.starred()
        rows.clear()
        if (list.length > 0) {
            rows.append(list)
        }
        page.count = list.length
    }
    function uncovered() {
        page.fill()
    }
    // The chat's messages come a moment later; the page jumps to the message when they are in (ChatPage.jump).
    function openMessage(row) {
        var chat = chats.chat(row.chat)
        if (!chat.jid) {
            return
        }
        var chatPage = chatDef.createObject()
        chatPage.chat = chat
        nav.push(chatPage)
        chatPage.jump(row.id)
    }
    onCreationCompleted: page.fill()
    Container {
        background: nav.pageBackground
        layout: DockLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ListView {
            property variant emojiStyle: nav.emojiStyle
            function drawable(text) {
                return emojis.drawable(text)
            }
            property int bodySize: nav.bodySize
            property int smallSize: nav.smallSize
            property string pressColor: nav.pressColor
            property real rowZoom: zoom // the rows' zoom (list items can't see context properties)
            property variant lineColor: nav.lineColor
            dataModel: rows
            onTriggered: page.openMessage(rows.data(indexPath))
            listItemComponents: ListItemComponent {
                type: ""
                Container {
                    id: row
                    property real zoom: row.ListItem.view.rowZoom
                    horizontalAlignment: HorizontalAlignment.Fill
                    background: row.ListItem.active ? Color.create(row.ListItem.view.pressColor) : Color.Transparent
                    Container {
                        horizontalAlignment: HorizontalAlignment.Fill
                        leftPadding: zoom * ui.du(1.5)
                        rightPadding: zoom * ui.du(1.5)
                        topPadding: zoom * ui.du(1)
                        bottomPadding: zoom * ui.du(1)
                        Container {
                            horizontalAlignment: HorizontalAlignment.Fill
                            layout: StackLayout {
                                orientation: LayoutOrientation.LeftToRight
                            }
                            Label {
                                verticalAlignment: VerticalAlignment.Center
                                layoutProperties: StackLayoutProperties {
                                    spaceQuota: 1
                                }
                                text: row.ListItem.view.drawable(ListItemData.sender ? ListItemData.chatName + " · " + ListItemData.sender : ListItemData.chatName)
                                textFormat: TextFormat.Plain
                                textStyle.base: row.ListItem.view.emojiStyle
                                textStyle.fontSize: FontSize.PercentageValue
                                textStyle.fontSizeValue: row.ListItem.view.bodySize
                            }
                            Label {
                                verticalAlignment: VerticalAlignment.Center
                                leftMargin: zoom * ui.du(1)
                                text: ListItemData.time
                                textFormat: TextFormat.Plain
                                textStyle.fontSize: FontSize.PercentageValue
                                textStyle.fontSizeValue: row.ListItem.view.smallSize
                                textStyle.color: ui.palette.secondaryTextOnPlain
                            }
                        }
                        Label {
                            text: row.ListItem.view.drawable(ListItemData.text)
                            textFormat: TextFormat.Plain
                            textStyle.base: row.ListItem.view.emojiStyle
                            textStyle.fontSize: FontSize.PercentageValue
                            textStyle.fontSizeValue: row.ListItem.view.smallSize
                            textStyle.color: ui.palette.secondaryTextOnPlain
                        }
                    }
                    Container {
                        horizontalAlignment: HorizontalAlignment.Fill
                        preferredHeight: ui.px(2)
                        background: row.ListItem.view.lineColor
                    }
                }
            }
        }
        Label {
            visible: page.count == 0
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            textStyle.color: ui.palette.secondaryTextOnPlain
            text: qsTr("No starred messages")
        }
    }
}
