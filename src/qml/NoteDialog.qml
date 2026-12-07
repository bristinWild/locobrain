// Write or edit a note in the project's memory (2.1). Markdown is fine:
// headings split it into passages.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dlg
    property var theme
    property string sourceId: ""            // "" = a new note
    property string error: ""
    signal submitted(string sourceId, string title, string body)

    function openNew() {
        sourceId = ""
        titleField.text = ""
        bodyEdit.text = ""
        error = ""
        open()
        titleField.forceActiveFocus()
    }
    function openEdit(source) {
        sourceId = source.id
        titleField.text = source.title || ""
        bodyEdit.text = source.body || ""
        error = ""
        open()
        bodyEdit.forceActiveFocus()
    }
    function submit() {
        var t = titleField.text.trim()
        if (!t) { error = "Give the note a title"; return }
        if (!bodyEdit.text.trim()) { error = "The note is empty"; return }
        submitted(sourceId, t, bodyEdit.text)
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(600, (parent ? parent.width : 600) - 48)
    height: Math.min(560, (parent ? parent.height : 560) - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: dlg.theme.scrim }
    background: Rectangle { radius: dlg.theme.radiusCard; color: dlg.theme.surface; border.color: dlg.theme.border }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 190; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110 } }

    contentItem: ColumnLayout {
        spacing: 12
        Text { text: dlg.sourceId ? "Edit note" : "New note"; color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 18; font.weight: Font.DemiBold }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 42
            radius: 21
            color: dlg.theme.surface
            border.color: titleField.activeFocus ? dlg.theme.text : dlg.theme.borderControl
            TextInput {
                id: titleField
                anchors.fill: parent
                anchors.leftMargin: 16; anchors.rightMargin: 16
                verticalAlignment: TextInput.AlignVCenter
                maximumLength: 120
                color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 14
                selectByMouse: true
                selectionColor: dlg.theme.selection
                selectedTextColor: dlg.theme.text
                clip: true
                Accessible.name: "Note title"
                onTextEdited: dlg.error = ""
                KeyNavigation.tab: bodyEdit
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !titleField.text
                    text: "Title, e.g. Design decisions"
                    color: dlg.theme.textSecondary; font: titleField.font
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 12
            color: dlg.theme.surfaceMuted
            border.color: bodyEdit.activeFocus ? dlg.theme.text : dlg.theme.borderControl
            Flickable {
                id: bodyFlick
                anchors.fill: parent
                anchors.margins: 12
                contentHeight: bodyEdit.implicitHeight
                clip: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                TextEdit {
                    id: bodyEdit
                    width: bodyFlick.width - 8
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    selectionColor: dlg.theme.selection
                    selectedTextColor: dlg.theme.text
                    color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 14
                    Accessible.name: "Note"
                    onTextChanged: dlg.error = ""
                    onCursorRectangleChanged: {
                        if (cursorRectangle.y < bodyFlick.contentY) bodyFlick.contentY = cursorRectangle.y
                        else if (cursorRectangle.y + cursorRectangle.height > bodyFlick.contentY + bodyFlick.height)
                            bodyFlick.contentY = cursorRectangle.y + cursorRectangle.height - bodyFlick.height
                    }
                    Text {
                        visible: !bodyEdit.text && !bodyEdit.activeFocus
                        width: parent.width; wrapMode: Text.Wrap
                        text: "Anything LocoBrain should know about this project: decisions, how things work, who does what. Markdown headings are fine."
                        color: dlg.theme.textSecondary; font: bodyEdit.font
                    }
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
            Text { Layout.fillWidth: true; text: "Used in this project's chats. Stays on this device."; color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 12 }
            PillButton { theme: dlg.theme; text: "Cancel"; onClicked: dlg.close() }
            PillButton { theme: dlg.theme; kind: "primary"; text: "Save note"; onClicked: dlg.submit() }
        }
    }
}
