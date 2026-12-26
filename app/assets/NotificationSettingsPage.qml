import bb.cascades 1.4

// Settings > Notifications: every toggle is saved as it changes.
Page {
    id: page
    titleBar: TitleBar {
        title: qsTr("Notifications")
    }
    attachedObjects: ComponentDefinition {
        id: ringtoneDef
        source: "RingtonePage.qml"
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ScrollView {
            Container {
                topPadding: zoom * ui.du(2)
                leftPadding: zoom * ui.du(2)
                rightPadding: zoom * ui.du(2)
                bottomPadding: zoom * ui.du(2)
                Container {
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Container {
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                        verticalAlignment: VerticalAlignment.Center
                        Label {
                            text: qsTr("Notification preview")
                            bottomMargin: 0
                        }
                        Label {
                            text: qsTr("Off, a notification says \"New message\" instead of the text.")
                            multiline: true
                            topMargin: 0
                            textStyle.base: SystemDefaults.TextStyles.SubtitleText
                            textStyle.color: ui.palette.secondaryTextOnPlain
                        }
                    }
                    ToggleButton {
                        verticalAlignment: VerticalAlignment.Center
                        checked: settings.notifyPreview
                        onCheckedChanged: settings.notifyPreview = checked
                    }
                }
                Container {
                    topMargin: zoom * ui.du(3)
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Container {
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                        verticalAlignment: VerticalAlignment.Center
                        Label {
                            text: qsTr("Call ringtone")
                            bottomMargin: 0
                        }
                        Label {
                            text: settings.ringtone == "" ? qsTr("Phone's ringtone") : settings.ringtoneName(settings.ringtone)
                            topMargin: 0
                            textStyle.base: SystemDefaults.TextStyles.SubtitleText
                            textStyle.color: ui.palette.secondaryTextOnPlain
                        }
                    }
                    Button {
                        verticalAlignment: VerticalAlignment.Center
                        preferredWidth: zoom * ui.du(20)
                        text: qsTr("Change")
                        onClicked: nav.push(ringtoneDef.createObject())
                    }
                }
                Container {
                    topMargin: zoom * ui.du(3)
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Container {
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                        verticalAlignment: VerticalAlignment.Center
                        Label {
                            text: qsTr("Start at boot")
                            bottomMargin: 0
                        }
                        Label {
                            text: qsTr("Brings HyperBerry back within 6 minutes of a reboot, or if it stops, with the app closed.")
                            multiline: true
                            topMargin: 0
                            textStyle.base: SystemDefaults.TextStyles.SubtitleText
                            textStyle.color: ui.palette.secondaryTextOnPlain
                        }
                    }
                    ToggleButton {
                        verticalAlignment: VerticalAlignment.Center
                        checked: settings.startAtBoot
                        onCheckedChanged: settings.startAtBoot = checked
                    }
                }
                Container {
                    topMargin: zoom * ui.du(3)
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Container {
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                        verticalAlignment: VerticalAlignment.Center
                        Label {
                            text: qsTr("Hub Delete deletes the chat")
                            bottomMargin: 0
                        }
                        Label {
                            text: qsTr("Off, the Hub's Delete only removes the item from the Hub. On, it also deletes the chat, as the chat list's Delete does.")
                            multiline: true
                            topMargin: 0
                            textStyle.base: SystemDefaults.TextStyles.SubtitleText
                            textStyle.color: ui.palette.secondaryTextOnPlain
                        }
                    }
                    ToggleButton {
                        verticalAlignment: VerticalAlignment.Center
                        checked: settings.hubDeleteChat
                        onCheckedChanged: settings.hubDeleteChat = checked
                    }
                }
            }
        }
    }
}
