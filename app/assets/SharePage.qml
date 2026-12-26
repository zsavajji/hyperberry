import bb.cascades 1.4

// Where a file or text shared to the app goes: a tap on a chat opens it with the file staged and the text in the composer (main.qml's
// shareTo). Back drops the share. share is OpenRequests.shared's {path, text}, set right after createObject().
Page {
    id: page
    property variant share
    // Messages to forward, {chat, ids}, instead of a share: a tap sends them to the chat.
    property variant forward
    // The list has the archived chats too; it is read again whenever the chat list is, while this page is open.
    property int chatsRevision: chats.revision
    onChatsRevisionChanged: allChats.reload()
    onCreationCompleted: allChats.reload()
    titleBar: TitleBar {
        title: page.forward ? qsTr("Forward to") : qsTr("Send to")
        scrollBehavior: TitleBarScrollBehavior.Sticky
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ChatList {
            dataModel: allChats
            emojiStyle: nav.emojiStyle
            bodySize: nav.bodySize
            smallSize: nav.smallSize
            onChatTapped: page.forward ? nav.forwardTo(chat, page.forward) : nav.shareTo(chat, page.share)
        }
    }
}
