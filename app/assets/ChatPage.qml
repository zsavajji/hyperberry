import bb.cascades 1.4
import bb.system 1.2
import bb.cascades.pickers 1.0
import hyperberry 1.0

Page {
    id: page
    property variant chat
    property bool playsStickers: true
    property variant composer: composerBar.field
    // openActionMenu() still opens the menu with the action bar hidden.
    actionBarVisibility: ChromeVisibility.Hidden
    property bool followOwn: false
    // The emoji picker takes the keyboard's place; only the composer's Emoji button closes it.
    property bool picking: false
    property string staged: ""
    property variant stagedInfo: ({})
    // The PNG a staged JPEG was made from ("" for none): Send as file sends it instead.
    property string stagedPng: ""
    property bool stagedJpeg: stagedPng == "" && /\.jpe?g$/i.test(staged)
    property string failedCmd: engine.failure.cmd || ""
    onFailedCmdChanged: {
        if (failedCmd == "msg.delete") {
            deleteFailed.show()
        } else if (failedCmd == "voice.play") {
            if (playerObj) playerObj.fail(engine.failure.code)
        } else if (failedCmd == "media.get") {
            if (engine.failure.code != "cancelled") {
                mediaFailed.show()
            }
        } else if (failedCmd == "msg.edit") {
            editFailed.show()
        } else if (failedCmd == "media.send") {
            if (engine.failure.code != "no_engine") {
                sendFailed.show() // no_engine: the outbox sends it again
            }
        } else if (failedCmd == "msg.forward") {
            forwardFailed.show()
        } else if (failedCmd == "msg.cancel") {
            if (engine.failure.code == "in_flight") {
                cancelFailed.show() // not_found, not_sending: the row has moved on
            }
        } else if (failedCmd == "msg.retry") {
            if (engine.failure.code != "not_found" && engine.failure.code != "not_failed") {
                retryFailed.show() // not_found, not_failed: the row has moved on
            }
        } else if (failedCmd == "poll.vote" || failedCmd == "poll.create") {
            page.reactBar() // ReactBar words these
        }
    }
    onChatChanged: {
        ctl.open(chat)
        revealGuard.start()
        if (chat.kind != 2) addAction(infoAction, ActionBarPlacement.InOverflow)
        if (chat.kind <= 1) addAction(pollAction, ActionBarPlacement.InOverflow)
        ctl.messages.itemAdded.connect(page.added)
        ctl.messages.newestComing.connect(page.coming)
        ctl.messages.loadingChanged.connect(page.loaded)
        ctl.messages.translateStalled.connect(page.translateStalled)
        media.ready.connect(page.mediaReady)
        media.pictureEdited.connect(page.stage)
        media.openFailed.connect(mediaFailed.show)
    }
    attachedObjects: [
        FilePicker {
            id: attachPicker
            type: FileType.Picture | FileType.Video | FileType.Music | FileType.Document | FileType.Other
            mode: FilePickerMode.Picker
            title: qsTr("Attach")
            onFileSelected: page.stage(selectedFiles[0])
        },
        ChatController {
            id: ctl
            link: engine
            outgoing: outbox
        },
        MediaOpener {
            id: media
            link: engine
        },
        MapChooser {
            id: maps
        },
        // ActionItem has no visible: added only for people, groups and channels.
        InfoAction {
            id: infoAction
            title: !page.chat ? "" : page.chat.kind == 0 ? qsTr("Contact info") : page.chat.kind == 3 ? qsTr("Channel info") : qsTr("Group info")
            chat: page.chat
            chatCtl: ctl
        },
        ComponentDefinition {
            id: pickerDef
            TranslatePicker {}
        },
        PollAction { id: pollAction; jid: page.chat ? page.chat.jid : "" },
        ComponentDefinition {
            id: callPickDef
            source: "CallPickPage.qml"
        },
        ComponentDefinition {
            id: stickersDef
            source: "StickersPage.qml"
        },
        SystemToast {
            id: notSent
            body: qsTr("Not sent: HyperBerry is reconnecting. Try again in a moment.")
        },
        // The player, recorder and the search, reaction and staged bars are made at first use, which keeps the page's build short.
        // A definition makes only Cascades' own objects ("root object must inherit from bb::cascades::BaseObject"), which a MediaPlayer
        // and an AudioRecorder aren't: each sits in a Container that is never shown.
        ComponentDefinition {
            id: playerDef
            Container {
                property alias part: voicePlayer
                visible: false
                attachedObjects: VoicePlayer {
                    id: voicePlayer
                    jid: page.chat ? page.chat.jid : ""
                    onFailed: voiceFailed.show()
                    onOffline: notSent.show()
                }
            }
        },
        ComponentDefinition {
            id: recorderDef
            Container {
                property alias part: voiceRecorder
                visible: false
                attachedObjects: Recorder {
                    id: voiceRecorder
                    onFailed: notSent.show()
                }
            }
        },
        // send()'s second half, after the field's clear has reached the input server (a 0 ms timer may run before it does).
        Timer {
            id: sendLater
            interval: 50
            singleShot: true
            onTimeout: page.sendNow()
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
        ComponentDefinition {
            id: searchDef
            SearchBar {
                jid: page.chat ? page.chat.jid : ""
                onJump: page.jump(id)
                onClosed: list.foundId = ""
            }
        },
        ComponentDefinition {
            id: translateDef
            TranslateDialog {
                chatCtl: ctl
                // The chat's live language (the model re-reads it), not page.chat's, which is as it was at the open.
                defaultLang: ctl.messages && ctl.messages.translate ? ctl.messages.translate : phoneLocale.language
            }
        },
        ComponentDefinition {
            id: reactDef
            ReactBar {
                jid: page.chat ? page.chat.jid : ""
            }
        },
        ComponentDefinition {
            id: stagedDef
            StagedBar {
                info: page.stagedInfo
                canFile: page.stagedPng != "" || page.stagedJpeg
                canEdit: page.stagedPng != "" || /\.(jpe?g|png|gif|bmp|mp4|3gp|mov)$/i.test(page.staged)
                onEdit: media.editPicture(page.stagedPng != "" ? page.stagedPng : page.staged)
                onCancelled: page.unstage()
            }
        },
        SystemToast {
            id: translateWarning
        },
        SystemToast {
            id: mediaFailed
            body: qsTr("Couldn't open this file")
        },
        SystemToast {
            id: voiceFailed
            body: qsTr("Couldn't play this voice note")
        },
        SystemToast {
            id: deleteFailed
            body: qsTr("Not deleted: HyperBerry is reconnecting. Try again in a moment.")
        },
        SystemToast {
            id: editFailed
            body: qsTr("Couldn't edit this message")
        },
        SystemToast {
            id: sendFailed
            body: qsTr("Couldn't send this file")
        },
        SystemToast {
            id: forwardFailed
            body: qsTr("Couldn't forward this message")
        },
        SystemToast {
            id: cancelFailed
            body: qsTr("Not cancelled: it is already being sent")
        },
        SystemToast {
            id: retryFailed
            body: qsTr("Couldn't send it again")
        },
        // The card is hidden already; the request goes when the toast closes. Deletes while it shows join one batch (show() on a
        // showing toast keeps it up), and Undo takes them all back.
        SystemToast {
            id: deletedToast
            body: qsTr("Message deleted")
            button.label: qsTr("Undo")
            autoUpdateEnabled: true
            onFinished: {
                if (value == SystemUiResult.ButtonSelection) {
                    ctl.undoDelete()
                } else {
                    ctl.commitDelete()
                }
            }
        },
        RevokeDialog {
            id: revokeDialog
            chatCtl: ctl
            onNotSent: deleteFailed.show()
        }
    ]
    actions: [
        ActionItem {
            title: qsTr("Search")
            imageSource: "asset:///images/search.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: page.searchBar().open()
        },
        ActionItem {
            title: qsTr("Translate…")
            imageSource: "asset:///images/translate_action.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                if (!page.pickerObj) {
                    page.pickerObj = pickerDef.createObject(page)
                }
                page.pickerObj.pick(page.chat.jid, ctl.messages ? ctl.messages.translate : "")
            }
        },
        PinnedAction {
            chatCtl: ctl
            onJump: page.jump(id)
        }
    ]
    keyListeners: KeyListener {
        onKeyPressed: page.typeKey(event)
    }
    // The picker is created at the first open: about 1,400 cells of model.
    onPickingChanged: {
        if (!picking) {
            return
        }
        if (!pickerSlot.delegateActive) {
            pickerSlot.delegateActive = true
        }
        emojis.refresh()
    }
    // Keeps the field focused, so the keyboard still types into it.
    function picked(emoji) {
        composer.editor.insertPlainText(emoji)
        emojis.use(emoji)
        composer.requestFocus()
    }
    property variant playerObj
    property bool atEar: page.playerObj ? page.playerObj.atEar : false
    property variant recorderObj
    property variant searchObj
    property variant reactObj
    property variant stagedObj
    property variant translateObj
    property variant pickerObj
    // A string: an object in a variant property is copied at each read, so a key set on it is lost.
    property string warned: ""
    // Other codes, offline above all, are not worth a toast (MessageModel retries the ones that may pass, itself).
    function translateStalled(code) {
        var words = code == "rate_limited" ? qsTr("The translation service is busy. The messages will be translated when it answers again.")
                  : code == "no_key" ? qsTr("Set up the translation service in Settings")
                  : code == "unsupported" ? qsTr("This service can't translate into this language") : ""
        if (words == "" || warned.indexOf("|" + code) >= 0) {
            return
        }
        warned += "|" + code
        translateWarning.body = words
        translateWarning.show()
    }
    function player() {
        if (!playerObj) {
            var holder = playerDef.createObject()
            partSlot.add(holder)
            var p = holder.part
            ctl.voiceReady.connect(p.ready)
            playerObj = p
        }
        return playerObj
    }
    function recorder() {
        if (!recorderObj) {
            var holder = recorderDef.createObject()
            partSlot.add(holder)
            var r = holder.part
            ctl.voiceCancelled.connect(r.dropped)
            recorderObj = r
        }
        return recorderObj
    }
    function searchBar() {
        if (!searchObj) {
            var b = searchDef.createObject()
            searchSlot.add(b)
            searchObj = b
        }
        return searchObj
    }
    function reactBar() {
        if (!reactObj) {
            var b = reactDef.createObject()
            reactSlot.add(b)
            reactObj = b
        }
        return reactObj
    }
    function translateDialog() {
        if (!translateObj) {
            var d = translateDef.createObject(page)
            ctl.translated.connect(d.got)
            ctl.translateFailed.connect(d.failed)
            translateObj = d
        }
        return translateObj
    }
    function stagedBar() {
        if (!stagedObj) {
            var b = stagedDef.createObject()
            stagedSlot.add(b)
            stagedObj = b
        }
        return stagedObj
    }
    property bool typed: false
    property bool recording: !!recorderObj && recorderObj.recording
    property bool mic: !recording && staged == "" && !typed
    property string sendingText
    property variant sendingMentions: []
    // The field is cleared first and the send goes a moment later: the keyboard types into the input server's copy of the text, and a
    // clear made after the send's work conflicted with what was typed meanwhile, which was dropped ("ClientDocument::Merge dropped due to conflict").
    function send() {
        if (sendLater.running || (staged == "" && composer.text.trim() == "")) {
            return
        }
        sendingText = composer.text
        sendingMentions = mentionBar.take(sendingText)
        composer.text = ""
        page.picking = false
        sendLater.start()
    }
    function sendNow() {
        var text = sendingText.trim()
        var editing = ctl.editing
        // Set before the send: the outbox puts the row in at once, inside it, and a flag set after it stayed up for the next row.
        page.followOwn = !editing
        if (staged != "") {
            page.sendStaged(text)
        } else if (!ctl.send(sendingText, sendingMentions)) {
            page.followOwn = false
            composer.text = sendingText
            mentionBar.mentioned = sendingMentions
            notSent.show()
            return
        }
        page.unstage()
        ctl.cancelReply()
    }
    // A photo's or a video's caption rides in the message; the other kinds' text follows as a message.
    function sendStaged(text) {
        // As file: the PNG itself (the engine sends it as a document by its extension), or the JPEG with `file`; the text follows it.
        var asFile = page.stagedBar().asFile && (stagedPng != "" || stagedJpeg)
        var picture = stagedInfo.picture && !asFile
        var args = {"chat": chat.jid, "path": asFile && stagedPng != "" ? stagedPng : staged}
        if (asFile && stagedPng == "") {
            args.file = true
        }
        if (ctl.quoteId()) {
            args.quote = ctl.quoteId()
        }
        // The engine decodes no picture: a photo's thumbnail and size come from here.
        var info = media.photoInfo(staged)
        if (info.width) {
            args.width = info.width
            args.height = info.height
        }
        if (info.thumb) {
            args.thumb = info.thumb
        }
        // A video goes with a play mark on grey for a thumbnail, so the phone that gets it shows a video, not a grey box.
        var ext = staged.substring(staged.lastIndexOf(".") + 1).toLowerCase()
        if (ext == "mp4" || ext == "3gp" || ext == "mov") {
            var poster = media.videoPoster()
            if (poster) {
                args.thumb = poster
            }
        }
        if (picture && text) {
            args.caption = text
        }
        outbox.send("media.send", args)
        if (!picture && text) {
            // The file carries the reply; the text after it is plain.
            ctl.cancelReply()
            ctl.send(text)
        }
    }
    function stage(path) {
        // A PNG goes as a photo, made a JPEG as the story picker does: the engine sends a .png as a file.
        // The picker can't say which of its tabs the file came from, so every PNG does (and a failed one stays a file).
        var png = ""
        if (/\.png$/i.test(path)) {
            var jpg = media.asJpeg(path)
            if (jpg) {
                png = path
                path = jpg
            }
        }
        var info = media.fileInfo(path)
        if (!info.name) {
            return
        }
        staged = path
        stagedPng = png
        page.stagedBar().asFile = false
        stagedInfo = info
        composer.requestFocus()
    }
    function share(path, text) {
        if (text) {
            composer.text = text
        }
        if (path) {
            stage(path)
        }
    }
    function unstage() {
        staged = ""
        stagedPng = ""
        stagedInfo = {}
    }
    // Our own message is followed even when the list was scrolled up, by scrolling once its row is in: a scroll at send left the card below the screen.
    // A new message at the bottom slides in: coming() stops the list sticking to the bottom (slidePin), so the row lands below the screen and
    // nothing on it moves; the card's own height (slideIn, from MessageCard::onLaidOut) is exact, while a guess made the rows jump.
    property bool slidePin: false
    function coming() {
        if (!page.listHidden && scrollState.atBeginning) {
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
            var row = ctl.messages.data(indexPath)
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
    function jump(id) {
        list.foundId = id
        // A chat just opened has no messages for 50 ms (the first page comes after the push): wait for it.
        if (ctl.messages.loading) {
            page.jumpPending = id
            return
        }
        var i = ctl.messages.reveal(id)
        if (i >= 0) {
            list.scrollToItem([i], ScrollAnimation.None)
        }
    }
    property string jumpPending: ""
    function loaded() {
        if (ctl.messages.loading) {
            return
        }
        if (page.jumpPending != "") {
            var id = page.jumpPending
            page.jumpPending = ""
            page.jump(id)
        }
        revealList()
    }
    // Set by openMedia for the video being fetched: a newer get replaces an older, so these are the ones that land.
    property real videoRatio: 0.75
    property bool videoGif: false
    function mediaReady(msgId, kind, path) {
        if (kind == "photo") {
            nav.showPhoto(path)
        } else if (kind == "video") {
            nav.showVideo(path, page.videoRatio, page.videoGif)
        } else if (!media.openFile(path)) {
            mediaFailed.show()
        }
    }
    // Every key, the first included, goes through the input method (auto-capitals, Alt and Shift), which a KeyListener bypasses.
    function focusComposer() {
        if (chat.kind != 3) composer.requestFocus()
    }
    // Typing anywhere on the page goes to the field. A key reaches the page only when the field doesn't have the focus: it goes in at the
    // end, and the field takes over from the next key. Modifiers, Sym and Delete arrive cut to their low byte with a keycap of 0xE000 or
    // more; control characters (Enter, Backspace) and Ctrl shortcuts aren't text.
    function typeKey(event) {
        // The search field and the composer are inside the page, so their keys come here too (the composer typed letters twice);
        // a channel has no composer.
        if ((searchObj && searchObj.typing) || composer.focused || page.chat.kind == 3) {
            return
        }
        var c = event.unicode
        if (event.keycap >= 0xE000 || event.ctrlPressed || c.length == 0 || c < " " || c == "\u007f") {
            return
        }
        composer.text = composer.text + c
        composer.requestFocus()
        composer.editor.cursorPosition = composer.text.length
    }
    titleBar: ChatTitleBar {
        visibility: page.atEar ? ChromeVisibility.Hidden : ChromeVisibility.Visible
        chat: page.chat
        status: ctl.messages && ctl.messages.translating ? qsTr("Translating…") : ctl.status
        members: ctl.groupInfo.participants ? ctl.groupInfo.participants.length : 0
        onTapped: infoAction.showInfo()
        // Only while this page is on top: a second tap during the slide out popped the chat list too, the last page, and left the app black.
        onBack: {
            if (nav.top == page) {
                nav.pop()
            }
        }
        onGroupCall: page.pickGroupCall()
    }
    function pickGroupCall() {
        var p = callPickDef.createObject()
        p.load(page.chat.jid)
        p.done.connect(page.callPlaced)
        nav.push(p)
    }
    function callPlaced() {
        nav.pop()
    }
    function openStickers() {
        var stickers = stickersDef.createObject()
        stickers.picked.connect(page.sendSticker)
        nav.push(stickers)
    }
    function sendSticker(hash) {
        var args = {"chat": chat.jid, "hash": hash}
        if (ctl.quoteId()) {
            args.quote = ctl.quoteId()
        }
        page.followOwn = true
        outbox.send("sticker.send", args)
        ctl.cancelReply()
        page.picking = false
        nav.pop()
    }
    // At the ear, a voice note playing: the screen goes black and takes no touch; the title bar hides, so the black covers it all.
    Container {
        background: nav.pageBackground
        layout: DockLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            layout: StackLayout {
                orientation: LayoutOrientation.TopToBottom
            }
            Container {
                id: searchSlot
                horizontalAlignment: HorizontalAlignment.Fill
            }
            Container {
                id: partSlot
                visible: false
            }
            Container {
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                layout: DockLayout {}
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                ListView {
                    id: list
                    // Filled: a DockLayout's child sits at its top left, at its own size, otherwise.
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Fill
                    function reply(msg) {
                        ctl.reply(msg)
                        composer.requestFocus()
                    }
                    function copy(text) {
                        ctl.copy(text)
                    }
                    function translate(msg) {
                        if (msg.translated) {
                            page.translateDialog().showOriginal(msg)
                        } else {
                            page.translateDialog().ask(msg)
                        }
                    }
                    function star(msg) {
                        engine.request("msg.star", {"chat": page.chat.jid, "id": msg.id, "star": !msg.starred})
                    }
                    function fave(msg) {
                        engine.request("sticker.fave", {"chat": page.chat.jid, "id": msg.id, "on": !msg.fave})
                    }
                    function forward(msg) {
                        nav.forwardPick({"chat": page.chat.jid, "id": msg.id})
                    }
                    function edit(msg) {
                        page.unstage()
                        ctl.edit(msg)
                        composer.text = msg.text
                        composer.requestFocus()
                        composer.editor.cursorPosition = msg.text.length
                    }
                    function openStory(msg) {
                        nav.showStory(msg.storyPoster, msg.quote)
                    }
                    function openQuote(msg) {
                        page.jump(msg.quoteId)
                        quoteFlash.target = msg.quoteId
                        quoteFlash.start()
                    }
                    function openPerson(jid, name) {
                        infoAction.showPerson(jid, name)
                    }
                    function react(msg) {
                        page.reactBar().open(msg)
                    }
                    function whoReacted(id) {
                        page.reactBar().who(id)
                    }
                    function vote(id, options) {
                        engine.request("poll.vote", {"chat": page.chat.jid, "id": id, "options": options})
                    }
                    function showVoters(text) {
                        page.reactBar().say(text)
                    }
                    property string playingId: page.playerObj ? page.playerObj.playingId : ""
                    property string foundId
                    property string loadingId: page.playerObj ? page.playerObj.loadingId : ""
                    property bool paused: page.playerObj ? page.playerObj.paused : false
                    property int posMs: page.playerObj ? page.playerObj.posMs : 0
                    property int durMs: page.playerObj ? page.playerObj.durMs : 0
                    function playVoice(msg) {
                        page.player().toggle(msg.id)
                    }
                    function seekVoice(msg, ms) {
                        page.player().seek(msg.id, ms)
                    }
                    function playedWave(data, bars) {
                        return ctl.playedWave(data, bars)
                    }
                    // Always through media.get: it answers at once when the file is here, and fetches it again when it was moved out of Downloads.
                    property string mediaLoadingId: media.loadingId
                    // 0 until bytes arrive; the text reads "1.2 MB / 23 MB".
                    property real mediaProgress: media.progress
                    property string mediaProgressText: media.progressText
                    property variant joiner: invites // for the cards, which see no context objects
                    function openMedia(msg) {
                        if (msg.media == "location") {
                            maps.choose(msg.lat, msg.lon, msg.place)
                        } else if (msg.media == "contact") {
                            media.importContact(msg.vcard)
                        } else if (media.loadingId == msg.id) {
                            media.cancel()
                        } else {
                            page.videoRatio = msg.ratio > 0 ? msg.ratio : 0.75
                            page.videoGif = !!msg.gif
                            media.get(page.chat.jid, msg.id, msg.media)
                        }
                    }
                    function showAlbum(members) {
                        nav.showAlbum(list, members)
                    }
                    function deleteForMe(id) {
                        ctl.deleteForMe(id)
                        deletedToast.show()
                    }
                    function deleteForEveryone(id) {
                        revokeDialog.msgId = id
                        revokeDialog.show()
                    }
                    function cancelSending(id) {
                        ctl.cancelSending(id)
                    }
                    function retrySending(id) {
                        ctl.retrySending(id)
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
                    dataModel: ctl.messages
                    opacity: 0
                    // The model is newest first: bottom to top opens the list at the newest message with no scroll call, and an older page is
                    // appended at the visual top without moving the rows on screen.
                    layout: StackListLayout {
                        orientation: LayoutOrientation.BottomToTop
                    }
                    bottomPadding: zoom * ui.du(1.5)
                    // The beginning is the bottom: a new message is followed only when the list was already there.
                    stickToEdgePolicy: page.slidePin ? ListViewStickToEdgePolicy.None : ListViewStickToEdgePolicy.Beginning
                    // The new message's slide (page.coming): in one go the list jumps to the bottom (the rows move up by the row's height and the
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
                        FadeTransition {
                            id: revealAnim
                            target: list
                            fromOpacity: 0
                            toOpacity: 1
                            duration: 120
                            onEnded: page.revealing = false
                        },
                        Timer {
                            id: revealGuard
                            interval: 1500
                            singleShot: true
                            // A model still loading has no rows: the list stays hidden, so a slow first page isn't seen before it is placed.
                            onTimeout: {
                                if (ctl.messages && ctl.messages.loading) {
                                    revealGuard.start()
                                } else {
                                    page.revealList()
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
                                page.slidePin = false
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
                                page.slidePin = false
                            }
                        },
                        ListScrollStateHandler {
                            id: scrollState
                            // Older pages are appends, so asking on every change can't cascade.
                            onFirstVisibleItemChanged: ctl.nearTop(firstVisibleItem)
                            onAtBeginningChanged: ctl.setAtBottom(atBeginning)
                        }
                    ]
                    // The C++ cards (MessageCards.cpp) call the functions and read the properties above.
                    listItemProvider: MessageCards {
                        id: cardsProvider
                    }
                }
                EmptyNote {
                    model: ctl.messages
                    placing: page.listHidden
                }
            }
            Container {
                id: reactSlot
                horizontalAlignment: HorizontalAlignment.Fill
            }
            MentionBar {
                id: mentionBar
                people: page.chat && page.chat.kind == 1 && ctl.groupInfo.participants ? ctl.groupInfo.participants : []
                field: composer
            }
            ReplyBar {
                name: ctl.replyName
                quote: ctl.replyText
                editing: ctl.editing
                onCancelled: {
                    if (ctl.editing) {
                        composer.text = ""
                    }
                    ctl.cancelReply()
                }
            }
            Container {
                id: stagedSlot
                horizontalAlignment: HorizontalAlignment.Fill
            }
            RecordingBar {
                visible: page.recording
                clock: page.recorderObj ? page.recorderObj.clock : ""
            }
            ControlDelegate {
                id: pickerSlot
                source: "EmojiPicker.qml"
                delegateActive: false
                visible: page.picking
                horizontalAlignment: HorizontalAlignment.Fill
                onControlChanged: {
                    if (control) {
                        control.picked.connect(page.picked)
                        control.hasStickers = true
                        control.stickers.connect(page.openStickers)
                    }
                }
            }
            // Last: the picker above it takes the keyboard's place, as stock.
            Composer {
                id: composerBar
                mic: page.mic
                recording: page.recording
                readOnly: page.chat ? page.chat.kind == 3 : false
                onEmoji: page.picking = !page.picking
                onDiscard: page.recorder().discard()
                onAttach: attachPicker.open()
                onSend: page.mic ? page.recorder().start() : page.recording ? page.recorder().finish() : page.send()
                // Off, Enter is a new line: the key still submits, so the field keeps its focus.
                onSubmitted: settings.enterSends ? page.send() : composer.editor.insertPlainText("\n")
                // The field's text notifies only when committed, so mic follows this.
                onChanging: {
                    page.typed = /\S/.test(text)
                    mentionBar.find(text)
                    ctl.composing(text)
                }
                onMenu: page.openActionMenu()
                // The Classic's trackpad: the field has the focus, so a swipe moves its cursor. With nothing typed, an up or down swipe scrolls
                // the messages instead; sideways it still reaches the buttons. The Passport's keyboard doesn't scroll a chat: the field keeps its touches.
                eventHandlers: TrackpadScroll {
                    list: list
                    bottomToTop: true
                    on: !page.typed
                }
            }
        }
        Container {
            visible: page.atEar
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            background: Color.Black
            onTouch: {}
        }
    }
}
