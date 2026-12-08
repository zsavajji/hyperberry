import bb.cascades 1.4
import bb.system 1.2
import "errors.js" as Errors

// The tab menu, not tabs on the action bar, so the chat list keeps New chat as its Signature action. Pages reach the Chats pane by the id nav;
// unlinked, the root is the linking page, not a sheet, Calls is disabled and the tab menu can't be peeked at.
TabbedPane {
    id: root
    showTabsOnActionBar: false
    peekEnabled: nav.linked && !nav.noPeek
    onActiveTabChanged: {
        root.fillTab()
        callList.active = activeTab == callsTab
        storyList.active = activeTab == storiesTab
        root.coverStickers()
    }
    Menu.definition: MenuDefinition {
        settingsAction: SettingsActionItem {
            onTriggered: root.showOnChats(settingsDef.createObject())
        }
        actions: [
            ActionItem {
                title: qsTr("Profile")
                imageSource: "asset:///images/contacts_action.png"
                enabled: engine.linked
                onTriggered: root.showOnChats(profileDef.createObject())
            },
            ActionItem {
                title: qsTr("About")
                imageSource: "asset:///images/help_action.png"
                onTriggered: root.showOnChats(aboutDef.createObject())
            }
        ]
    }
    attachedObjects: [
        // Made at the first call event that has a state, not at the start: it and the two pages below are most of the app's QML, built before the
        // first frame for screens nobody asked for.
        ComponentDefinition {
            id: callSheetDef
            source: "CallSheet.qml"
        },
        ComponentDefinition {
            id: callsPageDef
            source: "CallsPage.qml"
        },
        ComponentDefinition {
            id: storiesPageDef
            source: "StoriesPage.qml"
        },
        SystemToast {
            id: callFailed
        }
    ]
    // The sheet's own `call` reads the event that made it, so it opens for it too.
    property variant callSheet
    property variant liveCall: engine.call
    onLiveCallChanged: {
        if (!callSheet && engine.call.state) {
            callSheet = callSheetDef.createObject(root)
        }
    }
    // Animated stickers draw only while a chat page is on top (ChatPage's playsStickers) in the Chats tab, as noPeek is read.
    function coverStickers() {
        settings.coverStickers(activeTab != chatsTab || !(nav.top && nav.top.playsStickers))
    }
    function fillTab() {
        if (activeTab == callsTab && callsNav.count() == 0) {
            callsNav.push(callsPageDef.createObject())
        } else if (activeTab == storiesTab && storiesNav.count() == 0) {
            storiesNav.push(storiesPageDef.createObject())
        }
    }
    function showOnChats(page) {
        activeTab = chatsTab
        nav.push(page)
    }
    // Not nav's failedCmd: a call is started from the Calls tab, the title bar and the contact page.
    property string callFailure: engine.failure.cmd || ""
    onCallFailureChanged: {
        if (callFailure == "call.start") {
            callFailed.body = Errors.callError(engine.failure)
            callFailed.show()
        }
    }
    Tab {
        id: chatsTab
        title: qsTr("Chats")
        imageSource: "asset:///images/message.png"
        content: NavigationPane {
            id: nav
            // A new link stays on the linking page while the engine is syncing its recent chats, so the chat list opens full, or empty for an account with none.
            property bool linked: engine.linked && !engine.link.syncing
            // The one shared emoji style: a FontFaceRule's font reaches only the styles built on it, and each rule loads the font again.
            property variant emojiStyle: emoji.style
            // A page that needs every horizontal drag (noPeek) turns peeking off while it is on top, here and on the tab menu: both slid the page
            // away under the finger. What this pane had is put back when the page goes.
            property bool noPeek: false
            property bool peekWas: true
            onTopChanged: {
                nav.noPeek = !!nav.top && !!nav.top.noPeek
                root.coverStickers()
                if (nav.top && nav.top.uncovered) {
                    nav.top.uncovered()
                }
            }
            onNoPeekChanged: {
                if (nav.noPeek) {
                    nav.peekWas = nav.peekEnabled
                }
                nav.peekEnabled = nav.noPeek ? false : nav.peekWas
            }
            // Text sizes in percent of the emoji style at 100 % (capitals 20 px on the Q10), scaled by the text size setting. body: messages and chat
            // names, the stock Text Messages body's 21 px; small: previews, senders, quotes and service lines. List items reach them, and emojiStyle, through properties on their ListView.
            property int bodySize: Math.round(105 * settings.textScale * zoom)
            property int smallSize: Math.round(85 * settings.textScale * zoom)
            // A pressed row, card or tappable line: a step off ui.palette.plain (#323232 dark, #F0F0F0 bright), so it shows on the message cards as well as on the bare page.
            property string pressColor: settings.theme == 1 ? "#DCDCDC" : "#464646"
            // Bright's lines and text-field fills, a step darker than the theme's #F0F0F0, which vanished on the white page; Dark keeps the theme's own.
            property variant lineColor: settings.theme == 1 ? Color.create("#D0D0D0") : ui.palette.plain
            property variant fieldColor: settings.theme == 1 ? Color.create("#E4E4E4") : Color.Transparent
            // The page's background: the theme's own, or on Dark with Settings > Appearance > Dark background on Grey, #181818. Every page's content paints
            // pageBackground; the chat page also hands pageGrey to its list for the C++ cards' empty boxes.
            property bool pageGrey: settings.theme == 0 && settings.darkGrey
            property variant pageBackground: pageGrey ? Color.create("#181818") : ui.palette.background
            // The chat a notification tap asked for, until the chat list is up to open it.
            property string pendingChat
            property variant pendingShare: ({})
            // A number's chat from a WhatsApp address elsewhere on the phone, {jid, phone, text}, held like pendingChat.
            property string pendingLink
            property variant pendingNumber: ({})
            attachedObjects: [
                ComponentDefinition {
                    id: chatsDef
                    source: "ChatsPage.qml"
                },
                ComponentDefinition {
                    id: linkDef
                    source: "LinkPage.qml"
                },
                ComponentDefinition {
                    id: settingsDef
                    source: "SettingsPage.qml"
                },
                ComponentDefinition {
                    id: profileDef
                    source: "ProfilePage.qml"
                },
                ComponentDefinition {
                    id: aboutDef
                    source: "AboutPage.qml"
                },
                ComponentDefinition {
                    id: coverDef
                    source: screenWidth >= 1440 ? "PassportCover.qml" : "Cover.qml"
                },
                ComponentDefinition {
                    id: viewerDef
                    source: "PhotoViewer.qml"
                },
                ComponentDefinition {
                    id: videoDef
                    source: "VideoViewer.qml"
                },
                ComponentDefinition {
                    id: albumDef
                    source: "AlbumPage.qml"
                },
                ComponentDefinition {
                    id: shareDef
                    source: "SharePage.qml"
                },
                TextStyleDefinition {
                    id: emoji
                    fontFamily: "sans-serif, HBEmoji"
                    rules: FontFaceRule {
                        source: "asset:///fonts/HyperBerryEmoji.ttf"
                        fontFamily: "HBEmoji"
                    }
                },
                SystemDialog {
                    id: joinDialog
                    cancelButton.label: qsTr("Cancel")
                    onFinished: {
                        if (value == SystemUiResult.ConfirmButtonSelection) {
                            invites.accept()
                        }
                    }
                },
                SystemToast {
                    id: inviteFailed
                },
                // The headless-mem addon (MemoryPatch.cpp) is offered only in Settings > Data and storage; nothing needs it today, it is room for when the
                // engine runs out of the stock 30 MB. This dialog explains it before the root install.
                SystemDialog {
                    id: memDialog
                    title: qsTr("More memory for HyperBerry")
                    body: qsTr("BlackBerry 10 gives an app's background service at most 30 MB of memory. HyperBerry's service, which keeps your chats in sync and brings your notifications, works within it, with little room to spare.\n\nThis patch raises that limit to 128 MB. Each time the phone starts, a few minutes in, it changes that one number in the system's memory. No system file is changed, and it only affects apps that ask for the largest background size. Only the patch runs as root.\n\nAfter the install, HyperBerry closes once: open it again.")
                    confirmButton.label: qsTr("Install")
                    cancelButton.label: qsTr("Cancel")
                    onFinished: {
                        if (value == SystemUiResult.ConfirmButtonSelection) {
                            // Nothing else shows while the root shell works (about 5 s, up to 25).
                            memToast.body = qsTr("Installing the memory addon…")
                            memToast.show()
                            memPatch.install()
                        }
                    }
                },
                // Without root the addon can't be installed: say so. memPatch.headline holds the words from the start.
                SystemDialog {
                    id: rootDialog
                    title: qsTr("More memory for HyperBerry")
                    body: memPatch.headline
                    cancelButton.label: ""
                },
                // After a successful install: the navigator keeps the 30 MB limit until no process of the app is left,
                // so HyperBerry closes once (MemoryPatch::closeAll). One button.
                SystemDialog {
                    id: closeDialog
                    title: qsTr("More memory for HyperBerry")
                    body: memPatch.headline
                    confirmButton.label: qsTr("Close HyperBerry")
                    cancelButton.label: ""
                    onFinished: memPatch.closeAll()
                },
                SystemToast {
                    id: memToast
                },
                SystemToast {
                    id: hubToast
                    body: qsTr("The Hub crashed: you may need to restart your phone to see notifications.")
                }
            ]
            onPopTransitionEnded: {
                if (page) {
                    page.destroy()
                }
                // The popped page may have kept the focus till now (the Passport's chat list takes it back).
                if (nav.top && nav.top.refocus) {
                    nav.top.refocus()
                }
            }
            onLinkedChanged: show()
            onCreationCompleted: {
                // Not a Connections: Cascades' QML has none.
                openRequests.openChat.connect(nav.openRequested)
                openRequests.shared.connect(nav.shareRequested)
                invites.offered.connect(nav.askToJoin)
                invites.joined.connect(nav.openRequested)
                invites.chatLinked.connect(nav.numberRequested)
                openRequests.link.connect(nav.linkRequested)
                memPatch.finished.connect(nav.memFinished)
                engine.linkChanged.connect(nav.checkHub)
                // Cover belongs to Application, not to a page.
                Application.setCover(coverDef.createObject())
                show()
                checkHub()
            }

            // The Hub restarted and came back without our account (hubLost in the link body): the engine stops writing to it until its next start, so a
            // restart is asked for. Once a run; the engine says it to three runs.
            property bool hubTold: false
            function checkHub() {
                if (engine.link.hubLost && !hubTold) {
                    hubTold = true
                    hubToast.show()
                }
            }

            function askMemory() {
                if (memPatch.rootAvailable) {
                    memDialog.show()
                } else {
                    rootDialog.show()
                }
            }

            function memFinished(ok) {
                if (ok) {
                    closeDialog.show()
                    return
                }
                memToast.body = memPatch.headline
                memToast.show()
            }

            property string failedCmd: engine.failure.cmd || ""
            onFailedCmdChanged: {
                if (failedCmd == "invite.info" || failedCmd == "invite.accept" || failedCmd == "group.join") {
                    var code = engine.failure.code
                    inviteFailed.body = code == "invite_invalid" ? qsTr("This invite doesn't work any more")
                                      : code == "invite_not_allowed" ? qsTr("WhatsApp won't let this number join by link. If an admin removed it, an admin has to add it back.")
                                      : qsTr("Couldn't open this invite. Try again in a moment.")
                    inviteFailed.show()
                } else if (failedCmd == "contact.lookup") {
                    inviteFailed.body = engine.failure.code == "not_on_whatsapp" ? qsTr("%1 isn't on WhatsApp").arg(engine.failure.message)
                                      : qsTr("Couldn't open this link. Try again in a moment.")
                    inviteFailed.show()
                }
            }

            function askToJoin(kind, name, count) {
                var channel = kind == "channel"
                joinDialog.title = channel ? qsTr("Follow this channel?") : qsTr("Join this group?")
                var size = count > 0 ? (channel ? qsTr("%1 followers") : qsTr("%1 members")).arg(count) : ""
                joinDialog.body = size == "" ? name : name + "\n" + size
                joinDialog.confirmButton.label = channel ? qsTr("Follow") : qsTr("Join")
                joinDialog.show()
            }

            // A page swap, so there's no Back to the other root: the new page goes in at the bottom and every page above it (link number page, a chat)
            // goes out. Asked for twice at a start, by linked's first value and by onCreationCompleted: the second finds its page there.
            property bool shownLinked: false
            function show() {
                if (count() > 0 && shownLinked == linked) {
                    openPending()
                    return
                }
                shownLinked = linked
                var page = (linked ? chatsDef : linkDef).createObject()
                if (count() == 0) {
                    push(page)
                    return
                }
                insert(0, page)
                while (count() > 1) {
                    var old = at(1)
                    remove(old)
                    old.destroy()
                }
                openPending()
            }

            function openRequested(jid) {
                pendingChat = jid
                openPending()
            }

            function linkRequested(url) {
                pendingLink = url
                openPending()
            }

            function numberRequested(jid, phone, text) {
                pendingNumber = {"jid": jid, "phone": phone, "text": text}
                openPending()
            }

            function shareRequested(path, text) {
                pendingShare = {"path": path, "text": text}
                openPending()
            }

            // A share opens the Send to page over the list, Back drops it; a chat replaces whatever
            // is above the list, so Back goes to the list.
            function openPending() {
                if (!linked || count() == 0)
                    return
                if (pendingLink != "") {
                    var url = pendingLink
                    pendingLink = ""
                    invites.openExternal(url)
                }
                if (pendingNumber.jid) {
                    // A chat that may not exist yet, as openRow's; the link's text waits in the composer.
                    var n = pendingNumber
                    pendingNumber = {}
                    var row = chats.chat(n.jid)
                    if (!row.jid) {
                        row = {"jid": n.jid, "name": "+" + n.phone, "initials": "", "color": "#087099"}
                    }
                    root.activeTab = chatsTab
                    backToList()
                    at(0).openChat(row).share("", n.text)
                    return
                }
                if (pendingShare.path || pendingShare.text) {
                    var picker = shareDef.createObject()
                    picker.share = pendingShare
                    pendingShare = {}
                    root.activeTab = chatsTab
                    backToList()
                    push(picker)
                }
                if (pendingChat == "")
                    return
                var chat = chats.chat(pendingChat)
                pendingChat = ""
                if (!chat.jid)
                    return
                root.activeTab = chatsTab
                backToList()
                at(0).openChat(chat)
            }

            // A chat list row, for a chat that may not exist yet (openRequested only opens existing chats). Like openPending, Back goes to the list.
            function openRow(row) {
                root.activeTab = chatsTab
                backToList()
                at(0).openChat(row)
            }

            // The Send to page goes out (destroy() is deferred, so it's safe from its own signal).
            function shareTo(chat, share) {
                root.activeTab = chatsTab
                backToList()
                at(0).openChat(chat).share(share.path, share.text)
            }

            function forwardPick(fwd) {
                var picker = shareDef.createObject()
                picker.forward = fwd
                push(picker)
            }

            function forwardTo(chat, fwd) {
                outbox.send("msg.forward", {"chat": fwd.chat, "id": fwd.id, "to": chat.jid})
                root.activeTab = chatsTab
                backToList()
                at(0).openChat(chat)
            }

            function showPhoto(path) {
                var viewer = viewerDef.createObject()
                viewer.path = path
                push(viewer)
            }

            // A received video in the app: ratio is its height over its width, gif a video that plays by itself.
            function showVideo(path, ratio, gif) {
                var viewer = videoDef.createObject()
                viewer.path = path
                viewer.ratio = ratio
                viewer.gif = gif
                push(viewer)
                viewer.start()
            }

            // A received audio file in our player: path is what plays (the WAV the engine made for Ogg Opus), original the downloaded file.
            function showAudio(path, original, title) {
                var viewer = videoDef.createObject()
                viewer.audio = true
                viewer.path = path
                viewer.original = original
                viewer.title = title
                push(viewer)
                viewer.start()
            }

            // members are its messages' maps, list the chat's ListView, whose openMedia opens one. Here and not in the card: a list item sees no nav,
            // and a page made by a card that is recycled meanwhile would lose its bindings.
            function showAlbum(list, members) {
                var album = albumDef.createObject()
                album.view = list
                album.members = members
                push(album)
            }

            function showStory(poster, id) {
                root.activeTab = storiesTab
                root.fillTab()
                storiesNav.at(0).openStory(poster, id)
            }

            function backToList() {
                while (count() > 1) {
                    var old = at(count() - 1)
                    remove(old)
                    old.destroy()
                }
            }
        }
    }
    Tab {
        id: callsTab
        title: qsTr("Calls")
        imageSource: "file:///usr/share/icons/ic_phone.png"
        enabled: nav.linked
        // A pane of its own, so New call's picker opens inside the tab.
        content: NavigationPane {
            id: callsNav
            onPopTransitionEnded: {
                if (page) {
                    page.destroy()
                }
            }
        }
    }
    // The badge on the tab is the unseen count, which the model keeps even while the tab is not shown.
    Tab {
        id: storiesTab
        title: qsTr("Stories")
        imageSource: "asset:///images/stories.png"
        enabled: nav.linked
        unreadContentCount: storyList.unseen
        content: NavigationPane {
            id: storiesNav
            onPopTransitionEnded: {
                if (page) {
                    page.destroy()
                }
            }
            // The story viewer: Cascades focuses its Reply field during the push, which held the story.
            onPushTransitionEnded: {
                if (page && page.pushed) {
                    page.pushed()
                }
            }
            // A page that waits while another is over it (the story viewer under its viewers' page) goes on when it is the top again.
            onTopChanged: {
                if (storiesNav.top && storiesNav.top.uncovered) {
                    storiesNav.top.uncovered()
                }
            }
        }
    }
}
