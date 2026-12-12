import bb.cascades 1.4

// The Hub card's root (main.cpp loads it instead of main.qml when the system starts the UI as a card): one chat in a pane that answers what
// the chat's pages ask of nav. The Hub is under it; Back closes it. A closed card is pooled, not ended: open() comes again for the next tap.
ChatPane {
    id: nav
    inHub: true
    // The chat the card shows.
    property string chatJid: ""
    onTopChanged: {
        nav.topMoved()
        settings.coverStickers(!(nav.top && nav.top.playsStickers))
    }
    onPopTransitionEnded: {
        if (page) {
            page.destroy()
        }
    }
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
        var page = nav.chatPage(row)
        // Not push(): its slide ran on top of the card's own slide into the Hub, one sheet opening over another (the Passport, 459).
        insert(0, page)
        page.focusComposer()
    }

    function clear() {
        while (count() > 0) {
            var old = at(count() - 1)
            remove(old)
            old.destroy()
        }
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
