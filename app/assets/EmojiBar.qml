import bb.cascades 1.4
import hyperberry 1.0

// Shortcodes above the composer: ":" and two letters at the end of the text show the emoji that name finds, in English or the phone's
// language (emojis.search), in a row that scrolls sideways; a tap, or Enter for the first (takeFirst), writes the emoji in the
// name's place. A whole ":heart:" turns into its emoji by itself (the English shortcodes only: other names aren't one emoji's).
// field: the composer's TextArea.
// ponytail: only at the end of the text, as MentionBar.
Container {
    id: bar
    property variant field
    property int count: 0
    // The name the rows answer, "" for none.
    property string shown: ""
    visible: count > 0
    horizontalAlignment: HorizontalAlignment.Fill
    background: ui.palette.plain
    attachedObjects: [
        ArrayDataModel {
            id: matches
        },
        // The text can't be changed while the field tells of a change of it.
        Timer {
            id: swap
            interval: 1
            singleShot: true
            onTimeout: bar.finish()
        }
    ]
    // Not after a letter or a digit ("10:30", "a:b"), nor after another ":". A name has letters of any alphabet: what it can't have is
    // told instead, ASCII's punctuation but "_", "+" and "-", and it doesn't start with "-" (a smiley).
    function find(text) {
        if (/(^|[^A-Za-z0-9_:]):[A-Za-z0-9_+\-]+:$/.test(text)) {
            swap.start()
        }
        var m = /(^|[^A-Za-z0-9_:]):([^\s!-\/:-@\[-^`\x7b-~][^\s!-*,.\/:-@\[-^`\x7b-~]+|\+[0-9]+)$/.exec(text)
        var name = m ? m[2].toLowerCase() : ""
        if (name == shown) {
            return
        }
        shown = name
        var rows = name == "" ? [] : emojis.search(name, 20)
        if (rows.length == 0 && count == 0) {
            return
        }
        matches.clear()
        if (rows.length > 0) {
            matches.append(rows)
        }
        count = rows.length
    }
    // ":heart:" at the end: its emoji, if it is one's.
    function finish() {
        var m = /:([A-Za-z0-9_+\-]+):$/.exec(field.text)
        var emoji = m ? emojis.byCode(m[1]) : ""
        if (emoji != "") {
            put(m[0].length, emoji)
        }
    }
    function pick(emoji) {
        var m = /:[^\s:]*$/.exec(field.text)
        if (m) {
            put(m[0].length, emoji)
        }
    }
    // Enter, while the row shows: true when it took the key.
    function takeFirst() {
        if (count == 0) {
            return false
        }
        pick(matches.value(0).emoji)
        return true
    }
    // The text's last n characters become the emoji.
    function put(n, emoji) {
        field.text = field.text.substring(0, field.text.length - n) + emoji
        find("")
        emojis.use(emoji)
        field.requestFocus()
        field.editor.cursorPosition = field.text.length
    }
    // A row of cells the size of the reaction bar's; the first is lit: Enter takes it.
    ListView {
        property string pressColor: nav.pressColor
        property real rowZoom: zoom // the cells' zoom (list items can't see context properties)
        preferredHeight: zoom * ui.du(9)
        maxHeight: zoom * ui.du(9)
        scrollIndicatorMode: ScrollIndicatorMode.None
        dataModel: matches
        layout: StackListLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        onTriggered: bar.pick(matches.data(indexPath).emoji)
        listItemComponents: ListItemComponent {
            type: ""
            Container {
                id: cell
                property real zoom: cell.ListItem.view.rowZoom
                preferredWidth: cell.zoom * ui.du(9)
                preferredHeight: cell.zoom * ui.du(9)
                background: cell.ListItem.indexPath[0] == 0 ? ui.palette.primary
                          : cell.ListItem.active ? Color.create(cell.ListItem.view.pressColor) : Color.Transparent
                layout: DockLayout {}
                ImageView {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: cell.zoom * ui.du(6.5)
                    preferredHeight: cell.zoom * ui.du(6.5)
                    imageSource: ListItemData.image
                    loadEffect: ImageViewLoadEffect.None
                }
            }
        }
    }
}
