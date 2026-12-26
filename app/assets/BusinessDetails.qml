import bb.cascades 1.4

// The contact info page's business section: opening hours with the week that unfolds, category, description, address, email and websites.
// Padding, not margins: margins only space siblings, never from the container's edge.
Container {
    id: details
    property variant business
    property bool hasHours: !!details.business && details.business.hours.length > 0
    property bool weekShown: false
    visible: !!details.business
    horizontalAlignment: HorizontalAlignment.Fill
    topPadding: zoom * ui.du(1.5)
    leftPadding: zoom * ui.du(1.5)
    rightPadding: zoom * ui.du(1.5)
    bottomPadding: zoom * ui.du(1.5)
    // ponytail: hours read in the phone's time zone, not the business's; a business abroad shows the wrong "open now".
    function hoursOf(d) {
        var out = []
        var h = details.business.hours
        for (var i = 0; i < h.length; i++) {
            if (h[i].day == d) {
                out.push(h[i])
            }
        }
        return out
    }
    function clock(min) {
        return Qt.formatTime(new Date(2000, 0, 1, Math.floor(min / 60), min % 60))
    }
    function dayText(d) {
        var h = details.hoursOf(d)
        var spans = []
        for (var i = 0; i < h.length; i++) {
            if (h[i].mode == "open_24h") {
                return qsTr("Open 24 hours")
            }
            if (h[i].mode == "appointment_only") {
                return qsTr("By appointment only")
            }
            spans.push(details.clock(h[i].open) + " – " + details.clock(h[i].close))
        }
        return spans.length ? spans.join(", ") : qsTr("Closed")
    }
    function status() {
        var now = new Date()
        var m = now.getHours() * 60 + now.getMinutes()
        var today = details.hoursOf(now.getDay())
        for (var i = 0; i < today.length; i++) {
            var h = today[i]
            if (h.mode == "appointment_only") {
                return qsTr("By appointment")
            }
            if (h.mode == "open_24h" || (h.close > h.open ? m >= h.open && m < h.close : m >= h.open)) {
                return qsTr("Open now")
            }
        }
        var night = details.hoursOf((now.getDay() + 6) % 7)
        for (var j = 0; j < night.length; j++) {
            if (night[j].mode == "specific_hours" && night[j].close <= night[j].open && m < night[j].close) {
                return qsTr("Open now")
            }
        }
        return qsTr("Closed now")
    }
    function weekText(names) {
        var out = []
        for (var i = 1; i <= 7; i++) {
            var d = i % 7
            out.push(names ? Qt.formatDate(new Date(2026, 10, 22 + d), "dddd") : details.dayText(d)) // 22 November 2026 is a Sunday
        }
        return out.join("\n")
    }
    Container {
        id: hoursRow
        visible: details.hasHours
        horizontalAlignment: HorizontalAlignment.Fill
        focusPolicy: FocusPolicy.KeyAndTouch
        opacity: hoursRow.focused ? 0.6 : 1
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        gestureHandlers: TapHandler {
            onTapped: details.weekShown = !details.weekShown
        }
        keyListeners: KeyListener {
            onKeyReleased: {
                if (event.key == 13 || event.key == 10) {
                    details.weekShown = !details.weekShown
                }
            }
        }
        Label {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            text: details.hasHours ? details.status() : ""
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: nav.bodySize
            textStyle.color: text == qsTr("Open now") ? Color.create("#1eaa61")
                : text == qsTr("Closed now") ? Color.create("#e0453a") : ui.palette.secondaryTextOnPlain
        }
        Label {
            text: details.hasHours ? details.dayText(new Date().getDay()) + (details.weekShown ? " ▴" : " ▾") : ""
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: nav.bodySize
        }
    }
    Container {
        visible: details.hasHours && details.weekShown
        horizontalAlignment: HorizontalAlignment.Fill
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Label {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            multiline: true
            text: details.hasHours ? details.weekText(true) : ""
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: nav.bodySize
            textStyle.color: ui.palette.secondaryTextOnPlain
        }
        Label {
            multiline: true
            text: details.hasHours ? details.weekText(false) : ""
            textStyle.textAlign: TextAlign.Right
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: nav.bodySize
            textStyle.color: ui.palette.secondaryTextOnPlain
        }
    }
    Label {
        visible: !!details.business && !!details.business.category
        horizontalAlignment: HorizontalAlignment.Fill
        multiline: true
        text: details.business ? details.business.category : ""
        textFormat: TextFormat.Plain
        textStyle.fontSize: FontSize.PercentageValue
        textStyle.fontSizeValue: nav.bodySize
    }
    Label {
        visible: !!details.business && !!details.business.description
        horizontalAlignment: HorizontalAlignment.Fill
        multiline: true
        text: emojis.drawable(details.business ? details.business.description : "")
        content.flags: TextContentFlag.ActiveText
        textFormat: TextFormat.Plain
        textStyle.base: nav.emojiStyle
        textStyle.fontSize: FontSize.PercentageValue
        textStyle.fontSizeValue: nav.bodySize
    }
    Label {
        visible: !!details.business && !!(details.business.address || details.business.email || details.business.websites.length)
        horizontalAlignment: HorizontalAlignment.Fill
        multiline: true
        text: details.business ? [details.business.address, details.business.email].concat(details.business.websites)
            .filter(function (x) { return !!x }).join("\n") : ""
        content.flags: TextContentFlag.ActiveText
        textFormat: TextFormat.Plain
        textStyle.fontSize: FontSize.PercentageValue
        textStyle.fontSizeValue: nav.bodySize
    }
}
