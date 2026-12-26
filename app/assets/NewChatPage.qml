import bb.cascades 1.4
import hyperberry 1.0

// New chat: the address book with type-to-filter. A tap, or Enter in the search field, picks the first contact shown.
Page {
    id: page
    signal picked(variant chat)
    property string title: qsTr("New chat")
    titleBar: TitleBar {
        title: page.title
    }
    attachedObjects: ContactPicker {
        id: picker
        link: engine
    }
    onCreationCompleted: picker.load()
    function focusSearch() {
        search.requestFocus()
    }
    Container {
        background: nav.pageBackground
        layout: DockLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            // Padding, not margins: margins only space siblings, never from the container's edge.
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: zoom * ui.du(1.5)
                rightPadding: zoom * ui.du(1.5)
                topPadding: zoom * ui.du(1.5)
                bottomPadding: zoom * ui.du(1.5)
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    background: nav.fieldColor
                    leftPadding: settings.theme == 1 ? zoom * ui.du(1) : 0
                    TextField {
                        id: search
                        horizontalAlignment: HorizontalAlignment.Fill
                        backgroundVisible: settings.theme != 1
                        hintText: qsTr("Search contacts")
                        input.submitKey: SubmitKey.Search
                        // Enter opens the first match; on the Passport, with none, it hands the focus to the list so the keyboard's swipes scroll it
                        // (KeyboardScroll). A tap on the field takes it back.
                        input.onSubmitted: {
                            if (picker.shown > 0) {
                                page.picked(picker.model.data([0]))
                            } else if (screenWidth >= 1440) {
                                contacts.requestFocus()
                            }
                        }
                        onTextChanging: picker.filter(text)
                    }
                }
            }
            ListView {
                id: contacts
                focusPolicy: screenWidth >= 1440 ? FocusPolicy.Key : FocusPolicy.Default
                eventHandlers: KeyboardScroll {
                    list: contacts
                }
                property variant emojiStyle: nav.emojiStyle
                function drawable(text) {
                    return emojis.drawable(text)
                }
                property int bodySize: nav.bodySize
                property int smallSize: nav.smallSize
                property real rowZoom: zoom // ContactRow's zoom and Compact (list items can't see context properties)
                property bool rowCompact: settings.compact
                property string pressColor: nav.pressColor
                property variant lineColor: nav.lineColor
                dataModel: picker.model
                onTriggered: page.picked(dataModel.data(indexPath))
                listItemComponents: ListItemComponent {
                    type: ""
                    ContactRow {
                        contact: ListItemData
                    }
                }
            }
        }
        Busy {
            running: !picker.loaded
            text: qsTr("Loading…")
        }
        Label {
            visible: picker.loaded && picker.shown == 0
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            multiline: true
            textStyle.textAlign: TextAlign.Center
            textStyle.color: ui.palette.secondaryTextOnPlain
            text: picker.total == 0 ? qsTr("No contacts yet. Your phone sends them shortly after linking.") : qsTr("No contact matches.")
        }
    }
}
