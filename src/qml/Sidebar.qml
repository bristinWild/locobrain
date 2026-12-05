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
            Rectangle {
                width: 30; height: 30; radius: 9; color: side.theme.text
                Text { anchors.centerIn: parent; text: "+"; color: side.theme.accent; font.pixelSize: 18; font.bold: true }
            }
            Text { text: "LocoBrain"; color: side.theme.text; font.family: side.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
        }

        // Chats arrive in milestone 1.4; until then New chat is shown but off.
        PillButton {
            Layout.fillWidth: true
            theme: side.theme
            text: "New chat"; icon: "plus"
            enabled: false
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
                MouseArea { id: plusMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.newProjectRequested() }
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

            delegate: Rectangle {
                id: item
                required property var modelData
                readonly property bool selected: side.store.page === "project" && side.store.selectedProjectId === modelData.id
                width: list.width
                height: 38
                radius: side.theme.radiusItem
                color: selected ? side.theme.surface : (rowMouse.containsMouse ? side.theme.hover : "transparent")
                border.width: selected ? 1 : 0
                border.color: side.theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10
                    Text { text: "▭"; color: side.theme.textSoft; font.pixelSize: 14 }
                    Text {
                        Layout.fillWidth: true
                        text: item.modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: side.theme.text
                        font.family: side.theme.font; font.pixelSize: 14
                        font.weight: item.selected ? Font.Medium : Font.Normal
                    }
                    Text { text: item.modelData.chatCount || ""; color: side.theme.textSecondary; font.pixelSize: 12 }
                }
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.store.openProject(item.modelData.id) }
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
                    color: side.store.gateway === "found" && side.store.models.length ? side.theme.accent : side.theme.warn
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Text { text: "AI Gateway"; color: side.theme.text; font.family: side.theme.font; font.pixelSize: 13; font.weight: Font.Medium }
                    Text { text: side.store.gatewayLine; color: side.theme.textSecondary; font.family: side.theme.font; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                }
            }
            MouseArea { id: gwMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.store.page = "settings" }
        }

        // Settings
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 38
            radius: side.theme.radiusItem
            readonly property bool selected: side.store.page === "settings"
            color: selected ? side.theme.surface : (setMouse.containsMouse ? side.theme.hover : "transparent")
            border.width: selected ? 1 : 0
            border.color: side.theme.border
            Accessible.role: Accessible.Button
            Accessible.name: "Settings"
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 10; spacing: 10
                Text { text: "⚙"; color: side.theme.textSoft; font.pixelSize: 15 }
                Text { text: "Settings"; color: side.theme.text; font.family: side.theme.font; font.pixelSize: 14; Layout.fillWidth: true }
            }
            MouseArea { id: setMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.store.page = "settings" }
        }
    }
}
