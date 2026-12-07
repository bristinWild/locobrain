// A modal asking to confirm something that can't be undone.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dlg
    property var theme
    property string title: ""
    property string message: ""
    property string confirmText: "Delete"
    signal confirmed()

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(440, (parent ? parent.width : 440) - 48)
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
        Text { text: dlg.title; color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Text { text: dlg.message; textFormat: Text.PlainText; color: dlg.theme.textSoft; font.family: dlg.theme.font; font.pixelSize: 14; Layout.fillWidth: true; wrapMode: Text.Wrap; lineHeight: 1.3 }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 8
            Item { Layout.fillWidth: true }
            PillButton { theme: dlg.theme; text: "Cancel"; onClicked: dlg.close() }
            PillButton { theme: dlg.theme; kind: "danger"; text: dlg.confirmText; onClicked: { dlg.close(); dlg.confirmed() } }
        }
    }
}
