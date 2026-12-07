pragma ComponentBehavior: Bound
// Import a folder into the project's memory (2.1). Basecamp apps can't open
// the system file dialog, so this is LocoBrain's own folder picker: the
// backend lists folders (browseFolder), the user walks to one or pastes its
// path, and the backend imports it in the background.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dlg
    property var theme
    property var store
    property string path: ""
    property string parentPath: ""
    property var folders: []
    property bool truncated: false
    property string error: ""
    property bool busy: false

    function openAt(start) {
        error = ""
        busy = false
        open()
        go(start || "")
    }
    function go(p) {
        dlg.store.browseFolder(p, function (v, err) {
            if (!v) { dlg.error = err || "Folder not found"; return }
            dlg.error = ""
            dlg.path = v.path
            dlg.parentPath = v.parent || ""
            dlg.folders = v.folders || []
            dlg.truncated = !!v.truncated
            pathField.text = v.path
            list.positionViewAtBeginning()
        })
    }
    function submit() {
        var p = pathField.text.trim()
        if (!p) { error = "Choose a folder to import"; return }
        busy = true
        dlg.store.importFolder(p, function (ok, err) {
            dlg.busy = false
            if (ok) dlg.close()
            else dlg.error = err
        })
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, (parent ? parent.width : 560) - 48)
    height: Math.min(600, (parent ? parent.height : 600) - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: dlg.theme.scrim }
    background: Rectangle { radius: dlg.theme.radiusCard; color: dlg.theme.surface; border.color: dlg.theme.border }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 190; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110 } }

    contentItem: ColumnLayout {
        spacing: 12
        Text { text: "Import a folder"; color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 18; font.weight: Font.DemiBold }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            lineHeight: 1.25
            text: "A repo, docs or notes. LocoBrain reads the text and code files in it and keeps a searchable copy on this device. "
                  + "It skips hidden files (like .env), dependencies, build output, binaries and anything in .gitignore."
            color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 13
        }

        // Path: walk to it below, or paste it here.
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 40
                radius: 20
                color: dlg.theme.surface
                border.color: pathField.activeFocus ? dlg.theme.text : dlg.theme.borderControl
                TextInput {
                    id: pathField
                    anchors.fill: parent
                    anchors.leftMargin: 16; anchors.rightMargin: 16
                    verticalAlignment: TextInput.AlignVCenter
                    color: dlg.theme.text; font.family: dlg.theme.mono; font.pixelSize: 12
                    selectByMouse: true
                    selectionColor: dlg.theme.selection
                    selectedTextColor: dlg.theme.text
                    clip: true
                    Accessible.name: "Folder path"
                    onTextEdited: dlg.error = ""
                    onAccepted: dlg.go(text)
                }
            }
            PillButton { theme: dlg.theme; small: true; text: "Go"; onClicked: dlg.go(pathField.text) }
        }

        // Folders inside the current one.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 12
            color: dlg.theme.surfaceMuted
            border.color: dlg.theme.border
            clip: true
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                header: Item {
                    width: list.width
                    height: dlg.parentPath ? 36 : 0
                    visible: !!dlg.parentPath
                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: upMouse.containsMouse ? dlg.theme.hover : "transparent"
                        Row { anchors.verticalCenter: parent.verticalCenter; x: 12; spacing: 8
                            Glyph { name: "arrowUp"; size: 13; color: dlg.theme.textSoft; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: "Up one level"; color: dlg.theme.textSoft; font.family: dlg.theme.font; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter } }
                        Accessible.role: Accessible.Button
                        Accessible.name: "Up one level"
                        Accessible.onPressAction: dlg.go(dlg.parentPath)
                        MouseArea { id: upMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: dlg.go(dlg.parentPath) }
                    }
                }
                model: dlg.folders
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    width: list.width
                    height: 36
                    radius: 8
                    color: rowMouse.containsMouse ? dlg.theme.hover : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: "Open " + row.modelData.name
                    Accessible.onPressAction: dlg.go(row.modelData.path)
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 12
                        spacing: 10
                        Glyph { name: "chevronRight"; color: dlg.theme.textSecondary; size: 11; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            width: list.width - 60
                            text: row.modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 13
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: dlg.go(row.modelData.path) }
                }
                footer: Text {
                    width: list.width
                    visible: dlg.truncated
                    height: visible ? 30 : 0
                    leftPadding: 12; topPadding: 8
                    text: "Only the first 1,000 folders are listed. Type the path above to go further."
                    color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 12
                }
                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0 && !dlg.error
                    text: "No folders inside this one"
                    color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 13
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: !!dlg.error
            text: dlg.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: dlg.theme.danger; font.family: dlg.theme.font; font.pixelSize: 12
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: "Stays on this device."
                color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 12
            }
            PillButton { theme: dlg.theme; text: "Cancel"; onClicked: dlg.close() }
            PillButton {
                theme: dlg.theme; kind: "primary"
                text: dlg.busy ? "Starting…" : "Import this folder"
                enabled: !dlg.busy && !dlg.store.importingVisibly && pathField.text.trim().length > 0
                onClicked: dlg.submit()
            }
        }
    }
}
