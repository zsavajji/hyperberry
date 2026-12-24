import bb.cascades 1.4
import bb.system 1.2
import hyperberry 1.0

Page {
    id: page
    property variant chat
    property bool playsStickers: true
    property bool closing: false
    property bool chatActive: !page.closing && nav.chatTabActive && !nav.movingPages
        && nav.top == page && nav.visibleTop == page
    // The Classic's Call key (main.qml) does what the title bar's call button does.
    property bool canCall: chatActive && title.canCall
    function placeCall() {
        title.placeCall()
    }
    function stopReading() {
        page.closing = true
        ctl.setAtBottom(false)
        if (ctl.messages) {
            ctl.messages.stopReading()
        }
    }
    property variant composer: input.composer
    // openActionMenu() still opens the menu with the action bar hidden.
    actionBarVisibility: ChromeVisibility.Hidden
    paneProperties: NavigationPaneProperties {
        // The Classic's Back key, as Tengram's e3620bb: what the title bar's arrow does, and an open emoji picker closes first. In the
        // Hub card a cold open puts this page over the light one and then removes that, and the pane's own back would pop it to black.
        backButton: ActionItem {
            onTriggered: {
                if (input.picking) {
                    input.picking = false
                } else {
                    nav.backFrom(page)
                }
            }
        }
    }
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
        list.opened()
        if (nav.inHub) addAction(appAction, ActionBarPlacement.InOverflow)
        else if (chat.kind != 2) addAction(infoAction, ActionBarPlacement.InOverflow)
        if (chat.kind <= 1) addAction(pollAction, ActionBarPlacement.InOverflow)
        ctl.messages.itemAdded.connect(list.added)
        ctl.messages.newestComing.connect(list.coming)
        ctl.messages.loadingChanged.connect(list.loaded)
        ctl.messages.jumpReady.connect(list.jumpReady)
        ctl.messages.pinsReady.connect(pinnedAction.showPins)
        ctl.messages.translateStalled.connect(page.translateStalled)
        media.ready.connect(page.mediaReady)
        ctl.voiceReady.connect(page.audioReady)
        media.attachmentPrepared.connect(input.prepared)
        media.pictureEdited.connect(input.resumeAttachment)
        media.pictureEditFinished.connect(input.resumeAttachment)
        ctl.replyChanged.connect(input.replyChanged)
        engine.linkedChanged.connect(input.linkedChanged)
        media.openFailed.connect(mediaFailed.show)
    }
    attachedObjects: [
        ChatController {
            id: ctl
            link: engine
            outgoing: outbox
        },
        MediaOpener {
            id: media
            link: engine
        },
        // ActionItem has no visible: added only for people, groups and channels.
        InfoAction {
            id: infoAction
            title: !page.chat ? "" : page.chat.kind == 0 ? qsTr("Contact info") : page.chat.kind == 3 ? qsTr("Channel info") : qsTr("Group info")
            chat: page.chat
            chatCtl: ctl
        },
        // The Hub card's way to the full app; added from JS like infoAction, which it replaces there.
        ActionItem {
            id: appAction
            title: qsTr("Open in HyperBerry")
            imageSource: "asset:///images/message.png"
            onTriggered: nav.openInApp()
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
            id: pinnedAction
            chatCtl: ctl
            chatActive: page.chatActive
            onJump: list.jump(id, true, false)
        }
    ]
    keyListeners: KeyListener {
        onKeyPressed: page.typeKey(event)
    }
    property variant playerObj
    // The phone is at the ear with a voice note playing, or just ended there (VoicePlayer.covered).
    property bool atEar: page.playerObj ? page.playerObj.covered : false
    property variant searchObj
    property variant reactObj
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
    function share(path, text) {
        input.share(path, text)
    }
    function jump(id) {
        list.jump(id)
    }
    // The voice.play request for an audio file opening in our player, and its downloaded file.
    property string audioReq: ""
    property string audioFile: ""
    // A photo, a video and an audio file open in our viewers, anything else in the system's app for its type.
    function mediaReady(msgId, kind, path) {
        if (kind == "photo") {
            nav.showPhoto(path)
        } else if (kind == "video") {
            nav.showVideo(path, list.videoRatio, list.videoGif)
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
        id: title
        visibility: page.atEar ? ChromeVisibility.Hidden : ChromeVisibility.Visible
        chat: page.chat
        status: ctl.messages && ctl.messages.translating ? qsTr("Translating…") : ctl.status
        members: ctl.groupInfo.participants ? ctl.groupInfo.participants.length : 0
        onTapped: nav.inHub ? nav.openInApp() : infoAction.showInfo()
        onBack: nav.backFrom(page)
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
                MessageList {
                    id: list
                    chatCtl: ctl
                    readEnabled: page.chatActive
                    onPinMissing: pinnedAction.showMissing()
                    jid: page.chat ? page.chat.jid : ""
                    opener: media
                    voice: page.playerObj
                    onReplyRequested: composer.requestFocus()
                    onEditRequested: {
                        input.unstage()
                        ctl.edit(msg)
                        composer.text = msg.text
                        composer.requestFocus()
                        composer.editor.cursorPosition = msg.text.length
                    }
                    onTranslateRequested: {
                        if (msg.translated) {
                            page.translateDialog().showOriginal(msg)
                        } else {
                            page.translateDialog().ask(msg)
                        }
                    }
                    onPersonRequested: {
                        if (nav.inHub) {
                            nav.openInApp()
                        } else {
                            infoAction.showPerson(person, name)
                        }
                    }
                    onReactRequested: page.reactBar().open(msg)
                    onReactionsRequested: page.reactBar().who(id)
                    onVotersRequested: page.reactBar().say(text)
                    onVoiceToggled: page.player().toggle(id)
                    onVoiceSought: page.player().seek(id, ms)
                    onDeleted: deletedToast.show()
                    onRevokeRequested: {
                        revokeDialog.msgId = id
                        revokeDialog.show()
                    }
                }
                EmptyNote {
                    model: ctl.messages
                    placing: list.listHidden
                }
                // Entry 0 is the newest, and the first visible item is the lowest on screen. Not while the list is out of sight.
                // ponytail: two screens are counted in entries (about 6 a square screen, 12 a tall one), not pixels; measure
                // pixels if a run of tall photos shows the button too soon.
                JumpButton {
                    visible: !list.listHidden && list.scrollHandler.firstVisibleItem.length > 0
                             && list.scrollHandler.firstVisibleItem[0] > (screenHeight > screenWidth ? 24 : 12)
                    onTapped: list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Default)
                }
            }
            Container {
                id: reactSlot
                horizontalAlignment: HorizontalAlignment.Fill
            }
            ChatInput {
                id: input
                chat: page.chat
                chatCtl: ctl
                opener: media
                messages: list
                onOffline: notSent.show()
                onMenu: page.openActionMenu()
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
