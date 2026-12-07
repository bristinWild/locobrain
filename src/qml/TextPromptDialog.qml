// A small modal asking for one line of text (new project, rename).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dlg
    property var theme
    property string title: ""
    property string label: ""
    property string placeholder: ""
    property string confirmText: "Save"
    property string error: ""
    property int maxLength: 80
    signal submitted(string text)

    function openWith(initial) {
        field.text = initial || ""
        error = ""
        open()
        field.forceActiveFocus()
        field.selectAll()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(420, (parent ? parent.width : 420) - 48)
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

    function submit() {
        var t = field.text.trim()
        if (!t) { error = dlg.label + " can't be empty"; return }
        submitted(t)
    }

    contentItem: ColumnLayout {
        spacing: 14
        Text { text: dlg.title; color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 18; font.weight: Font.DemiBold }
        ColumnLayout {
            spacing: 6
            Layout.fillWidth: true
            Text { text: dlg.label; color: dlg.theme.textSoft; font.family: dlg.theme.font; font.pixelSize: 13; font.weight: Font.Medium }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 42
                radius: 21
                color: dlg.theme.surface
                border.color: field.activeFocus ? dlg.theme.text : dlg.theme.borderControl
                TextInput {
                    id: field
                    anchors.fill: parent
                    anchors.leftMargin: 16; anchors.rightMargin: 16
                    verticalAlignment: TextInput.AlignVCenter
                    maximumLength: dlg.maxLength
                    color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 14
                    selectByMouse: true
                    selectionColor: dlg.theme.selection
                    selectedTextColor: dlg.theme.text
                    clip: true
                    Accessible.name: dlg.label
                    onTextChanged: dlg.error = ""
                    onAccepted: dlg.submit()
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !field.text
                        text: dlg.placeholder
                        color: dlg.theme.textSecondary; font: field.font
                    }
                }
            }
            Text {
                visible: !!dlg.error
                text: dlg.error
                color: dlg.theme.danger; font.family: dlg.theme.font; font.pixelSize: 12
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Item { Layout.fillWidth: true }
            PillButton { theme: dlg.theme; text: "Cancel"; onClicked: dlg.close() }
            PillButton { theme: dlg.theme; kind: "primary"; text: dlg.confirmText; onClicked: dlg.submit() }
        }
    }
}
