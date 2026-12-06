// The message box (approved design): a white pill with Send, or Stop while
// an answer is being written. Enter sends; Shift+Enter starts a new line.
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: composer
    property var theme
    property bool busy: false               // an answer is being written
    property bool blocked: false            // can't chat right now (see the banner)
    property string placeholder: "Type a message…"
    signal sendRequested(string text)
    signal stopRequested()

    readonly property bool canSend: !busy && !blocked && field.text.trim().length > 0
    spacing: 8

    function clear() { field.text = "" }
    function restore(text) { if (!field.text) field.text = text }
    function focusField() { field.forceActiveFocus() }
    function submit() {
        if (!canSend) return
        composer.sendRequested(field.text)
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: Math.max(52, scroll.implicitHeight + 16)
        radius: Math.min(height / 2, 26)
        color: composer.theme.surface
        border.color: field.activeFocus ? composer.theme.borderControl : composer.theme.border
        // Soft shadow (the design's 0 2px 10px rgba(0,0,0,.05)).
        Rectangle { z: -1; anchors.fill: parent; anchors.topMargin: 2; anchors.bottomMargin: -2; radius: parent.radius; color: composer.theme.shadow }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 18; anchors.rightMargin: 6; anchors.topMargin: 6; anchors.bottomMargin: 6
            spacing: 8

            // Plain TextEdit, not a styled TextArea: Basecamp's macOS style
            // ignores custom control backgrounds (DEVELOPMENT.md §12).
            Flickable {
                id: scroll
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                implicitHeight: Math.min(field.implicitHeight + 16, 140)
                Layout.preferredHeight: implicitHeight
                contentWidth: width
                contentHeight: field.implicitHeight + 16
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                // Keep the caret in view as the text grows.
                function ensureVisible(r) {
                    if (contentY >= r.y) contentY = r.y
                    else if (contentY + height <= r.y + r.height + 16) contentY = r.y + r.height + 16 - height
                }
                TextEdit {
                    id: field
                    y: 8
                    width: scroll.width
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    // Typing stays open while chat is unavailable; only sending waits.
                    selectByMouse: true
                    color: composer.theme.text
                    selectionColor: composer.theme.selection; selectedTextColor: composer.theme.text
                    font.family: composer.theme.font; font.pixelSize: 14
                    Accessible.role: Accessible.EditableText
                    Accessible.name: "Message"
                    onCursorRectangleChanged: scroll.ensureVisible(cursorRectangle)
                    Keys.onPressed: function (event) {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true
                            composer.submit()
                        }
                    }
                    Text {
                        visible: !field.text && !field.preeditText
                        text: composer.placeholder
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        width: parent.width
                        color: composer.theme.textSecondary; font: field.font
                    }
                }
                MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.IBeamCursor; onClicked: field.forceActiveFocus() }
            }

            PillButton {
                Layout.alignment: Qt.AlignBottom
                theme: composer.theme
                kind: "primary"
                icon: composer.busy ? "stop" : "send"
                text: composer.busy ? "Stop" : "Send"
                enabled: composer.busy || composer.canSend
                onClicked: composer.busy ? composer.stopRequested() : composer.submit()
            }
        }
    }

    Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        text: "Runs on your machine through AI Gateway. Nothing leaves this device."
        color: composer.theme.textSecondary; font.family: composer.theme.font; font.pixelSize: 12
        wrapMode: Text.Wrap
    }
}
