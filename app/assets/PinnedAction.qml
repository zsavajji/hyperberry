import bb.cascades 1.4
import bb.system 1.2

// The chat's pins are newest first. Show a toast if there are none, jump to a single pin, or list several by preview.
ActionItem {
    id: action
    // The chat page's ChatController. Not named ctl: in `ctl: ctl` QML would read this property.
    property variant chatCtl
    property bool chatActive: false
    signal jump(string id)
    title: qsTr("Pinned message")
    imageSource: "file:///usr/share/icons/bb_action_flag.png"
    ActionBar.placement: ActionBarPlacement.InOverflow
    onTriggered: chatCtl.messages.requestPins()
    function showPins(pins) {
        if (!action.chatActive) {
            return
        }
        if (pins.length == 0) {
            noPins.show()
        } else if (pins.length == 1) {
            go(pins[0])
        } else {
            // Filled here: a SystemListDialog has no onCreationCompleted.
            chooser.pins = pins
            chooser.clearList()
            for (var i = 0; i < pins.length; i++) {
                chooser.appendItem(pins[i].preview || "…")
            }
            chooser.show()
        }
    }
    function go(pin) {
        if (!action.chatActive) {
            return
        }
        if (pin.preview == "") {
            action.showMissing()
        } else {
            jump(pin.id)
        }
    }
    function showMissing() {
        if (action.chatActive) {
            notHere.show()
        }
    }
    attachedObjects: [
        SystemToast {
            id: noPins
            body: qsTr("No pinned messages")
        },
        SystemToast {
            id: notHere
            body: qsTr("This pinned message isn't on this phone")
        },
        // A tap chooses (dismissOnSelection), so there is no confirm button: no label, no button.
        SystemListDialog {
            id: chooser
            property variant pins: []
            title: qsTr("Pinned messages")
            confirmButton.label: ""
            cancelButton.label: qsTr("Cancel")
            dismissOnSelection: true
            onFinished: {
                if ((value == SystemUiResult.ItemSelection || value == SystemUiResult.ConfirmButtonSelection)
                        && selectedIndices.length > 0) {
                    action.go(pins[selectedIndices[0]])
                }
            }
        }
    ]
}
