import bb.cascades 1.4
import bb.system 1.2
import hyperberry 1.0

// The messages of one chat: scrolling, the slide of a new message, the reveal and jumping to a message.
ListView {
    id: list
    property variant chatCtl
    property string jid
    property variant opener
    property variant voice
    property alias scrollHandler: scrollState
    signal replyRequested()
    signal editRequested(variant msg)
    signal translateRequested(variant msg)
    signal personRequested(string person, string name)
    signal reactRequested(variant msg)
    signal votersRequested(string text)
    signal voiceToggled(string id)
    signal voiceSought(string id, variant ms)
    signal deleted()
    signal revokeRequested(string id)
    property bool followOwn: false
    // Our own message is followed even when the list was scrolled up, by scrolling once its row is in: a scroll at send left the card below the screen.
    // A new message at the bottom slides in: coming() stops the list sticking to the bottom (slidePin), so the row lands below the screen and
    // nothing on it moves; the card's own height (slideIn, from MessageCard::onLaidOut) is exact, while a guess made the rows jump.
    property bool slidePin: false
    function coming() {
        if (!list.listHidden && scrollState.atBeginning) {
            slideAnim.stop()
            list.translationY = 0
            slidePin = true
            slideGuard.start()
        }
    }
    function added(indexPath) {
        if (indexPath[0] != 0) {
            return
        }
        if (slidePin) {
            followOwn = false
            var row = list.chatCtl.messages.data(indexPath)
            list.slideId = row && row.id ? row.id : ""
            cardsProvider.slideRow(list.slideId) // a card already showing it reports now
        } else if (followOwn) {
            followOwn = false
            list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.None)
        }
    }
    // The list starts hidden (opacity 0 below) and fades in once the first page is in (loaded), or after 1.5 s whatever happened
    // (revealGuard): a chat opening drew its first page, then faded, then drew it again.
    property bool listHidden: true // EmptyNote's spinner stays on meanwhile
    function revealList() {
        revealGuard.stop()
        listHidden = false
        if (list.opacity < 1 && !revealing) {
            revealing = true
            revealAnim.play()
        }
    }
    property bool revealing: false
    function opened() {
        revealGuard.start()
    }
    property bool readEnabled: false
    property bool newestVisible: list.chatCtl && list.chatCtl.messages
        && list.readEnabled && !list.listHidden && !list.slidePin && !list.chatCtl.messages.loading
        && list.jumpPending == "" && list.jumpAsync == "" && !list.jumpSettling
        && (list.chatCtl.messages.empty || (scrollState.atBeginning && scrollState.firstVisibleItem
            && scrollState.firstVisibleItem.length > 0 && scrollState.firstVisibleItem[0] == 0))
    onNewestVisibleChanged: list.chatCtl.setAtBottom(list.newestVisible)

    property string jumpPending: ""
    property string jumpAsync: ""
    property bool jumpPin: false
    property bool jumpQuote: false
    property bool jumpSettling: false
    signal pinMissing()
    function jump(id, pin, quote) {
        if (!id) {
            return
        }
        list.jumpSettling = true
        jumpSettle.stop()
        quoteFlash.stop()
        list.foundId = id
        list.jumpPin = !!pin
        list.jumpQuote = !!quote
        list.jumpAsync = ""
        if (list.chatCtl.messages.loading) {
            list.jumpPending = id
            return
        }
        list.jumpPending = ""
        var index = list.chatCtl.messages.reveal(id)
        if (index == -2) {
            list.jumpAsync = id
        } else {
            list.finishJump(id, index)
        }
    }
    function jumpReady(id, index) {
        if (id == list.jumpAsync) {
            list.finishJump(id, index)
        }
    }
    function finishJump(id, index) {
        list.jumpAsync = ""
        if (index >= 0) {
            list.scrollToItem([index], ScrollAnimation.None)
        } else if (list.jumpPin) {
            list.pinMissing()
        }
        if (list.jumpQuote) {
            quoteFlash.target = id
            quoteFlash.start()
        }
        jumpSettle.start()
    }
    function loaded() {
        if (list.chatCtl.messages.loading) {
            return
        }
        if (list.jumpPending != "") {
            list.jump(list.jumpPending, list.jumpPin, list.jumpQuote)
        }
        revealList()
    }
    // Set by openMedia for the video being fetched: a newer get replaces an older, so these are the ones that land.
    property real videoRatio: 0.75
    property bool videoGif: false
    // Filled: a DockLayout's child sits at its top left, at its own size, otherwise.
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill
    function reply(msg) {
        list.chatCtl.reply(msg)
        list.replyRequested()
    }
    function copy(text) {
        list.chatCtl.copy(text)
    }
    function translate(msg) {
        list.translateRequested(msg)
    }
    function star(msg) {
        engine.request("msg.star", {"chat": list.jid, "id": msg.id, "star": !msg.starred})
    }
    function fave(msg) {
        engine.request("sticker.fave", {"chat": list.jid, "id": msg.id, "on": !msg.fave})
    }
    // An album asks: all of it or one picture, the pressed one (picked, a member's id) or, with none pressed, the first.
    function forward(msg, picked) {
        var id = picked || msg.id
        var one = null
        var ids = []
        for (var i = 0; i < msg.album.length; i++) {
            var member = msg.album[i]
            if (!member.forwardable || member.outbox) {
                continue
            }
            ids.push(member.id)
            if (member.id == id) {
                one = member
            }
        }
        if (!one || ids.length < 2) {
            list.forwardIds([id])
            return
        }
        // Filled here: a SystemListDialog has no onCreationCompleted.
        albumDialog.ids = ids
        albumDialog.one = id
        albumDialog.clearList()
        albumDialog.appendItem(qsTr("Whole album (%1)").arg(ids.length))
        albumDialog.appendItem(!picked ? qsTr("Only the first one") : one.media == "video" ? qsTr("Only this video") : qsTr("Only this photo"))
        albumDialog.show()
    }
    function forwardIds(ids) {
        nav.forwardPick({"chat": list.jid, "ids": ids})
    }
    function edit(msg) {
        list.editRequested(msg)
    }
    function openStory(msg) {
        nav.showStory(msg.storyPoster, msg.quote)
    }
    function openQuote(msg) {
        list.jump(msg.quoteId, false, true)
    }
    function openPerson(jid, name) {
        list.personRequested(jid, name)
    }
    function react(msg) {
        list.reactRequested(msg)
    }
    function whoReacted(id) {
        list.showPeople(id, true)
    }
    function showInfo(id) {
        list.showPeople(id, false)
    }
    function showPeople(id, reactions) {
        var p = infoDef.createObject()
        p.load(list, id, reactions)
        nav.push(p)
    }
    function vote(id, options) {
        engine.request("poll.vote", {"chat": list.jid, "id": id, "options": options})
    }
    function showVoters(text) {
        list.votersRequested(text)
    }
    property string playingId: list.voice ? list.voice.playingId : ""
    property string foundId
    property string loadingId: list.voice ? list.voice.loadingId : ""
    property bool paused: list.voice ? list.voice.paused : false
    property int posMs: list.voice ? list.voice.posMs : 0
    property int durMs: list.voice ? list.voice.durMs : 0
    function playVoice(msg) {
        list.voiceToggled(msg.id)
    }
    function seekVoice(msg, ms) {
        list.voiceSought(msg.id, ms)
    }
    function playedWave(data, bars) {
        return list.chatCtl.playedWave(data, bars)
    }
    // Always through media.get: it answers at once when the file is here, and fetches it again when it was moved out of Downloads.
    property string mediaLoadingId: list.opener ? list.opener.loadingId : ""
    // 0 until bytes arrive; the text reads "1.2 MB / 23 MB".
    property real mediaProgress: list.opener ? list.opener.progress : 0
    property string mediaProgressText: list.opener ? list.opener.progressText : ""
    // For the cards, which see no context objects. In the Hub card an invite opens the app instead (openApp).
    property variant joiner: nav.inHub ? null : invites
    function openApp() {
        nav.openInApp()
    }
    function openMedia(msg) {
        if (msg.media == "location") {
            maps.choose(msg.lat, msg.lon, msg.place)
        } else if (msg.media == "contact") {
            list.opener.importContact(msg.vcard)
        } else if (list.opener.loadingId == msg.id) {
            list.opener.cancel()
        } else {
            list.videoRatio = msg.ratio > 0 ? msg.ratio : 0.75
            list.videoGif = !!msg.gif
            list.opener.get(list.jid, msg.id, msg.media)
        }
    }
    function showAlbum(members) {
        nav.showAlbum(list, members)
    }
    function deleteForMe(id) {
        list.chatCtl.deleteForMe(id)
        list.deleted()
    }
    function deleteForEveryone(id) {
        list.revokeRequested(id)
    }
    function cancelSending(id) {
        list.chatCtl.cancelSending(id)
    }
    function retrySending(id) {
        list.chatCtl.retrySending(id)
    }
    property variant emojiStyle: nav.emojiStyle
    // The messages' text takes 1.1 on the Passport, not the zoom's 1.2. MessageCard's time follows.
    property int bodySize: Math.round(105 * settings.textScale * (zoom > 1 ? 1.1 : 1))
    property int smallSize: Math.round(85 * settings.textScale * (zoom > 1 ? 1.1 : 1))
    property real textScale: settings.textScale
    // A quote's background: white at 8 % lifts it off a dark card, black at 5 % off a bright one.
    property string quoteTint: settings.theme == 1 ? "#0D000000" : "#14FFFFFF"
    property string pressColor: nav.pressColor
    property string ownColor: settings.theme == 1 ? "#d9fdd2" : "#1D5C43"
    // "" for the theme's own: the C++ cards' empty picture boxes and album tiles take it.
    property string pageColor: nav.pageGrey ? "#181818" : ""
    property string theirColor: settings.theme == 1 ? "#E4E4E4" : ""
    property bool bright: settings.theme == 1
    property string theirBar: settings.theme == 1 ? "#C8C8C8" : "#6E6E6E"
    dataModel: list.chatCtl ? list.chatCtl.messages : null
    opacity: 0
    // The model is newest first: bottom to top opens the list at the newest message with no scroll call, and an older page is
    // appended at the visual top without moving the rows on screen.
    layout: StackListLayout {
        orientation: LayoutOrientation.BottomToTop
    }
    bottomPadding: zoom * ui.du(1.5)
    // The beginning is the bottom: a new message is followed only when the list was already there.
    stickToEdgePolicy: list.slidePin ? ListViewStickToEdgePolicy.None : ListViewStickToEdgePolicy.Beginning
    // The new message's slide (coming): in one go the list jumps to the bottom (the rows move up by the row's height and the
    // gap between cards) and is moved down as far, so nothing moves on screen; then it comes back up in 110 ms. The composer,
    // after the list, covers what is moved below it.
    property string slideId: ""
    // The row's latest height: the slide starts when it has held for 30 ms (slideSettle): a reused card reports
    // its old height, and its new layout comes within 17 ms.
    property real slideH: 0
    function slideMeasured(h) {
        slideGuard.stop()
        slideH = h
        slideSettle.start()
        return true
    }
    function slideIn(h) {
        slideGuard.stop()
        list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.None)
        list.translationY = h + zoom * ui.du(1)
        slideAnim.fromY = list.translationY
        slideAnim.play()
        return true
    }
    attachedObjects: [
        MapChooser {
            id: maps
        },
        // A tap chooses (dismissOnSelection), so there is no confirm button: no label, no button.
        SystemListDialog {
            id: albumDialog
            property variant ids: []
            property string one
            title: qsTr("Forward")
            confirmButton.label: ""
            cancelButton.label: qsTr("Cancel")
            dismissOnSelection: true
            onFinished: {
                if ((value == SystemUiResult.ItemSelection || value == SystemUiResult.ConfirmButtonSelection)
                        && selectedIndices.length > 0) {
                    list.forwardIds(selectedIndices[0] == 0 ? ids : [one])
                }
            }
        },
        ComponentDefinition {
            id: infoDef
            source: "MessageInfoPage.qml"
        },
        Timer {
            id: quoteFlash
            property string target
            interval: 1500
            singleShot: true
            onTimeout: {
                if (list.foundId == target) {
                    list.foundId = ""
                }
            }
        },
        FadeTransition {
            id: revealAnim
            target: list
            fromOpacity: 0
            toOpacity: 1
            duration: 120
            onEnded: list.revealing = false
        },
        Timer {
            id: jumpSettle
            interval: 1
            singleShot: true
            onTimeout: list.jumpSettling = false
        },
        Timer {
            id: revealGuard
            interval: 1500
            singleShot: true
            // A model still loading has no rows: the list stays hidden, so a slow first page isn't seen before it is placed.
            onTimeout: {
                if (list.chatCtl.messages && list.chatCtl.messages.loading) {
                    revealGuard.start()
                } else {
                    list.revealList()
                }
            }
        },
        TranslateTransition {
            id: slideAnim
            target: list
            toY: 0
            duration: 110
            easingCurve: StockCurve.CubicOut
            // The list is put back at the bottom first: a card that grew while it was pinned left it a few pixels off, and the next
            // message then found it not at the bottom.
            onEnded: {
                list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.None)
                list.slidePin = false
            }
        },
        Timer {
            id: slideSettle
            interval: 30
            singleShot: true
            onTimeout: {
                if (list.slideId == "") {
                    return
                }
                list.slideId = ""
                list.slideIn(list.slideH)
            }
        },
        // A new row no card measured (a day's header, a card not made): the list goes to it at once. 1 s: the
        // first card a chat makes after opening can come in after 650 ms.
        Timer {
            id: slideGuard
            interval: 1000
            singleShot: true
            onTimeout: {
                list.slideId = ""
                list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.None)
                list.slidePin = false
            }
        },
        ListScrollStateHandler {
            id: scrollState
            // Older pages are appends, so asking on every change can't cascade.
            onFirstVisibleItemChanged: list.chatCtl.nearTop(firstVisibleItem)
        }
    ]
    // The C++ cards (MessageCards.cpp) call the functions and read the properties above.
    listItemProvider: MessageCards {
        id: cardsProvider
    }
}
