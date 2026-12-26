import bb.cascades 1.4
import bb.system 1.2

Page {
    id: page
    property variant picker
    property variant groupPage
    // The filter field is over the list: the letter shortcuts are off meanwhile, or they would eat the letters typed into it.
    property bool searching: false
    // A search just ended: the list goes back to its top. The rows returning keep the shown one in place (Moves.h), which left the list
    // wherever the found chat is. They return after closeSearch, from the reader's thread, hence the revision; with a chat over the page, the
    // list stays on top for each change (a message sent moves its chat up) until the page is back.
    property bool toTop: false
    // Whether the field has text, set from textChanging: its text property may lag until it is committed.
    property bool filtered: false
    property int revision: chats.revision
    onRevisionChanged: {
        if (toTop) {
            scrollToTop()
            toTop = nav.top != page
        }
    }
    attachedObjects: [
        ComponentDefinition {
            id: chatDef
            source: "ChatPage.qml"
        },
        ComponentDefinition {
            id: newChatDef
            source: "NewChatPage.qml"
        },
        ComponentDefinition {
            id: newGroupDef
            source: "NewGroupPage.qml"
        },
        SystemToast {
            id: groupRefused
        },
        ComponentDefinition {
            id: archivedDef
            source: "ArchivedPage.qml"
        },
        ComponentDefinition {
            id: starredDef
            source: "StarredPage.qml"
        },
        ComponentDefinition {
            id: channelsDef
            source: "ChannelsPage.qml"
        }
    ]
    actions: [
        // The on-bar actions take the sides in the order they are declared.
        ActionItem {
            title: qsTr("Search")
            imageSource: "asset:///images/search.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            shortcuts: SystemShortcut {
                type: SystemShortcuts.Search
                enabled: !page.searching
            }
            onTriggered: page.toggleSearch()
        },
        ActionItem {
            title: qsTr("New chat")
            // The stock Phone app's text message bubble; /usr/share/icons only has BBM's.
            imageSource: "asset:///images/message.png"
            ActionBar.placement: ActionBarPlacement.Signature
            shortcuts: SystemShortcut {
                type: SystemShortcuts.CreateNew
                enabled: !page.searching
            }
            onTriggered: page.newChat()
        },
        ActionItem {
            title: qsTr("New group")
            imageSource: "asset:///images/contacts_action.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.newGroup()
        },
        ActionItem {
            title: qsTr("Top")
            imageSource: "asset:///images/top.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            shortcuts: SystemShortcut {
                type: SystemShortcuts.JumpToTop
                enabled: !page.searching
            }
            onTriggered: page.scrollToTop()
        },
        ActionItem {
            title: qsTr("Bottom")
            imageSource: "asset:///images/bottom.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            shortcuts: SystemShortcut {
                type: SystemShortcuts.JumpToBottom
                enabled: !page.searching
            }
            onTriggered: list.scrollToPosition(ScrollPosition.End, ScrollAnimation.None)
        },
        ActionItem {
            title: qsTr("Archived")
            imageSource: "file:///usr/share/icons/bb_action_archive.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: nav.push(archivedDef.createObject())
        },
        ActionItem {
            title: qsTr("Starred messages")
            imageSource: "asset:///images/star_action.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: nav.push(starredDef.createObject())
        },
        ActionItem {
            title: qsTr("Channels")
            imageSource: "asset:///images/megaphone_action.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: nav.push(channelsDef.createObject())
        }
    ]
    // The Passport's keyboard scrolls the list (ChatList.qml): it takes the focus when the page is the top one, and again when the page that was
    // over it is gone (main.qml's onPopTransitionEnded), which may have kept it till then. Not while the filter field is open: Enter hands it the focus.
    function refocus() {
        if (screenWidth >= 1440 && !searching) list.requestFocus()
    }
    function uncovered() {
        if (toTop) {
            toTop = false
            scrollToTop()
        }
        refocus()
    }
    function scrollToTop() {
        list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.None)
    }
    function openChat(chat) {
        var chatPage = chatDef.createObject()
        chatPage.chat = chat
        nav.push(chatPage)
        chatPage.focusComposer()
        return chatPage
    }
    function toggleSearch() {
        if (!searching) {
            searching = true
            search.requestFocus()
        } else if (search.text == "") {
            closeSearch()
        } else {
            search.requestFocus()
        }
    }
    function closeSearch() {
        toTop = filtered
        search.text = ""
        chats.setFilter("")
        filtered = false
        searching = false
    }
    function newChat() {
        picker = newChatDef.createObject()
        picker.picked.connect(page.chatPicked)
        nav.push(picker)
        picker.focusSearch()
        // The rows on a contact's page in the phone's Contacts, offered once; later only Settings > Data and storage does.
        if (memPatch.rowsOffered && memPatch.rootAvailable && !memPatch.busy && !settings.rowsPatchAsked) {
            settings.rowsPatchAsked = true
            nav.askRows()
        }
    }
    function chatPicked(chat) {
        openChat(chat)
        // destroy() is deferred, so destroying the page whose signal is running is safe.
        var old = picker
        picker = null
        nav.remove(old)
        old.destroy()
    }
    function newGroup() {
        groupPage = newGroupDef.createObject()
        groupPage.created.connect(page.groupCreated)
        nav.push(groupPage)
        groupPage.focusName()
    }
    function groupCreated(jid, refused) {
        // The engine has the chat in chats.db before it replies, so main.qml opens it.
        var old = groupPage
        groupPage = null
        nav.remove(old)
        old.destroy()
        nav.openRequested(jid)
        if (refused > 0) {
            groupRefused.body = qsTr("%n couldn't be added: their privacy settings don't allow it. Invite them with the group's link from your main phone.", "", refused)
            groupRefused.show()
        }
    }
    titleBar: TitleBar {
        title: engine.connected && engine.conn == "ready" ? qsTr("Chats") : qsTr("Connecting…")
        // Sticky: a bar that scrolls away resizes the list on every frame, and laying out rows that hold several of our font's emoji again each
        // frame made scrolling lag.
        scrollBehavior: TitleBarScrollBehavior.Sticky
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        // The Q10 has no Escape, and the menu's Search was the only other way out: hence the ✕.
        Container {
            visible: page.searching
            horizontalAlignment: HorizontalAlignment.Fill
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            // The wrapper carries Bright's field fill (nav.fieldColor); Dark keeps the system box.
            Container {
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                background: nav.fieldColor
                leftPadding: settings.theme == 1 ? zoom * ui.du(1) : 0
                TextField {
                    id: search
                    horizontalAlignment: HorizontalAlignment.Fill
                    backgroundVisible: settings.theme != 1
                    hintText: qsTr("Search chats")
                    input.submitKey: SubmitKey.Search
                    // On the Passport Enter hands the focus to the list, so the keyboard's swipes scroll it (KeyboardScroll; the field keeps its touches); a tap
                    // on the field takes it back.
                    input.onSubmitted: {
                        if (screenWidth >= 1440) list.requestFocus()
                    }
                    onTextChanging: {
                        page.filtered = text.trim() != ""
                        chats.setFilter(text)
                    }
                    keyListeners: KeyListener {
                        onKeyPressed: {
                            if (event.key == 27) {
                                page.closeSearch()
                            }
                        }
                    }
                }
            }
            // A touch target the size of an action column (9 du). The Classic's trackpad reaches it: it takes the focus, lit as the pressed colour, and a
            // click (Enter) closes the search.
            Container {
                id: closeBtn
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: zoom * ui.du(9)
                preferredHeight: zoom * ui.du(9)
                layout: DockLayout {
                }
                focusPolicy: FocusPolicy.KeyAndTouch
                background: closeBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
                gestureHandlers: TapHandler {
                    onTapped: page.closeSearch()
                }
                keyListeners: KeyListener {
                    onKeyReleased: {
                        if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                            page.closeSearch()
                        }
                    }
                }
                Label {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    text: "✕"
                    textFormat: TextFormat.Plain
                    textStyle.color: ui.palette.secondaryTextOnPlain
                }
            }
        }
        Container {
            layout: DockLayout {}
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            ChatList {
                id: list
                refocusOnTouch: screenWidth >= 1440 && nav.top == page
                dataModel: chats
                emojiStyle: nav.emojiStyle
                bodySize: nav.bodySize
                smallSize: nav.smallSize
                // A search ends at its result: the field closes and empties, so Back from the chat finds the whole list. Before the chat opens: the field
                // going after it would take the composer's focus.
                onChatTapped: {
                    if (page.searching) {
                        page.closeSearch()
                    }
                    page.openChat(chat)
                }
            }
            // The wait for a new link's chats is on the linking page (main.qml), so an empty list here is an account with no chats.
            Label {
                visible: chats.empty && page.searching
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                textStyle.color: ui.palette.secondaryTextOnPlain
                text: qsTr("No chat matches.")
            }
        }
    }
}
