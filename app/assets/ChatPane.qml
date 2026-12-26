import bb.cascades 1.4
import hyperberry 1.0

// The pane chat pages live in: what they and the pages they push ask of `nav`. main.qml's Chats tab and the Hub card's root (HubChat.qml) are each one.
NavigationPane {
    id: nav
    // The one shared emoji style: a FontFaceRule's font reaches only the styles built on it, and each rule loads the font again.
    property variant emojiStyle: emoji.style
    // A page that needs every horizontal drag (noPeek) turns peeking off while it is on top, here and on the tab menu: both slid the page
    // away under the finger. What this pane had is put back when the page goes.
    property bool noPeek: false
    property bool peekWas: true
    property bool inHub: false
    property bool chatTabActive: inHub
    property bool movingPages: false
    property variant previousTop
    property variant visibleTop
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
    attachedObjects: [
        Timer {
            id: topSettled
            interval: 1
            singleShot: true
            onTimeout: nav.confirmTop()
        },
        ComponentDefinition {
            id: chatDef
            source: "ChatPage.qml"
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
        }
    ]

    // Called from each pane's own onTopChanged.
    // Every video call we place goes through here. Ahead of the first one the camera patch is offered, once (main.qml), and the call follows.
    signal patchOffer(string jid)
    function videoCall(jid) {
        if (!inHub && memPatch.cameraOffered && memPatch.rootAvailable && !memPatch.busy && !settings.cameraPatchAsked) {
            settings.cameraPatchAsked = true
            nav.patchOffer(jid)
        } else {
            engine.request("call.start", {"chat": jid, "video": true})
        }
    }
    function topMoved() {
        nav.visibleTop = null
        topSettled.stop()
        topSettled.start()
        var old = nav.previousTop
        nav.previousTop = nav.top
        if (old && old.stopReading && !containsPage(old)) {
            old.stopReading()
        }
        nav.noPeek = !!nav.top && !!nav.top.noPeek
        if (nav.top && nav.top.uncovered) {
            nav.top.uncovered()
        }
    }

    function confirmTop() {
        if (!nav.top) {
            return
        }
        // topChanged can arrive before the pane updates its stack.
        var n = nav.count()
        if (n > 0 && nav.at(n - 1) == nav.top) {
            nav.visibleTop = nav.top
        } else {
            topSettled.start()
        }
    }

    function containsPage(page) {
        for (var i = 0; i < nav.count(); i++) {
            if (nav.at(i) == page) {
                return true
            }
        }
        return false
    }

    function stopPageReading(page) {
        if (page && page.stopReading) {
            page.stopReading()
        }
    }

    // A page's back, only while that page is on top: a second tap during the slide out popped the chat list too, the last page, and
    // left the app black. In the Hub card the first page has nothing under it: Back closes the card.
    function backFrom(page) {
        if (nav.top != page) {
            return
        }
        stopPageReading(page)
        if (nav.inHub && nav.count() == 1) {
            nav.closeHubCard()
        } else {
            nav.pop()
        }
    }

    function sharePicker() {
        return shareDef.createObject()
    }

    function chatPage(row) {
        var page = chatDef.createObject()
        page.chat = row
        return page
    }

    function forwardPick(fwd) {
        var picker = sharePicker()
        picker.forward = fwd
        push(picker)
    }

    // In the list's order, an album's oldest first: the outbox and the engine keep it.
    function sendForward(chat, fwd) {
        for (var i = 0; i < fwd.ids.length; i++) {
            outbox.send("msg.forward", {"chat": fwd.chat, "id": fwd.ids[i], "to": chat.jid})
        }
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
}
