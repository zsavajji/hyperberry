import bb.cascades 1.4

// Settings: a list of groups, each its own page, saved as they change.
Page {
    id: page
    titleBar: TitleBar {
        title: qsTr("Settings")
    }
    attachedObjects: [
        ComponentDefinition {
            id: profileDef
            source: "ProfilePage.qml"
        },
        ComponentDefinition {
            id: appearanceDef
            source: "AppearanceSettingsPage.qml"
        },
        ComponentDefinition {
            id: chatSettingsDef
            source: "ChatSettingsPage.qml"
        },
        ComponentDefinition {
            id: notificationDef
            source: "NotificationSettingsPage.qml"
        },
        ComponentDefinition {
            id: dataDef
            source: "DataSettingsPage.qml"
        },
        ComponentDefinition {
            id: translationDef
            source: "TranslationSettingsPage.qml"
        }
    ]
    onCreationCompleted: {
        var items = []
        if (engine.linked) {
            items.push({ title: qsTr("Account"), description: qsTr("Name, about, picture, unlink"), target: "account" })
        }
        items.push({ title: qsTr("Appearance"), description: qsTr("Theme, text size, interface"), target: "appearance" })
        items.push({ title: qsTr("Chats and Calls"), description: qsTr("Enter key, proximity sensor, video calls"), target: "chats" })
        items.push({ title: qsTr("Notifications"), description: qsTr("Preview, call ringtone, start at boot"), target: "notifications" })
        items.push({ title: qsTr("Data and storage"), description: qsTr("Automatic downloads, mobile data, cache"), target: "data" })
        items.push({ title: qsTr("Translation"), description: qsTr("Service, API key"), target: "translation" })
        rows.append(items)
    }
    function openPage(target) {
        if (target == "account") {
            nav.push(profileDef.createObject())
        } else if (target == "appearance") {
            nav.push(appearanceDef.createObject())
        } else if (target == "chats") {
            nav.push(chatSettingsDef.createObject())
        } else if (target == "notifications") {
            nav.push(notificationDef.createObject())
        } else if (target == "data") {
            nav.push(dataDef.createObject())
        } else if (target == "translation") {
            nav.push(translationDef.createObject())
        }
    }
    Container {
        background: nav.pageBackground
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ListView {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            dataModel: ArrayDataModel {
                id: rows
            }
            listItemComponents: ListItemComponent {
                StandardListItem {
                    title: ListItemData.title
                    description: ListItemData.description
                }
            }
            onTriggered: page.openPage(dataModel.data(indexPath).target)
        }
    }
}
