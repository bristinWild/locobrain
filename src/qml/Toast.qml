// The dark pill notice at the top of the content (approved design).
import QtQuick

Rectangle {
    id: toast
    property var theme
    property string message: ""
    property bool isError: false

    function show(text, error) {
        toast.message = text
        toast.isError = !!error
        hideTimer.restart()
    }

    visible: opacity > 0
    opacity: message ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 150 } }
    implicitWidth: row.implicitWidth + 28
    implicitHeight: 36
    radius: 18
    color: theme.toast
    transform: Translate { y: toast.message ? 0 : -10; Behavior on y { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } } }
    border.width: 1
    border.color: theme.dark ? "#2D2D3D" : "transparent"

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 10
        Rectangle {
            width: 18; height: 18; radius: 9
            color: toast.isError ? toast.theme.danger : toast.theme.accent
            anchors.verticalCenter: parent.verticalCenter
            Glyph { anchors.centerIn: parent; visible: !toast.isError; name: "check"; size: 11; stroke: 1.8; color: toast.theme.toastText }
            Text { anchors.centerIn: parent; visible: toast.isError; text: "!"; color: toast.theme.toastText; font.pixelSize: 11; font.bold: true }
        }
        Text {
            text: toast.message
            textFormat: Text.PlainText
            color: toast.theme.toastText; font.family: toast.theme.font; font.pixelSize: 13
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Timer { id: hideTimer; interval: 2800; onTriggered: toast.message = "" }
}
