import bb.cascades 1.4

// Where a file or text shared to the app goes: a tap on a chat opens it with the file staged and the text in the composer (main.qml's
// shareTo). Back drops the share. share is OpenRequests.shared's {path, text}, set right after createObject().
Page {
    id: page
    property variant share
    // A message to forward, {chat, id}, instead of a share: a tap sends it to the chat.
    property variant forward
    titleBar: TitleBar {
        title: page.forward ? qsTr("Forward to") : qsTr("Send to")
        scrollBehavior: TitleBarScrollBehavior.Sticky
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ChatList {
            dataModel: chats
            emojiStyle: nav.emojiStyle
            bodySize: nav.bodySize
            smallSize: nav.smallSize
            onChatTapped: page.forward ? nav.forwardTo(chat, page.forward) : nav.shareTo(chat, page.share)
        }
    }
}
