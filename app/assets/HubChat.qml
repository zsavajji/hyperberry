import bb.cascades 1.4
import hyperberry 1.0

// The Hub card's root (main.cpp loads it instead of main.qml when the system starts the UI as a card): one chat in a pane that answers what
// the chat's pages ask of nav. The Hub is under it; Back closes it. A closed card is pooled, not ended: open() comes again for the next tap.
ChatPane {
    id: nav
    inHub: true
    // The chat the card shows.
    property string chatJid: ""
    // The chat page's QML files, leaves first. Building the first chat page of a run compiles them all on the UI thread, a second and
    // more with the card empty and frozen; a cold card shows a light page instead and compiles one a timer tick (Qt keeps a compiled
    // file by URL), as Tengram's 7bacbe3. A pooled card has them all and opens the chat at once.
    property variant warmParts: ["Composer", "MentionBar", "Recorder", "RecordingBar", "ReplyBar", "StagedBar", "TrackpadScroll", "ChatInput",
        "ChatTitleBar", "EmptyNote", "InfoAction", "JumpButton", "MessageList", "PinnedAction", "PollAction", "ReactBar", "RevokeDialog",
        "SearchBar", "Busy", "TranslateDialog", "TranslatePicker", "VoicePlayer", "ChatPage"]
    property int warmed: 0
    property int warmedNow: 0
    property real warmFrom: 0
    // The light page and the row it waits for, while it does.
    property variant light
    property variant waiting
    onTopChanged: {
        nav.topMoved()
        settings.coverStickers(!(nav.top && nav.top.playsStickers))
    }
    onPopTransitionEnded: {
        if (page) {
            nav.stopPageReading(page)
            page.destroy()
        }
    }
    attachedObjects: [
        Timer {
            id: warmTimer
            singleShot: true
            // As short as a timer goes: the user is waiting. A tick between two parts is only for the spinner's frames.
            interval: 1
            onTimeout: nav.warmStep()
        },
        ComponentDefinition {
            id: warmDef
        },
        // Shown at once while the parts compile: the chat's name and a spinner.
        ComponentDefinition {
            id: lightDef
            Page {
                id: lightPage
                property alias title: lightBar.title
                paneProperties: NavigationPaneProperties {
                    backButton: ActionItem {
                        onTriggered: nav.backFrom(lightPage)
                    }
                }
                titleBar: TitleBar {
                    id: lightBar
                }
                Container {
                    background: nav.pageBackground
                    layout: DockLayout {
                    }
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Fill
                    ActivityIndicator {
                        running: true
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(12)
                        preferredHeight: zoom * ui.du(12)
                    }
                }
            }
        }
    ]
    onCreationCompleted: {
        // Not a Connections: Cascades' QML has none.
        openRequests.openChat.connect(nav.open)
        hubCard.pooled.connect(nav.clear)
    }

    // The tap's chat, also when the pooled card is asked again: whatever the last one left is dropped first.
    function open(jid) {
        clear()
        settings.reload() // a pooled card is as old as its start otherwise
        var row = chats.chat(jid)
        if (!row.jid) {
            hubCard.done()
            return
        }
        chatJid = jid
        if (warmed >= warmParts.length) {
            show(row)
            return
        }
        light = lightDef.createObject()
        light.title = row.name || ""
        // Inserted, as the chat page is.
        insert(0, light)
        waiting = row
        warmedNow = 0
        warmFrom = new Date().getTime()
        warmTimer.start()
    }

    // One part a tick; then the chat page goes in over the light one, which is removed after it: no frame shows an empty pane.
    function warmStep() {
        if (!light || !waiting) {
            return
        }
        if (warmed < warmParts.length) {
            warmDef.source = "asset:///" + warmParts[warmed] + ".qml"
            warmDef.load()
            warmed = warmed + 1
            warmedNow = warmedNow + 1
            warmTimer.start()
            return
        }
        var row = waiting
        var old = light
        waiting = null
        light = null
        show(row)
        remove(old)
        old.destroy()
        console.log("warmed " + warmedNow + " parts in " + (new Date().getTime() - warmFrom) + " ms")
    }

    // row's chat on top of the pane, the card's only page once a light page under it is gone.
    function show(row) {
        var page = nav.chatPage(row)
        // Not push(): its slide ran on top of the card's own slide into the Hub, one sheet opening over another (the Passport, 459).
        insert(count(), page)
        page.focusComposer()
    }

    function clear() {
        warmTimer.stop()
        waiting = null
        light = null
        movingPages = true
        while (count() > 0) {
            var old = at(count() - 1)
            stopPageReading(old)
            remove(old)
            old.destroy()
        }
        movingPages = false
        chatJid = ""
        settings.coverStickers(true)
    }

    function closeHubCard() {
        hubCard.done()
    }

    function openInApp() {
        if (chatJid != "") {
            hubCard.openApp(chatJid)
        }
    }

    // The Stories tab is the app's.
    function showStory(poster, id) {
        openInApp()
    }

    // The card shows the chat it was forwarded to, as the app does.
    function forwardTo(chat, fwd) {
        outbox.send("msg.forward", {"chat": fwd.chat, "id": fwd.id, "to": chat.jid})
        open(chat.jid)
    }

    // SharePage calls it only for a share, which the card never starts.
    function shareTo(chat, share) {
        open(chat.jid)
    }
}
