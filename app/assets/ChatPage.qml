import bb.cascades 1.4
import bb.system 1.2
import bb.cascades.pickers 1.0
import hyperberry 1.0

// One chat (PLAN.md §7, step 3.1): a FreeForm title bar with the tile, name and status line, and
// the messages as cards. chat is a ChatListModel row, set right after createObject().
Page {
    id: page
    property variant chat
    // Read by main.qml: animated stickers play only while this page is on top.
    property bool playsStickers: true
    // The composer's TextArea (Composer.qml): text, editor and requestFocus() are used all over this page.
    property variant composer: composerBar.field
    // Back is in the title bar and the composer is ours: nothing left for the bar. openActionMenu()
    // still opens the ⋮ menu with it hidden (Q10).
    actionBarVisibility: ChromeVisibility.Hidden
    // Set by a send until our row goes in at the bottom.
    property bool followOwn: false
    // The emoji picker is open, in the keyboard's place; only the composer's Emoji button closes it.
    property bool picking: false
    // The file picked to send, waiting for Send (step 6.4), and MediaOpener.fileInfo's of it.
    property string staged: ""
    property variant stagedInfo: ({})
    // The PNG a staged JPEG was made from ("" for none): Send as file sends it instead.
    property string stagedPng: ""
    // The staged file is a JPEG of the user's own (not one made from a PNG): it can go as a file too.
    property bool stagedJpeg: stagedPng == "" && /\.jpe?g$/i.test(staged)
    property string failedCmd: engine.failure.cmd || ""
    onFailedCmdChanged: {
        if (failedCmd == "msg.delete") {
            deleteFailed.show()
        } else if (failedCmd == "voice.play") {
            // ponytail: a failure names no request, so a voice note's failure while an audio file is converting is taken as the file's.
            if (page.audioReq != "") {
                page.audioReq = ""
                if (!media.openFile(page.audioFile)) mediaFailed.show()
            } else if (playerObj) {
                playerObj.fail(engine.failure.code)
            }
        } else if (failedCmd == "media.get") {
            if (engine.failure.code != "cancelled") {
                mediaFailed.show()
            }
        } else if (failedCmd == "msg.edit") {
            editFailed.show()
        } else if (failedCmd == "media.send") {
            if (engine.failure.code != "no_engine") {
                sendFailed.show() // copy_failed (the engine couldn't keep the file), or a file it refuses; no_engine: the outbox sends it again
            }
        } else if (failedCmd == "msg.forward") {
            forwardFailed.show()
        } else if (failedCmd == "msg.cancel") {
            if (engine.failure.code == "in_flight") {
                cancelFailed.show() // not_found and not_sending: the row has moved on, and shows it
            }
        } else if (failedCmd == "msg.retry") {
            if (engine.failure.code != "not_found" && engine.failure.code != "not_failed") {
                retryFailed.show() // those two: the row has moved on, and shows it
            }
        } else if (failedCmd == "poll.vote" || failedCmd == "poll.create") {
            page.reactBar() // its own failedCmd words these (ReactBar.qml)
        }
    }
    onChatChanged: {
        ctl.open(chat)
        // The list starts hidden (listHidden): the guard shows it whatever happens, from the open on.
        revealGuard.start()
        if (chat.kind != 2) addAction(infoAction, ActionBarPlacement.InOverflow)
        if (chat.kind <= 1) addAction(pollAction, ActionBarPlacement.InOverflow)
        ctl.messages.itemAdded.connect(page.added)
        ctl.messages.newestComing.connect(page.coming)
        ctl.messages.loadingChanged.connect(page.loaded)
        ctl.messages.translateStalled.connect(page.translateStalled)
        media.ready.connect(page.mediaReady)
        ctl.voiceReady.connect(page.audioReady)
        media.pictureEdited.connect(page.stage) // the editor's file is staged in place, the caption (the composer's text) kept
        media.openFailed.connect(mediaFailed.show)
    }
    attachedObjects: [
        // Attach (step 6.2): the system's picker, every file type; the engine sends by the extension.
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
        // A received photo, video, audio file or document (step 6.1): MediaOpener fetches the file
        // and hands it to the system; a photo opens in our viewer instead (nav.showPhoto).
        MediaOpener {
            id: media
            link: engine
        },
        // A location (step 6.5c): asks which maps app opens it, every time.
        MapChooser {
            id: maps
        },
        // Added for people, groups and channels (ActionItem has no visible).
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
        // The player, the recorder and the search, reaction and staged bars are made at their first use, by
        // the functions of their names: together they were 135 of the 215 ms a chat's page took to build
        // before it could slide in, at every open (Q10, 0.1.1.313).
        // Each in a Container that is never shown: a definition makes only Cascades' own objects ("root object
        // must inherit from bb::cascades::BaseObject"), which a MediaPlayer and an AudioRecorder aren't, so made
        // bare they came back null and a voice note's tap did nothing (Q10, 0.1.1.314 and 315).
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
        // The tint of a quote's jump goes after a moment, unless a search took it over meanwhile.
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
                // The original PNG when the staged JPEG was made from one.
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
        // Delete for me: the card is already hidden, the request goes when the toast closes. Several
        // deletes while it shows join one batch (show() on a showing toast keeps it up), and Undo
        // takes them all back.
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
        // Every kind of chat, channels too. Opened with the language the model has now.
        ActionItem {
            title: qsTr("Translate…")
            imageSource: "asset:///images/translate_action.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            // The picker is made at its first use, like translateDialog().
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
    // The first open creates the picker (about 1,400 cells' worth of model, none of them controls).
    onPickingChanged: {
        if (!picking) {
            return
        }
        if (!pickerSlot.delegateActive) {
            pickerSlot.delegateActive = true
        }
        emojis.refresh()
    }
    // Inserts at the cursor and keeps the field focused, so the Q10 keyboard still types into it.
    function picked(emoji) {
        composer.editor.insertPlainText(emoji)
        emojis.use(emoji)
        composer.requestFocus()
    }
    property variant playerObj
    // A voice note plays at the ear (VoicePlayer.atEar: the sensor near, and on in Settings).
    property bool atEar: page.playerObj ? page.playerObj.atEar : false
    property variant recorderObj
    property variant searchObj
    property variant reactObj
    property variant stagedObj
    property variant translateObj
    property variant pickerObj
    // The codes already warned about in this opening of the chat, "|" before each: the warning shows once for each.
    // A string: an object in a variant property is copied at each read, so a key set on it is lost.
    property string warned: ""
    // In-place translation failed (MessageModel retries the ones that may pass, itself). The other codes, offline above all, are
    // not worth a toast.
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
            partSlot.add(holder) // the page's, so it goes with the page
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
    // The translation dialog, made at its first use; its parent is the page, which it goes with.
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
    // A staged file goes instead of a text (step 6.4).
    property string sendingText
    property variant sendingMentions: []
    // The field is cleared first and the send goes a moment later: the keyboard types into the input server's copy of the
    // text while the UI thread works, and a clear made after the send's work (the outbox's file, the new row) conflicted with
    // what was typed meanwhile, which was dropped ("ClientDocument::Merge dropped due to conflict", the Q20, 2026-11-30).
    function send() {
        if (sendLater.running || (staged == "" && composer.text.trim() == "")) {
            return
        }
        sendingText = composer.text
        sendingMentions = mentionBar.take(sendingText)
        composer.text = ""
        page.picking = false // sent, the emoji picker closes (the user's ask, 2026-11-17)
        sendLater.start()
    }
    function sendNow() {
        var text = sendingText.trim()
        var editing = ctl.editing
        // Before the send: the outbox puts the row in at once, inside it (it came with the engine's event before, after
        // this function), and a flag set after it stayed up for the next row, whoever's.
        page.followOwn = !editing // an edit adds no row to follow
        // A staged file and a plain text go through the outbox, which keeps them whatever the engine does; only an edit
        // needs the engine now, and then the text stays in the composer.
        if (staged != "") {
            page.sendStaged(text)
        } else if (!ctl.send(sendingText, sendingMentions)) {
            // An edit with the engine down: the text goes back, with its mentions.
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
        // As file: the PNG itself, which the engine sends as a document by its extension, or the JPEG with `file`; the
        // text follows it.
        var asFile = page.stagedBar().asFile && (stagedPng != "" || stagedJpeg)
        var picture = stagedInfo.picture && !asFile
        var args = {"chat": chat.jid, "path": asFile && stagedPng != "" ? stagedPng : staged}
        if (asFile && stagedPng == "") {
            args.file = true
        }
        if (ctl.quoteId()) {
            args.quote = ctl.quoteId()
        }
        // A photo's thumbnail and size come from here: the engine decodes no picture (step 6.3).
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
    // The picker's file waits in the staged bar; what is typed is its caption.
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
    // A file or text from the phone's Share menu (SharePage.qml): staged as the picker's file, the
    // text in the composer, both waiting for Send.
    function share(path, text) {
        if (text) {
            composer.text = text
        }
        if (path) {
            stage(path)
        }
    }
    // Drops the file; the composer keeps its text.
    function unstage() {
        staged = ""
        stagedPng = ""
        stagedInfo = {}
    }
    // Our own message is followed even when the list was scrolled up. Scrolling once the row is in:
    // a scroll before it, at send, left the new card below the screen, while an incoming one at the
    // bottom was followed by the stick-to-edge policy (Q10, 2026-10-31).
    // A new message, ours or theirs, while the list was at the bottom slides in instead of popping in (the user, 2026-11-20).
    // Before it goes in (coming, MessageModel's newestComing) the list stops sticking to the bottom (slidePin), so the row
    // lands below the screen and nothing on it moves; its card, once laid out, gives its exact height (slideIn, from
    // MessageCard::onLaidOut). A guess moved the rows before the list had the row in: they jumped down, then up. Ours while
    // scrolled up jumps to it, as before.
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
            cardsProvider.slideRow(list.slideId) // a card already showing it reports now (MessageCards::slideRow)
        } else if (followOwn) {
            followOwn = false
            list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.None)
        }
    }
    // The list is placed out of sight, in every chat (the user, 2026-11-20): a chat opening drew its first page, then faded,
    // then drew it again, since the list was hidden only once the page was in. So the list starts hidden (opacity 0 below)
    // and is shown, fading in, once the first page is in (loaded), or after 1.5 s whatever happened (revealGuard, started by
    // onChatChanged). A later load of the same chat finds the list showing.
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
    // A search match (step 5.10): its day is loaded if it wasn't, then it's scrolled to and tinted.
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
    // The shape and kind of the video being fetched (openMedia sets them): a newer get replaces an older, so these are
    // the ones that land.
    property real videoRatio: 0.75
    property bool videoGif: false
    // The voice.play request for an audio file opening in our player, and its downloaded file.
    property string audioReq: ""
    property string audioFile: ""
    // A photo, a video and an audio file open in our viewers, anything else in the system's app for its type.
    function mediaReady(msgId, kind, path) {
        if (kind == "photo") {
            nav.showPhoto(path)
        } else if (kind == "video") {
            nav.showVideo(path, page.videoRatio, page.videoGif)
        } else if (kind == "audio" || /\.(ogg|oga|opus|mp3|m4a|aac|amr|wav|flac)$/i.test(path)) {
            page.audioFile = path
            page.audioReq = engine.request("voice.play", {"chat": page.chat.jid, "id": msgId})
            if (page.audioReq == "" && !media.openFile(path)) {
                mediaFailed.show()
            }
        } else if (!media.openFile(path)) {
            mediaFailed.show()
        }
    }
    // ChatController's voiceReady: the engine's answer for the audio file, which plays in our viewer. The voice player's
    // own replies carry other ids.
    function audioReady(id, path) {
        if (page.audioReq != "" && id == page.audioReq) {
            page.audioReq = ""
            nav.showAudio(path, page.audioFile, page.audioFile.substring(page.audioFile.lastIndexOf("/") + 1))
        }
    }
    // Called by ChatsPage once the page is pushed: every key, the first included, goes through the
    // input method (auto-capitals, Alt and Shift), which a KeyListener bypasses (bb10-pitfalls).
    function focusComposer() {
        if (chat.kind != 3) composer.requestFocus()
    }
    // On the Q10, typing anywhere on the page goes to the field (step 3.2). A key reaches the page only
    // when the field doesn't have the focus: it goes in at the end, and the field takes over from the
    // next key. Modifiers, Sym and Delete arrive cut to their low byte with a keycap of 0xE000 or more
    // (bb10-pitfalls); control characters (Enter, Backspace) and Ctrl shortcuts aren't text.
    function typeKey(event) {
        // The search field and the composer (Composer.qml) are inside the page, so their keys come here too
        // (Q10, 0.0.1.122; the composer typed letters twice, 0.0.1.231); and a channel has no composer.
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
        // While the chat's messages are being translated the line says so: a page can take the service a while.
        status: ctl.messages && ctl.messages.translating ? qsTr("Translating…") : ctl.status
        members: ctl.groupInfo.participants ? ctl.groupInfo.participants.length : 0
        onTapped: infoAction.showInfo()
        // Only while this page is on top: a second tap during the slide out popped the chat list too, the last page,
        // and left the app black (found in Tengram, the same code, 2026-11-17).
        onBack: {
            if (nav.top == page) {
                nav.pop()
            }
        }
        onGroupCall: page.pickGroupCall()
    }
    // A group call (step 7d.G4): who to ring is picked on a page of its own; it pops once the call
    // is asked for, and the call screen opens on the engine's first call event.
    function pickGroupCall() {
        var p = callPickDef.createObject()
        p.load(page.chat.jid)
        p.done.connect(page.callPlaced)
        nav.push(p)
    }
    function callPlaced() {
        nav.pop()
    }
    // The sticker page, pushed over this one from the emoji picker's Stickers button; a tap there sends and closes it
    // (sendSticker).
    function openStickers() {
        var stickers = stickersDef.createObject()
        stickers.picked.connect(page.sendSticker)
        nav.push(stickers)
    }
    // A sticker is a message of its own, the reply quote going with it. It goes at once, and the sticker page closes, and the
    // emoji picker under it, as after a send.
    function sendSticker(hash) {
        var args = {"chat": chat.jid, "hash": hash}
        if (ctl.quoteId()) {
            args.quote = ctl.quoteId()
        }
        page.followOwn = true // before the send, as send()'s
        outbox.send("sticker.send", args)
        ctl.cancelReply()
        page.picking = false
        nav.pop()
    }
    // At the ear, a voice note playing: the screen goes black and takes no touch, as the call screen does (the
    // user's ask, 2026-11-16); the title bar hides, so the black covers it all. The action bar is hidden already.
    Container {
        // The page colour the user picked (Settings > Appearance > Dark background).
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
            // Holds the player's and the recorder's containers; nothing in it shows.
            Container {
                id: partSlot
                visible: false
            }
            // The list, and over it the note of an empty chat.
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
                    // The C++ cards call these functions on the list: the long-press menu's actions, a mention's
                    // tap, the reactions' chip.
                    function reply(msg) {
                        ctl.reply(msg)
                        composer.requestFocus()
                    }
                    function copy(text) {
                        ctl.copy(text)
                    }
                    // Translate: a message already shown translated gives its original, any other its translation.
                    function translate(msg) {
                        if (msg.translated) {
                            page.translateDialog().showOriginal(msg)
                        } else {
                            page.translateDialog().ask(msg)
                        }
                    }
                    // Star, or take the star off one that has it: the engine tells the phone, and the card redraws.
                    function star(msg) {
                        engine.request("msg.star", {"chat": page.chat.jid, "id": msg.id, "star": !msg.starred})
                    }
                    // Add a sticker to the favourites, or take it out: the engine tells the phone, and the card redraws.
                    function fave(msg) {
                        engine.request("sticker.fave", {"chat": page.chat.jid, "id": msg.id, "on": !msg.fave})
                    }
                    // Forward: the Send to page, titled Forward to; its pick sends the message (main.qml's forwardTo).
                    function forward(msg) {
                        nav.forwardPick({"chat": page.chat.jid, "id": msg.id})
                    }
                    // Edit (ours, a text): the composer takes its text, the bar above says so, Send replaces it.
                    function edit(msg) {
                        page.unstage()
                        ctl.edit(msg)
                        composer.text = msg.text
                        composer.requestFocus()
                        composer.editor.cursorPosition = msg.text.length
                    }
                    // A tap on the quote of a reply to a story, or of a like on one of ours: the Stories tab plays it.
                    function openStory(msg) {
                        nav.showStory(msg.storyPoster, msg.quote)
                    }
                    // A tap on a quote: the quoted message, tinted as a search match for a moment.
                    function openQuote(msg) {
                        page.jump(msg.quoteId)
                        quoteFlash.target = msg.quoteId
                        quoteFlash.start()
                    }
                    // A mention's link in a card: the person's page.
                    function openPerson(jid, name) {
                        infoAction.showPerson(jid, name)
                    }
                    // Reactions (step 5.11): the bar over the composer, and the chip's who-reacted toast.
                    function react(msg) {
                        page.reactBar().open(msg)
                    }
                    function whoReacted(id) {
                        page.reactBar().who(id)
                    }
                    // Polls (step 6.5e): a vote, and the toast of who chose an option, ReactBar's.
                    function vote(id, options) {
                        engine.request("poll.vote", {"chat": page.chat.jid, "id": id, "options": options})
                    }
                    function showVoters(text) {
                        page.reactBar().say(text)
                    }
                    // Voice notes: the player's state, for the bubbles (VoicePlayer.qml).
                    property string playingId: page.playerObj ? page.playerObj.playingId : ""
                    // The search match, tinted (SearchBar.qml).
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
                    // Photos, videos, audio files and documents: the message being fetched, for the bubbles
                    // (MediaBubble.cpp). Always through media.get: it answers at once when the file is here,
                    // and fetches it again when the user moved it out of Downloads. A location and a contact
                    // have no file.
                    property string mediaLoadingId: media.loadingId
                    // How far the fetch is, 0 until bytes arrive, and its text ("1.2 MB / 23 MB"), for the ring.
                    property real mediaProgress: media.progress
                    property string mediaProgressText: media.progressText
                    property variant joiner: invites // for the cards, which see no context objects
                    function openMedia(msg) {
                        if (msg.media == "location") {
                            maps.choose(msg.lat, msg.lon, msg.place)
                        } else if (msg.media == "contact") {
                            media.importContact(msg.vcard)
                        } else if (media.loadingId == msg.id) {
                            media.cancel() // a tap on the one being fetched stops it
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
                    // The cards reach the shared emoji style (main.qml) through ListItem.view.
                    property variant emojiStyle: nav.emojiStyle
                    // The messages' text takes 1.1 on the Passport, not the zoom's 1.2: it was bigger than Tengram's, which has
                    // none, and the user wanted it a tad smaller (2026-11-25). MessageCard's time follows.
                    property int bodySize: Math.round(105 * settings.textScale * (zoom > 1 ? 1.1 : 1))
                    property int smallSize: Math.round(85 * settings.textScale * (zoom > 1 ? 1.1 : 1))
                    property real textScale: settings.textScale
                    // A quote's background: white at 8 % lifts it off a dark card, black at 5 % off
                    // a bright one.
                    property string quoteTint: settings.theme == 1 ? "#0D000000" : "#14FFFFFF"
                    property string pressColor: nav.pressColor
                    // Our cards on Bright (the user's, 2026-11-17); on Dark a deep green, more colourful than the theme's grey
                    // (the user, 2026-11-19, as Tengram's blue).
                    property string ownColor: settings.theme == 1 ? "#d9fdd2" : "#1D5C43"
                    // The page's colour when the user picked Grey (Settings > Appearance > Dark background), "" for the theme's own:
                    // the C++ cards' empty picture boxes and album tiles take it (CardStyle.h's page).
                    property string pageColor: nav.pageGrey ? "#181818" : ""
                    // Their cards on Bright, a step darker than the theme's #F0F0F0, which hardly stood off the page (the user, 2026-11-17).
                    property string theirColor: settings.theme == 1 ? "#E4E4E4" : ""
                    // Bright's deep sender colours (colors.h).
                    property bool bright: settings.theme == 1
                    // The strip under their cards on Bright: the quiet grey was too dark there (the user, 2026-11-17). On Dark a
                    // step darker than the quiet grey (the user, 2026-11-19).
                    property string theirBar: settings.theme == 1 ? "#C8C8C8" : "#6E6E6E"
                    dataModel: ctl.messages
                    // Out of sight until the first page is in (page.listHidden); revealList fades it in.
                    opacity: 0
                    // Bottom to top: the model is newest first, so the list opens at the newest message
                    // with no scroll call, and an older page is appended at the visual top without
                    // moving the rows on screen.
                    layout: StackListLayout {
                        orientation: LayoutOrientation.BottomToTop
                    }
                    // The newest card keeps the cards' gap above the composer.
                    bottomPadding: zoom * ui.du(1.5)
                    // The beginning is the bottom: a new message is followed only when the list was
                    // already there.
                    stickToEdgePolicy: page.slidePin ? ListViewStickToEdgePolicy.None : ListViewStickToEdgePolicy.Beginning
                    // The new message's slide (page.coming): the row whose card measures itself. In one go the list jumps to
                    // the bottom (the rows move up by the row's height and the gap between cards) and is moved down as far,
                    // so nothing moves on screen; then it comes back up in 110 ms. The composer, after the list, covers what is
                    // moved below it.
                    property string slideId: ""
                    // The row's latest height: the slide starts when it has held for 30 ms (slideSettle): a reused card reports
                    // its old height, and its new layout comes within 17 ms.
                    property real slideH: 0
                    function slideMeasured(h) {
                        slideGuard.stop() // the card is there: the slide waits for its height to hold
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
                            // A model still loading has no rows: the spinner is up and the list stays hidden, so a slow first
                            // page isn't seen before it is placed.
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
                            duration: 110 // 150 felt slow (the user)
                            easingCurve: StockCurve.CubicOut
                            // The list sticks to the bottom again, put back at it first: a card that grew while the list was
                            // pinned left it a few pixels off, and the next message then found it not at the bottom.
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
                            // The list runs bottom to top, so its beginning is the bottom.
                            onAtBeginningChanged: ctl.setAtBottom(atBeginning)
                        }
                    ]
                    // The cards are C++ (MessageCards.cpp, step 8.6): they reach the page through these functions and properties.
                    listItemProvider: MessageCards {
                        id: cardsProvider
                    }
                }
                // ctl.messages is null until the page opens the chat, hence the first test.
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
                // A cancelled edit takes its text out of the composer, as WhatsApp does.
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
            // Typing while recording leaves the recording alone: the text stays for later, and Send
            // finishes the recording first.
            RecordingBar {
                visible: page.recording
                clock: page.recorderObj ? page.recorderObj.clock : ""
            }
            // Created at the first open and kept (delegateActive stays true).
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
                // The Classic's trackpad: the field has the focus, so a swipe moves its cursor. With nothing typed, an up or
                // down swipe scrolls the messages instead (the user, 2026-11-25); sideways it still reaches the buttons. The
                // Passport's keyboard doesn't scroll a chat: the field keeps its touches, and the user wants none here.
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
