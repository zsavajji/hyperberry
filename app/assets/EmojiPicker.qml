import bb.cascades 1.4

// Cells are PNGs, never text: scrolling shows emoji not seen before, which churned the glyph cache. emojis is the EmojiModel; picked is emitted per tap.
// The magnifier turns the strip into a field that searches by name or shortcode (emojis.search), its results in the grid's place; the cross,
// or the panel closing (endSearch), brings the groups back.
Container {
    id: picker
    signal picked(string emoji)
    // The strip's last cell: the sticker page. The chat opens it, and sets hasStickers: the reaction pickers (ReactBar, StoryViewer) have no use for it,
    // so they have no button, and their cells are wider.
    signal stickers()
    property bool hasStickers: false
    // The cross was tapped: the chat gives the focus back to its field.
    signal searchClosed()
    property bool searching: false
    property bool nothing: false
    property int finds: 0
    // The field's keys reach the page's KeyListener too, which would type them into the composer.
    property bool typing: searchField.focused
    function startSearch() {
        searching = true
        searchField.requestFocus()
    }
    function endSearch() {
        if (!searching) {
            return
        }
        // Before it hides, or Cascades hands the focus on, to a story's Reply field for one.
        if (searchField.focused) {
            searchField.loseFocus()
        }
        searching = false
        searchField.text = ""
        find("")
    }
    function find(text) {
        var rows = text.trim() == "" ? [] : emojis.search(text, 300)
        found.clear()
        if (rows.length > 0) {
            found.append(rows)
        }
        nothing = text.trim() != "" && rows.length == 0
        finds = rows.length
    }
    horizontalAlignment: HorizontalAlignment.Fill
    layout: StackLayout {
        orientation: LayoutOrientation.TopToBottom
    }
    property variant cells: []
    function go(k) {
        list.scrollToItem([k], ScrollAnimation.None)
    }
    function mark(k) {
        for (var i = 0; i < cells.length; i++) {
            cells[i].marked = (i == k)
        }
    }
    onCreationCompleted: {
        var groups = emojis.groups()
        var made = []
        for (var i = 0; i < groups.length; i++) {
            var c = cellDef.createObject()
            c.index = i
            c.image = groups[i].image
            c.tapped.connect(picker.go)
            strip.add(c)
            made.push(c)
        }
        cells = made
        mark(0)
    }
    attachedObjects: [
        ArrayDataModel {
            id: found
        },
        ComponentDefinition {
            id: cellDef
            // 58 px with the Stickers button, else 64: ten and the search across the Q10's 720 either way. The icon 54 px. These cells and the
            // two buttons are reached by the Classic's trackpad: FocusPolicy.Key, not KeyAndTouch, so a touch leaves the focus (the composer's
            // keyboard) where it is; the one with the focus is lit as the pressed colour, and a click (Enter) does what a tap does.
            Container {
                id: cell
                property int index
                property alias image: icon.imageSource
                property alias marked: underline.visible
                signal tapped(int index)
                preferredWidth: pxZoom * ui.px(picker.hasStickers ? 58 : 64)
                preferredHeight: pxZoom * ui.px(72)
                layout: DockLayout {}
                focusPolicy: FocusPolicy.Key
                background: cell.focused ? Color.create(nav.pressColor) : Color.Transparent
                gestureHandlers: TapHandler {
                    onTapped: cell.tapped(cell.index)
                }
                keyListeners: KeyListener {
                    onKeyReleased: {
                        if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                            cell.tapped(cell.index)
                        }
                    }
                }
                ImageView {
                    id: icon
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: pxZoom * ui.px(54)
                    preferredHeight: pxZoom * ui.px(54)
                }
                Container {
                    id: underline
                    visible: false
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Bottom
                    preferredHeight: pxZoom * ui.px(5)
                    background: ui.palette.primary
                }
            }
        }
    ]
    // After the groups: the search, and the Stickers button, which opens the sticker page (the chat does, on stickers()).
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Container {
            id: strip
            visible: !picker.searching
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
        }
        Container {
            visible: picker.searching
            verticalAlignment: VerticalAlignment.Center
            leftPadding: zoom * ui.du(1)
            rightPadding: zoom * ui.du(1)
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            TextField {
                id: searchField
                hintText: qsTr("Search emoji")
                input {
                    submitKey: SubmitKey.Done
                    submitKeyFocusBehavior: SubmitKeyFocusBehavior.Keep
                    // Enter takes the first one.
                    onSubmitted: {
                        if (picker.finds > 0) {
                            picker.picked(found.value(0).emoji)
                        }
                    }
                }
                onTextChanging: picker.find(text)
            }
        }
        Container {
            preferredWidth: pxZoom * ui.px(2)
            preferredHeight: pxZoom * ui.px(48)
            verticalAlignment: VerticalAlignment.Center
            background: ui.palette.secondaryTextOnPlain
            opacity: 0.4
        }
        Container {
            id: searchBtn
            preferredWidth: pxZoom * ui.px(64)
            preferredHeight: pxZoom * ui.px(72)
            layout: DockLayout {}
            focusPolicy: FocusPolicy.Key
            background: searchBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
            function toggle() {
                if (picker.searching) {
                    picker.endSearch()
                    picker.searchClosed()
                } else {
                    picker.startSearch()
                }
            }
            gestureHandlers: TapHandler {
                onTapped: searchBtn.toggle()
            }
            keyListeners: KeyListener {
                onKeyReleased: {
                    if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                        searchBtn.toggle()
                    }
                }
            }
            ImageView {
                visible: !picker.searching
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: pxZoom * ui.px(46)
                preferredHeight: pxZoom * ui.px(46)
                imageSource: "asset:///images/search.png"
                filterColor: ui.palette.secondaryTextOnPlain
            }
            Label {
                visible: picker.searching
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                text: "✕"
                textFormat: TextFormat.Plain
                textStyle.color: ui.palette.secondaryTextOnPlain
            }
        }
        Container {
            id: stickersBtn
            visible: picker.hasStickers && !picker.searching
            preferredWidth: pxZoom * ui.px(64)
            preferredHeight: pxZoom * ui.px(72)
            layout: DockLayout {}
            focusPolicy: FocusPolicy.Key
            background: stickersBtn.focused ? Color.create(nav.pressColor) : Color.Transparent
            gestureHandlers: TapHandler {
                onTapped: picker.stickers()
            }
            keyListeners: KeyListener {
                onKeyReleased: {
                    if (event.key == 13 || event.key == 10) { // Enter: the trackpad's click
                        picker.stickers()
                    }
                }
            }
            ImageView {
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: pxZoom * ui.px(54)
                preferredHeight: pxZoom * ui.px(54)
                imageSource: "asset:///images/stickers.png"
                filterColor: ui.palette.secondaryTextOnPlain
            }
        }
    }
    Container {
        visible: picker.searching && picker.finds == 0
        horizontalAlignment: HorizontalAlignment.Fill
        preferredHeight: list.preferredHeight
        minHeight: list.preferredHeight
        layout: DockLayout {}
        Label {
            visible: picker.nothing
            horizontalAlignment: HorizontalAlignment.Center
            verticalAlignment: VerticalAlignment.Center
            text: qsTr("No emoji found")
            textFormat: TextFormat.Plain
            textStyle.color: ui.palette.secondaryTextOnPlain
        }
    }
    ListView {
        visible: picker.searching && picker.finds > 0
        preferredHeight: list.preferredHeight
        property int emojiPx: list.emojiPx
        dataModel: found
        layout: GridListLayout {
            columnCount: screenWidth >= 1440 ? 14 : 9
            cellAspectRatio: 1.0
        }
        listItemComponents: ListItemComponent {
            type: ""
            EmojiCell {
                id: hit
                side: hit.ListItem.view.emojiPx
                source: ListItemData.image
            }
        }
        onTriggered: picker.picked(found.data(indexPath).emoji)
    }
    ListView {
        id: list
        visible: !picker.searching
        // Three rows of square cells: 720 / 9 = 80 on the Q10, 1440 / 14 = 103 on the Passport. The strip already takes pxZoom.
        preferredHeight: ui.px(screenWidth >= 1440 ? 308 : 240)
        // The emoji's side: 81 px on the Passport, the PNGs' own size; 54 on the Q10, scaled down. Here for the cells: list items can't see context properties.
        property int emojiPx: screenWidth >= 1440 ? 81 : 54
        dataModel: emojis
        // headerMode must be set: a grid's default (None) shows only the groups, as cells, and never their emoji. StackListLayout's default is Standard.
        layout: GridListLayout {
            columnCount: screenWidth >= 1440 ? 14 : 9
            cellAspectRatio: 1.0
            headerMode: ListHeaderMode.Standard
        }
        attachedObjects: ListScrollStateHandler {
            onFirstVisibleItemChanged: {
                if (firstVisibleItem.length > 0) {
                    picker.mark(firstVisibleItem[0])
                }
            }
        }
        // An empty Recent shows just its header.
        listItemComponents: [
            ListItemComponent {
                type: "header"
                Header {
                    title: ListItemData
                }
            },
            ListItemComponent {
                type: "item"
                EmojiCell {
                    id: item
                    side: item.ListItem.view.emojiPx
                    source: ListItemData.image
                }
            }
        ]
        onTriggered: {
            if (indexPath.length == 2) {
                picker.picked(dataModel.data(indexPath).emoji)
            }
        }
    }
}
