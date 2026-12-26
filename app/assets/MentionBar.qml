import bb.cascades 1.4

// The "@" picker of a group chat, above the reply bar: a tap writes "@name " and remembers who; ChatPage's send hands the engine the people
// the text still names (take). field is the composer's TextArea, not named composer, which a binding `composer: composer` could read as its own.
// ponytail: only an "@" at the end of the text is matched, and a staged file's caption gets no mentions; a cursor-aware match if either is missed.
Container {
    id: bar
    property variant people: []
    property variant field
    // The {jid, name} picked so far; a variant array doesn't notify on a push, so it is replaced.
    property variant mentioned: []
    property bool group: false
    property variant indexedPeople: []
    property string queryText: ""
    property int count: 0
    onPeopleChanged: reindex()
    onGroupChanged: {
        if (queryText != "") {
            find(queryText)
        }
    }
    visible: count > 0
    horizontalAlignment: HorizontalAlignment.Fill
    background: ui.palette.plain
    attachedObjects: [
        ArrayDataModel {
            id: matches
        }
    ]
    function reindex() {
        var index = []
        if (people) {
            for (var i = 0; i < people.length; i++) {
                var p = people[i]
                if (!p.me && p.name) {
                    index.push({"person": p, "words": p.name.toLowerCase().split(" ")})
                }
            }
        }
        indexedPeople = index
        // An empty query can still be a nonempty draft with picked names.
        if (queryText != "") {
            find(queryText)
        }
    }
    function clearMatches() {
        if (count > 0) {
            matches.clear()
            count = 0
        }
    }
    function find(text) {
        if (text == "" && mentioned.length) {
            mentioned = []
        }
        var m = group && text.indexOf("@") >= 0 && /(^|\s)@([^\s@]*)$/.exec(text)
        if (!m) {
            if (queryText != "") {
                queryText = ""
            }
            clearMatches()
            return
        }
        queryText = "@" + m[2]
        clearMatches()
        var start = m[2].toLowerCase()
        for (var i = 0; i < indexedPeople.length; i++) {
            var entry = indexedPeople[i]
            for (var k = 0; k < entry.words.length; k++) {
                if (entry.words[k].indexOf(start) == 0) {
                    matches.append(entry.person)
                    break
                }
            }
        }
        count = matches.size()
    }
    function pick(p) {
        // The function form: a name may hold a "$", which a string would read as a pattern.
        field.text = field.text.replace(/@[^\s@]*$/, function () {
            return "@" + p.name + " "
        })
        var list = mentioned.slice(0)
        list.push({"jid": p.jid, "name": p.name})
        mentioned = list
        queryText = ""
        clearMatches()
        field.requestFocus()
        field.editor.cursorPosition = field.text.length
    }
    function take(text) {
        var out = []
        for (var i = 0; i < mentioned.length; i++) {
            if (text.indexOf("@" + mentioned[i].name) >= 0) {
                out.push(mentioned[i])
            }
        }
        return out
    }
    ListView {
        property variant emojiStyle: nav.emojiStyle
        function drawable(text) {
            return emojis.drawable(text)
        }
        property int bodySize: nav.bodySize
        property string pressColor: nav.pressColor
        property real rowZoom: zoom // the rows' zoom (list items can't see context properties)
        property variant lineColor: nav.lineColor
        preferredHeight: Math.min(bar.count, 4) * (zoom * ui.du(9.4) + ui.px(2))
        dataModel: matches
        onTriggered: bar.pick(matches.data(indexPath))
        listItemComponents: ListItemComponent {
            type: ""
            Container {
                id: row
                property real zoom: row.ListItem.view.rowZoom
                horizontalAlignment: HorizontalAlignment.Fill
                background: row.ListItem.active ? Color.create(row.ListItem.view.pressColor) : Color.Transparent
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    minHeight: zoom * ui.du(9.4)
                    leftPadding: zoom * ui.du(1.5)
                    rightPadding: zoom * ui.du(1.5)
                    layout: DockLayout {}
                    Label {
                        verticalAlignment: VerticalAlignment.Center
                        text: row.ListItem.view.drawable(ListItemData.name)
                        textFormat: TextFormat.Plain
                        textStyle.base: row.ListItem.view.emojiStyle
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: row.ListItem.view.bodySize
                    }
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    preferredHeight: ui.px(2)
                    background: row.ListItem.view.lineColor
                }
            }
        }
    }
}
