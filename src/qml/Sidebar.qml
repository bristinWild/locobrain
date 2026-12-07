pragma ComponentBehavior: Bound
// Left sidebar (approved design): logo, New chat, projects, gateway status, Settings.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: side
    property var store
    property var theme
    signal newProjectRequested()

    color: theme.sidebar
    implicitWidth: 260

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        anchors.topMargin: 20
        spacing: 16

        // Logo
        RowLayout {
            Layout.leftMargin: 6
            spacing: 10
            LogoMark { theme: side.theme; size: 30 }
            Text { text: "LocoBrain"; color: side.theme.text; font.family: side.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
        }

        // A new chat in the open project.
        PillButton {
            Layout.fillWidth: true
            theme: side.theme
            text: "New chat"; icon: "plus"
            enabled: side.store.ready && side.store.projects.length > 0
            onClicked: side.store.newChat()
        }

        // Projects header
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Text { text: "Projects"; color: side.theme.textSecondary; font.family: side.theme.font; font.pixelSize: 12; Layout.fillWidth: true }
            Rectangle {
                width: 26; height: 26; radius: 13
                color: plusMouse.containsMouse ? side.theme.hover : side.theme.surface
                border.color: side.theme.borderControl
                Accessible.role: Accessible.Button
                Accessible.name: "New project"
                Text { anchors.centerIn: parent; text: "+"; color: side.theme.textSoft; font.pixelSize: 15; font.bold: true }
                MouseArea { id: plusMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: "New project"; Accessible.onPressAction: side.newProjectRequested(); onClicked: side.newProjectRequested() }
            }
        }

        // Projects list
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: side.store.projects
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Column {
              id: entry
              required property var modelData
              readonly property bool open: side.store.selectedProjectId === modelData.id && (side.store.page === "project" || side.store.page === "chat" || side.store.page === "map")
              width: list.width
              spacing: 2

              Rectangle {
                id: item
                readonly property var modelData: entry.modelData
                // The project row is highlighted on its own page; in a chat the chat is.
                readonly property bool selected: entry.open && side.store.page === "project"
                width: list.width
                height: 38
                radius: side.theme.radiusItem
                color: selected ? side.theme.surface : (rowMouse.containsMouse ? side.theme.hover : "transparent")
                Behavior on color { ColorAnimation { duration: 130 } }
                Rectangle {
                    visible: item.selected
                    x: 0; width: 3; height: 18; radius: 1.5
                    anchors.verticalCenter: parent.verticalCenter
                    gradient: Gradient {
                        GradientStop { position: 0; color: side.theme.brandA }
                        GradientStop { position: 1; color: side.theme.brandB }
                    }
                }
                border.width: selected ? 1 : 0
                border.color: side.theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10
                    Glyph { name: "folder"; color: side.theme.textSoft; size: 15 }
                    Text {
                        Layout.fillWidth: true
                        text: item.modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: side.theme.text
                        font.family: side.theme.font; font.pixelSize: 14
                        font.weight: entry.open ? Font.Medium : Font.Normal
                    }
                    Text { text: item.modelData.chatCount || ""; color: side.theme.textSecondary; font.pixelSize: 12 }
                }
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: item.modelData.name; Accessible.onPressAction: side.store.openProject(item.modelData.id); onClicked: side.store.openProject(item.modelData.id) }
              }

              // The open project's chats (the 8 most recent; the project page lists all).
              Repeater {
                model: entry.open ? side.store.conversations.slice(0, 8) : []
                delegate: Rectangle {
                    id: chatRow
                    required property var modelData
                    readonly property bool selected: side.store.page === "chat" && !!side.store.conversation && side.store.conversation.id === modelData.id
                    x: 22
                    width: list.width - 22
                    height: 32
                    radius: side.theme.radiusItem
                    color: selected ? side.theme.surface : (chatMouse.containsMouse ? side.theme.hover : "transparent")
                    Behavior on color { ColorAnimation { duration: 130 } }
                    border.width: selected ? 1 : 0
                    border.color: side.theme.border
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.title || "New chat"
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 12; width: parent.width - 20
                        text: chatRow.modelData.title || "New chat"
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: chatRow.selected ? side.theme.text : side.theme.textMuted
                        font.family: side.theme.font; font.pixelSize: 13
                    }
                    Rectangle {
                        // writing an answer
                        visible: side.store.streamingConversationId === chatRow.modelData.id
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 6; height: 6; radius: 3; color: side.theme.accent
                    }
                    MouseArea { id: chatMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: chatRow.modelData.title || "New chat"; Accessible.onPressAction: side.store.openChat(chatRow.modelData.id); onClicked: side.store.openChat(chatRow.modelData.id) }
                }
              }
            }

            Text {
                visible: list.count === 0 && side.store.ready
                width: list.width
                leftPadding: 8; rightPadding: 8
                wrapMode: Text.Wrap
                text: "No projects yet. Press + to create one."
                color: side.theme.textSecondary; font.family: side.theme.font; font.pixelSize: 13
            }
        }

        // AI Gateway status card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 52
            radius: 12
            color: gwMouse.containsMouse ? side.theme.surfaceMuted : side.theme.surface
            border.color: side.theme.border
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 10
                Rectangle {
                    width: 8; height: 8; radius: 4
                    color: side.store.gatewayReady ? side.theme.accent : side.store.gateway === "checking" ? side.theme.borderControl : side.theme.warn
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Text { text: "AI Gateway"; color: side.theme.text; font.family: side.theme.font; font.pixelSize: 13; font.weight: Font.Medium }
                    Text { text: side.store.gatewayLine; color: side.theme.textSecondary; font.family: side.theme.font; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                }
            }
            Accessible.role: Accessible.Button
            Accessible.name: "AI Gateway: " + side.store.gatewayLine
            Accessible.onPressAction: gwMouse.open()
            MouseArea { id: gwMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                function open() { if (side.store.gatewayReady || side.store.gateway === "checking") side.store.page = "settings"; else side.store.openSetup() }
                onClicked: open() }
        }

        // Settings
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 38
            radius: side.theme.radiusItem
            readonly property bool selected: side.store.page === "settings"
            color: selected ? side.theme.surface : (setMouse.containsMouse ? side.theme.hover : "transparent")
            Behavior on color { ColorAnimation { duration: 130 } }
            border.width: selected ? 1 : 0
            border.color: side.theme.border
            Accessible.role: Accessible.Button
            Accessible.name: "Settings"
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 10; spacing: 10
                Glyph { name: "gear"; color: side.theme.textSoft; size: 16 }
                Text { text: "Settings"; color: side.theme.text; font.family: side.theme.font; font.pixelSize: 14; Layout.fillWidth: true }
            }
            MouseArea { id: setMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: "Settings"; Accessible.onPressAction: side.store.page = "settings"; onClicked: side.store.page = "settings" }
        }
    }
}
