import bb.cascades 1.4
import bb.system 1.2
import hyperberry 1.0
import "errors.js" as Errors

// The tab menu, not tabs on the action bar, so the chat list keeps New chat as its Signature action. Pages reach the Chats pane by the id nav;
// unlinked, the root is the linking page, not a sheet, Calls is disabled and the tab menu can't be peeked at.
TabbedPane {
    id: root
    showTabsOnActionBar: false
    // The Classic's Call and End keys. A shortcut that is off leaves the key to the system: Call opens the Phone, End puts the app away.
    // Not navigator_syskey_press_response(): Cascades answers for the app first, and the system takes the first answer.
    shortcuts: [
        DeviceShortcut {
            type: DeviceShortcuts.SendTap
            enabled: root.activeTab == chatsTab && !!nav.top && !!nav.top.canCall && !root.inCall
            onTriggered: nav.top.placeCall()
        },
        DeviceShortcut {
            type: DeviceShortcuts.EndTap
            enabled: root.inCall
            onTriggered: engine.endKey()
        }
    ]
    property bool inCall: !!engine.call.state && engine.call.state != "ended"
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
        // Made a few seconds after the start (warmCall), or at a call that comes sooner: it and the two pages below are most of the app's QML,
        // built before the first frame for screens nobody asked for.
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
        // The call screen takes a while to build, which the first call of a run would wait for.
        Timer {
            id: warmCall
            interval: 3000
            singleShot: true
            onTimeout: root.makeCallSheet()
        },
        SystemToast {
            id: callFailed
        },
        Timer {
            id: readyWait
            interval: 15000
            singleShot: true
            onTimeout: {
                nav.waited = true
                nav.openPending()
            }
        },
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
        SystemToast {
            id: noNumber
            body: qsTr("This contact has no phone number")
        },
        // The root addons (MemoryPatch.cpp) are offered in Settings > Data and storage: room for when the engine runs out of the stock 30 MB,
        // less work for the processor in a video call (also ahead of the first one), and our rows in the phone's Contacts (also the first time New
        // chat is opened). This dialog explains the ones asked for before the root install.
        SystemDialog {
            id: memDialog
            title: nav.patchTitle
            body: nav.patchRows ? qsTr("Call or message someone with HyperBerry straight from your phone's Contacts: HyperBerry voice call, video call and chat appear on their page, under the number. Someone who isn't on WhatsApp doesn't get them.\n\nThis patch adds them. It changes one page of the Contacts app, keeps the original, and puts the change back if it is missing when the phone starts. Contacts closes once. Other apps can show their own rows there too. Only the patch runs as root.") :
                  !nav.patchCamera ? qsTr("BlackBerry 10 gives an app's background service at most 30 MB of memory. HyperBerry's service, which keeps your chats in sync and brings your notifications, works within it, with little room to spare.\n\nThis patch raises that limit to 128 MB. Each time the phone starts, a few minutes in, it changes that one number in the system's memory. No system file is changed, and it only affects apps that ask for the largest background size. Only the patch runs as root.\n\nAfter the install, HyperBerry closes once: open it again.") :
                  nav.patchMemory ? qsTr("HyperBerry can install two patches. Each time the phone starts, each of them changes one number in the system's memory. No system file is changed, and only the patches run as root.\n\nMemory: an app's background service gets at most 30 MB. The patch raises that to 128 MB for apps that ask for the largest size.\n\nCamera: in a video call the camera service spends processor time on encrypting its own debug messages. The patch switches them off. Your calls stay encrypted as before.\n\nAfter the install, HyperBerry closes once: open it again.") :
                  qsTr("In a video call, BlackBerry 10's camera service encrypts its own debug messages for every picture. That takes processor time away from the call, and nobody reads them.\n\nThis patch switches those messages off. Each time the phone starts, it changes that one setting in the system's memory. No system file is changed, your calls stay encrypted as before, and every app that uses the camera gains from it. Only the patch runs as root.") + (nav.patchCall ? "\n\n" + qsTr("Your call starts right after.") : "")
            confirmButton.label: qsTr("Install")
            cancelButton.label: nav.patchCall ? qsTr("Not now") : qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.CancelButtonSelection) {
                    nav.placePatchCall()
                } else if (value != SystemUiResult.ConfirmButtonSelection) {
                    nav.patchCall = "" // gone without an answer: no call nobody expects
                } else {
                    // Nothing else shows while the root shell works (about 5 s an addon, up to 25).
                    memToast.body = qsTr("Installing…")
                    memToast.show()
                    memPatch.install(nav.patchMemory, nav.patchCamera, nav.patchRows)
                }
            }
        },
        // Without root the addon can't be installed: say so. memPatch.headline holds the words from the start.
        SystemDialog {
            id: rootDialog
            title: nav.patchTitle
            body: memPatch.headline
            cancelButton.label: ""
        },
        // After an install of the memory addon: the navigator keeps the 30 MB limit until no process of the app is left,
        // so HyperBerry closes once (MemoryPatch::closeAll). One button.
        SystemDialog {
            id: closeDialog
            title: nav.patchTitle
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
    // The sheet's own `call` reads the event that made it, so it opens for it too.
    property variant callSheet
    property variant liveCall: engine.call
    onLiveCallChanged: {
        if (engine.call.state) {
            makeCallSheet()
        }
    }
    function makeCallSheet() {
        if (!callSheet) {
            var began = new Date().getTime()
            callSheet = callSheetDef.createObject(root)
            console.log("call screen: built in " + (new Date().getTime() - began) + " ms")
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
        content: ChatPane {
            id: nav
            chatTabActive: root.activeTab == chatsTab && nav.linked
            // A new link stays on the linking page while the engine is syncing its recent chats, so the chat list opens full, or empty for an account with none.
            property bool linked: engine.linked && !engine.link.syncing
            // The chat a notification tap asked for, until the chat list is up to open it.
            property string pendingChat
            property variant pendingShare: ({})
            // A number's chat from a WhatsApp address elsewhere on the phone, {jid, phone, text}, held like pendingChat.
            property string pendingLink
            property variant pendingNumber: ({})
            property variant pendingPhones: []
            property string pendingCall // with pendingPhones: "audio" or "video" calls too, "" only opens the chat
            onTopChanged: {
                nav.topMoved()
                root.coverStickers()
            }
            onPopTransitionEnded: {
                if (page) {
                    nav.stopPageReading(page)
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
                openRequests.contact.connect(nav.contactRequested)
                memPatch.finished.connect(nav.memFinished)
                engine.linkChanged.connect(nav.checkHub)
                engine.connChanged.connect(nav.openPending)
                engine.connectedChanged.connect(nav.openPending)
                // Cover belongs to Application, not to a page.
                Application.setCover(coverDef.createObject())
                show()
                checkHub()
                warmCall.start()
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

            // What the patch dialogs are about: the addons asked for in Settings.
            property bool patchMemory: false
            property bool patchCamera: false
            property bool patchRows: false
            property string patchTitle: patchRows ? qsTr("HyperBerry in your Contacts") : !patchCamera ? qsTr("More memory for HyperBerry") : patchMemory ? qsTr("Patches for HyperBerry") : qsTr("Lighter video calls")
            // Who the video call that waits for the dialog, or the install, goes to; "" for none.
            property string patchCall: ""
            onPatchOffer: {
                patchCall = jid
                askPatches(false, true)
            }
            function placePatchCall() {
                var jid = patchCall
                patchCall = ""
                if (jid) {
                    videoCall(jid)
                }
            }
            function askPatches(memory, camera) {
                patchMemory = memory
                patchCamera = camera
                patchRows = false
                showPatches()
            }
            function askRows() {
                patchMemory = false
                patchCamera = false
                patchRows = true
                showPatches()
            }
            function showPatches() {
                if (memPatch.rootAvailable) {
                    memDialog.show()
                } else {
                    rootDialog.show()
                }
            }

            function memFinished(ok) {
                if (ok && patchMemory) {
                    closeDialog.show()
                    return
                }
                if (ok && patchRows) {
                    engine.request("contacts.rows", {}) // the engine says which rows are ours, now that there is a place for them
                }
                memToast.body = memPatch.headline
                memToast.show()
                placePatchCall()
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
                movingPages = true
                insert(0, page)
                while (count() > 1) {
                    var old = at(1)
                    stopPageReading(old)
                    remove(old)
                    old.destroy()
                }
                movingPages = false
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

            function contactRequested(phones, call) {
                if (phones.length == 0) {
                    noNumber.show()
                    return
                }
                pendingPhones = phones
                pendingCall = call
                openPending()
            }

            function numberRequested(jid, name, text, call) {
                pendingNumber = {"jid": jid, "name": name, "text": text, "call": call}
                openPending()
            }

            function shareRequested(path, text) {
                pendingShare = {"path": path, "text": text}
                openPending()
            }

            // A link or a contact's row may be what starts the app: its number is looked up once the engine has WhatsApp, or after readyWait, when
            // the request fails in its own words.
            property bool waited: false
            // A share opens the Send to page over the list, Back drops it; a chat replaces whatever
            // is above the list, so Back goes to the list.
            function openPending() {
                if (!linked || count() == 0)
                    return
                if (pendingLink != "" || pendingPhones.length > 0) {
                    if (!(engine.connected && engine.conn == "ready") && !waited) {
                        readyWait.start()
                    } else {
                        readyWait.stop()
                        waited = false
                        var url = pendingLink
                        var phones = pendingPhones
                        pendingLink = ""
                        pendingPhones = []
                        if (url != "") {
                            invites.openExternal(url)
                        }
                        if (phones.length > 0) {
                            invites.openNumbers(phones, pendingCall)
                        }
                    }
                }
                if (pendingNumber.jid) {
                    // A chat that may not exist yet, as openRow's; the link's text waits in the composer.
                    var n = pendingNumber
                    pendingNumber = {}
                    var row = chats.chat(n.jid)
                    if (!row.jid) {
                        row = {"jid": n.jid, "name": n.name, "initials": "", "color": "#087099"}
                    }
                    root.activeTab = chatsTab
                    backToList()
                    at(0).openChat(row).share("", n.text)
                    if (n.call == "video") {
                        videoCall(n.jid)
                    } else if (n.call == "audio") {
                        engine.request("call.start", {"chat": n.jid})
                    }
                    return
                }
                if (pendingShare.path || pendingShare.text) {
                    var picker = nav.sharePicker()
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

            function forwardTo(chat, fwd) {
                sendForward(chat, fwd)
                root.activeTab = chatsTab
                backToList()
                at(0).openChat(chat)
            }

            function showStory(poster, id) {
                root.activeTab = storiesTab
                root.fillTab()
                storiesNav.at(0).openStory(poster, id)
            }

            function backToList() {
                movingPages = true
                while (count() > 1) {
                    var old = at(count() - 1)
                    stopPageReading(old)
                    remove(old)
                    old.destroy()
                }
                movingPages = false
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
