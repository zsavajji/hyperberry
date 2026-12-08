import bb.cascades 1.4

// Put it in a DockLayout.
Container {
    id: busy
    property alias text: label.text
    property bool running: false
    visible: running
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Center
    leftPadding: zoom * ui.du(4)
    rightPadding: zoom * ui.du(4)
    ActivityIndicator {
        horizontalAlignment: HorizontalAlignment.Center
        running: busy.running
        preferredWidth: zoom * ui.du(12)
        preferredHeight: zoom * ui.du(12)
    }
    Label {
        id: label
        horizontalAlignment: HorizontalAlignment.Center
        multiline: true
        textStyle.textAlign: TextAlign.Center
        textStyle.color: ui.palette.secondaryTextOnPlain
    }
}
