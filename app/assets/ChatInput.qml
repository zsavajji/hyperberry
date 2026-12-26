import bb.cascades 1.4
import bb.cascades.pickers 1.0
import hyperberry 1.0

// The chat's input area: composing and sending a message, below the reaction bar.
Container {
    id: input
    property variant chat
    property variant chatCtl
    property variant opener
    property variant messages
    property variant composer: composerBar.field
    signal offline()
    signal menu()
    horizontalAlignment: HorizontalAlignment.Fill
    // The emoji picker takes the keyboard's place; only the composer's Emoji button closes it.
    property bool picking: false
    property string staged: ""
    property variant stagedInfo: ({})
    property string originalPath: ""
    property bool stagedPng: /\.png$/i.test(originalPath)
    property bool stagedJpeg: /\.jpe?g$/i.test(originalPath)
    property bool preparing: false
    property bool editingAttachment: false
    property variant pendingSend: null
    onChatChanged: {
        if (staged != "") {
            unstage()
        }
    }
    attachedObjects: [
        FilePicker {
            id: attachPicker
            type: FileType.Picture | FileType.Video | FileType.Music | FileType.Document | FileType.Other
            mode: FilePickerMode.Picker
            title: qsTr("Attach")
            onFileSelected: input.stage(selectedFiles[0])
        },
        ComponentDefinition {
            id: stickersDef
            source: "StickersPage.qml"
        },
        // A definition makes only Cascades' own objects ("root object must inherit from bb::cascades::BaseObject"), which a MediaPlayer
        // and an AudioRecorder aren't: each sits in a Container that is never shown.
        ComponentDefinition {
            id: recorderDef
            Container {
                property alias part: voiceRecorder
                visible: false
                attachedObjects: Recorder {
                    id: voiceRecorder
                    onFailed: input.offline()
                }
            }
        },
        // send()'s second half, after the field's clear has reached the input server (a 0 ms timer may run before it does).
        Timer {
            id: sendLater
            interval: 50
            singleShot: true
            onTimeout: input.sendNow()
        },
        ComponentDefinition {
            id: stagedDef
            StagedBar {
                info: input.stagedInfo
                reserveThumb: input.preparing && (input.stagedPng || input.stagedJpeg)
                canFile: input.stagedJpeg || (input.stagedPng && (input.preparing || input.staged != input.originalPath))
                canEdit: /\.(jpe?g|png|gif|bmp|mp4|3gp|mov)$/i.test(input.originalPath)
                onEdit: input.editAttachment()
                onAsFileChanged: input.stopAttachmentSend()
                onCancelled: input.unstage()
            }
        }
    ]
    // The picker is created at the first open: about 1,700 cells of model.
    onPickingChanged: {
        if (!picking) {
            if (pickerSlot.control) {
                pickerSlot.control.endSearch()
            }
            return
        }
        if (!pickerSlot.delegateActive) {
            pickerSlot.delegateActive = true
        }
        emojis.refresh()
    }
    function focusField() {
        composer.requestFocus()
    }
    // The picker's search field has the keys (ChatPage.typeKey).
    function searchTyping() {
        return picking && !!pickerSlot.control && pickerSlot.control.typing
    }
    // Keeps the field focused, so the keyboard still types into it.
    function picked(emoji) {
        composer.editor.insertPlainText(emoji)
        emojis.use(emoji)
        composer.requestFocus()
    }
    property variant recorderObj
    property variant stagedObj
    function recorder() {
        if (!recorderObj) {
            var holder = recorderDef.createObject()
            recorderSlot.add(holder)
            var r = holder.part
            chatCtl.voiceCancelled.connect(r.dropped)
            recorderObj = r
        }
        return recorderObj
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
    property string sendingPath
    property string sendingQuote
    property bool sendingAsFile: false

    function stopAttachmentSend() {
        pendingSend = null
        if (!sendLater.active || sendingPath == "") {
            return
        }
        sendLater.stop()
        var next = composer.text
        composer.text = sendingText && next ? sendingText + "\n" + next : sendingText + next
        mentionBar.mentioned = sendingMentions.concat(mentionBar.mentioned)
        sendingPath = ""
    }
    function replyChanged() {
        if (pendingSend && (pendingSend.quote != chatCtl.quoteId() || chatCtl.editing)) {
            pendingSend = null
        }
        if (sendLater.active && sendingPath != "" && (sendingQuote != chatCtl.quoteId() || chatCtl.editing)) {
            stopAttachmentSend()
        }
    }
    function linkedChanged() {
        if (!engine.linked) {
            unstage()
        }
    }
    // The field is cleared first and the send goes a moment later: the keyboard types into the input server's copy of the text, and a
    // clear made after the send's work conflicted with what was typed meanwhile, which was dropped ("ClientDocument::Merge dropped due to conflict").
    function send() {
        if (sendLater.active || (staged == "" && composer.text.trim() == "")) {
            return
        }
        if (staged != "" && (editingAttachment || chatCtl.editing)) {
            return
        }
        if (preparing) {
            pendingSend = { "text": composer.text, "quote": chatCtl.quoteId() }
            return
        }
        sendingPath = staged
        sendingQuote = chatCtl.quoteId()
        sendingAsFile = staged != "" && input.stagedBar().asFile
        sendingText = composer.text
        sendingMentions = mentionBar.take(sendingText)
        composer.text = ""
        input.picking = false
        sendLater.start()
    }
    function sendNow() {
        var text = sendingText.trim()
        var editing = chatCtl.editing
        // Set before the send: the outbox puts the row in at once, inside it, and a flag set after it stayed up for the next row.
        messages.followOwn = !editing
        if (sendingPath != "") {
            input.sendStaged(text)
        } else if (!chatCtl.send(sendingText, sendingMentions)) {
            messages.followOwn = false
            composer.text = sendingText
            mentionBar.mentioned = sendingMentions
            input.offline()
            return
        }
        sendingPath = ""
        input.unstage()
        chatCtl.cancelReply()
    }
    // A photo's or a video's caption rides in the message; the other kinds' text follows as a message.
    function sendStaged(text) {
        // As file: the PNG itself (the engine sends it as a document by its extension), or the JPEG with `file`; the text follows it.
        var asFile = sendingAsFile && (stagedPng || stagedJpeg)
        var picture = stagedInfo.picture && !asFile
        var args = {"chat": chat.jid, "path": asFile ? originalPath : sendingPath}
        if (asFile && !stagedPng) {
            args.file = true
        }
        if (sendingQuote) {
            args.quote = sendingQuote
        }
        // The engine decodes no picture: a photo's thumbnail and size come from here.
        var info = stagedInfo.photo || ({})
        if (picture && info.width) {
            args.width = info.width
            args.height = info.height
        }
        if (picture && info.thumb) {
            args.thumb = info.thumb
        }
        // A video goes with a play mark on grey for a thumbnail, so the phone that gets it shows a video, not a grey box.
        var ext = staged.substring(staged.lastIndexOf(".") + 1).toLowerCase()
        if (ext == "mp4" || ext == "3gp" || ext == "mov") {
            var poster = opener.videoPoster()
            if (poster) {
                args.thumb = poster
            }
        }
        if (picture && text) {
            args.caption = text
        }
        opener.keepAttachment(args.path)
        outbox.send("media.send", args)
        if (!picture && text) {
            // The file carries the reply; the text after it is plain.
            chatCtl.cancelReply()
            chatCtl.send(text)
        }
    }
    function stage(path) {
        if (!engine.linked || chatCtl.editing || sendLater.active) {
            return
        }
        var info = opener.stageAttachment(path)
        if (!info.name) {
            unstage()
            return
        }
        pendingSend = null
        editingAttachment = false
        originalPath = path
        staged = path
        stagedInfo = info
        preparing = !!info.preparing
        input.stagedBar().asFile = false
        composer.requestFocus()
    }
    function prepared(path, info) {
        if (!preparing || editingAttachment) {
            return
        }
        if (!info.name) {
            unstage()
            return
        }
        staged = path
        stagedInfo = info
        preparing = false
        var queued = pendingSend
        pendingSend = null
        if (queued && queued.text == composer.text && queued.quote == chatCtl.quoteId()) {
            send()
        }
    }
    function editAttachment() {
        if (sendLater.active || editingAttachment) {
            return
        }
        pendingSend = null
        editingAttachment = true
        opener.cancelAttachment()
        opener.editPicture(originalPath)
    }
    function resumeAttachment(path) {
        if (editingAttachment && originalPath != "") {
            var asFile = input.stagedBar().asFile
            stage(path || originalPath)
            input.stagedBar().asFile = asFile
        }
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
        stopAttachmentSend()
        if (opener) {
            opener.cancelAttachment()
        }
        staged = ""
        originalPath = ""
        preparing = false
        editingAttachment = false
        stagedInfo = {}
    }
    function openStickers() {
        var stickers = stickersDef.createObject()
        stickers.picked.connect(input.sendSticker)
        nav.push(stickers)
    }
    function sendSticker(hash) {
        var args = {"chat": chat.jid, "hash": hash}
        if (chatCtl.quoteId()) {
            args.quote = chatCtl.quoteId()
        }
        messages.followOwn = true
        outbox.send("sticker.send", args)
        chatCtl.cancelReply()
        input.picking = false
        nav.pop()
    }
    Container {
        id: recorderSlot
        visible: false
    }
    MentionBar {
        id: mentionBar
        group: !!input.chat && input.chat.kind == 1
        people: input.chat && input.chat.kind == 1 && input.chatCtl.groupInfo.participants ? input.chatCtl.groupInfo.participants : []
        field: input.composer
    }
    EmojiBar {
        id: emojiBar
        field: input.composer
    }
    ReplyBar {
        name: input.chatCtl ? input.chatCtl.replyName : ""
        quote: input.chatCtl ? input.chatCtl.replyText : ""
        editing: input.chatCtl ? input.chatCtl.editing : false
        onCancelled: {
            if (input.chatCtl.editing) {
                input.composer.text = ""
            }
            input.chatCtl.cancelReply()
        }
    }
    Container {
        id: stagedSlot
        horizontalAlignment: HorizontalAlignment.Fill
    }
    RecordingBar {
        visible: input.recording
        clock: input.recorderObj ? input.recorderObj.clock : ""
    }
    ControlDelegate {
        id: pickerSlot
        source: "EmojiPicker.qml"
        delegateActive: false
        visible: input.picking
        horizontalAlignment: HorizontalAlignment.Fill
        onControlChanged: {
            if (control) {
                control.picked.connect(input.picked)
                control.hasStickers = true
                control.stickers.connect(input.openStickers)
                control.searchClosed.connect(input.focusField)
            }
        }
    }
    // Last: the picker above it takes the keyboard's place, as stock.
    Composer {
        id: composerBar
        mic: input.mic
        recording: input.recording
        readOnly: input.chat ? input.chat.kind == 3 : false
        onEmoji: input.picking = !input.picking
        onDiscard: input.recorder().discard()
        onAttach: attachPicker.open()
        onSend: input.mic ? input.recorder().start() : input.recording ? input.recorder().finish() : input.send()
        // Off, Enter is a new line: the key still submits, so the field keeps its focus.
        // While the emoji row shows, Enter puts its first in.
        onSubmitted: emojiBar.takeFirst() || (settings.enterSends ? input.send() : input.composer.editor.insertPlainText("\n"))
        // The field's text notifies only when committed, so mic follows this.
        onChanging: {
            if (input.pendingSend && input.pendingSend.text != text) {
                input.pendingSend = null
            }
            input.typed = /\S/.test(text)
            mentionBar.find(text)
            emojiBar.find(text)
            input.chatCtl.composing(text)
        }
        onMenu: input.menu()
        // The Classic's trackpad: the field has the focus, so a swipe moves its cursor. With nothing typed, an up or down swipe scrolls
        // the messages instead; sideways it still reaches the buttons. The Passport's keyboard doesn't scroll a chat: the field keeps its touches.
        eventHandlers: TrackpadScroll {
            list: input.messages
            bottomToTop: true
            on: !input.typed
        }
    }
}
