// A small status pill with a coloured outline. tone: "private" (red outline, so
// it stands out), "open" (green) or "neutral".
import QtQuick

Rectangle {
    id: pill
    property var theme
    property string text: ""
    property string tone: "neutral"
    property bool small: false

    readonly property color ink: tone === "private" ? theme.privateText : tone === "open" ? theme.accent : theme.textSoft
    implicitHeight: small ? 22 : 34
    implicitWidth: row.implicitWidth + (small ? 18 : 28)
    radius: height / 2
    color: tone === "private" ? theme.privateSoft : tone === "open" ? theme.accentSoft : "transparent"
    border.width: tone === "neutral" ? 1 : (small ? 1 : 1.5)
    border.color: tone === "private" ? theme.privateBorder : tone === "open" ? theme.accent : theme.borderControl
    Behavior on color { ColorAnimation { duration: 160 } }
    Behavior on border.color { ColorAnimation { duration: 160 } }
    Accessible.role: Accessible.StaticText
    Accessible.name: text

    Row {
        id: row
        anchors.centerIn: parent
        spacing: small ? 5 : 7
        Rectangle {
            visible: pill.tone !== "neutral"
            width: pill.small ? 6 : 7; height: width; radius: width / 2
            color: pill.ink
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: pill.text
            color: pill.ink
            font.family: pill.theme.font; font.pixelSize: pill.small ? 11 : 13; font.weight: Font.Medium
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
