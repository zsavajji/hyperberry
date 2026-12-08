import bb.cascades 1.4
import hyperberry 1.0

// callList (CallsModel) reads chats.db only while active (main.qml sets that when the tab is shown). A failed call.start is worded by main.qml's toast, whoever sent it.
Page {
    id: page
    attachedObjects: [
        ComponentDefinition {
            id: pickerDef
            source: "NewChatPage.qml"
        },
        ComponentDefinition {
            id: callPickDef
            source: "CallPickPage.qml"
        }
    ]
    actions: ActionItem {
        title: qsTr("New call")
        imageSource: "file:///usr/share/icons/ic_phone.png"
        ActionBar.placement: ActionBarPlacement.Signature
        shortcuts: SystemShortcut {
            type: SystemShortcuts.CreateNew
        }
        onTriggered: page.newCall()
    }
    function newCall() {
        var picker = pickerDef.createObject()
        picker.title = qsTr("New call")
        picker.picked.connect(page.callPicked)
        callsNav.push(picker)
        picker.focusSearch()
    }
    function callPicked(contact) {
        engine.request("call.start", {"chat": contact.jid})
        callsNav.pop()
    }
    function pickGroup(jid) {
        var p = callPickDef.createObject()
        p.load(jid)
        p.done.connect(page.callPlaced)
        callsNav.push(p)
    }
    function callPlaced() {
        callsNav.pop()
    }
    titleBar: TitleBar {
        title: qsTr("Calls")
        scrollBehavior: TitleBarScrollBehavior.Sticky
    }
    Container {
        background: nav.pageBackground
        layout: DockLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ListView {
            id: list
            dataModel: callList
            property variant emojiStyle: nav.emojiStyle
            property int bodySize: nav.bodySize
            property int smallSize: nav.smallSize
            property real textScale: settings.textScale
            property bool compact: settings.compact
            property bool bright: settings.theme == 1
            property string pressColor: nav.pressColor
            property bool callRows: true
            function callBack(row) {
                if (row.kind == 1) {
                    page.pickGroup(row.jid)
                } else {
                    engine.request("call.start", {"chat": row.jid})
                }
            }
            function openChat(row) {
                nav.openRequested(row.jid)
            }
            onTriggered: {
                if (indexPath.length == 1) {
                    callBack(dataModel.data(indexPath))
                }
            }
            listItemProvider: ChatRows {}
        }
        Label {
            visible: callList.empty
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            textStyle.color: ui.palette.secondaryTextOnPlain
            text: qsTr("No calls yet")
        }
    }
}
