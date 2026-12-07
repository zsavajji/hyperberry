import bb.cascades 1.4
import bb.system 1.2

// Create poll: the question, the options (two to start, up to WhatsApp's 12) and whether several can be picked. A failure to send shows as
// a toast on the chat page, which this page has gone back to by then.
Page {
    id: page
    property string jid
    titleBar: TitleBar {
        title: qsTr("Create poll")
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ScrollView {
            Container {
                topPadding: zoom * ui.du(2)
                bottomPadding: zoom * ui.du(2)
                leftPadding: zoom * ui.du(2)
                rightPadding: zoom * ui.du(2)
                horizontalAlignment: HorizontalAlignment.Fill
                Label {
                    text: qsTr("Question")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    background: nav.fieldColor
                    leftPadding: settings.theme == 1 ? zoom * ui.du(1) : 0
                    TextField {
                        id: question
                        horizontalAlignment: HorizontalAlignment.Fill
                        backgroundVisible: settings.theme != 1
                        hintText: qsTr("Ask something")
                        input.submitKey: SubmitKey.Next
                        input.submitKeyFocusBehavior: SubmitKeyFocusBehavior.Next
                    }
                }
                Label {
                    text: qsTr("Options")
                    topMargin: zoom * ui.du(2)
                }
                Container {
                    id: options
                    horizontalAlignment: HorizontalAlignment.Fill
                }
                Button {
                    id: addButton
                    text: qsTr("Add option")
                    topMargin: zoom * ui.du(1)
                    horizontalAlignment: HorizontalAlignment.Fill
                    onClicked: page.addOption().requestFocus()
                }
                Container {
                    topMargin: zoom * ui.du(2)
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Label {
                        text: qsTr("Allow several answers")
                        verticalAlignment: VerticalAlignment.Center
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                    }
                    ToggleButton {
                        id: several
                        verticalAlignment: VerticalAlignment.Center
                    }
                }
            }
        }
    }
    actions: [
        ActionItem {
            title: qsTr("Send")
            imageSource: "file:///usr/share/icons/bb_action_sendtextmessage.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.send()
        }
    ]
    attachedObjects: [
        ComponentDefinition {
            id: optionDef
            Container {
                property alias field: optionField
                topMargin: zoom * ui.du(1)
                horizontalAlignment: HorizontalAlignment.Fill
                background: nav.fieldColor
                leftPadding: settings.theme == 1 ? zoom * ui.du(1) : 0
                TextField {
                    id: optionField
                    horizontalAlignment: HorizontalAlignment.Fill
                    backgroundVisible: settings.theme != 1
                    input.submitKey: SubmitKey.Next
                    input.submitKeyFocusBehavior: SubmitKeyFocusBehavior.Next
                }
            }
        },
        SystemToast {
            id: tooFew
            body: qsTr("A poll needs a question and two options")
        }
    ]
    onCreationCompleted: {
        addOption()
        addOption()
    }
    function focusQuestion() {
        question.requestFocus()
    }
    function addOption() {
        var w = optionDef.createObject()
        var f = w.field
        f.hintText = qsTr("Option %1").arg(options.count() + 1)
        options.add(w)
        addButton.enabled = options.count() < 12
        return f
    }
    function send() {
        var list = []
        for (var i = 0; i < options.count(); i++) {
            var t = options.at(i).field.text.trim()
            if (t != "") {
                list.push(t)
            }
        }
        if (question.text.trim() == "" || list.length < 2) {
            tooFew.show()
            return
        }
        outbox.send("poll.create", {"chat": page.jid, "question": question.text.trim(), "options": list, "multiple": several.checked})
        nav.pop()
    }
}
