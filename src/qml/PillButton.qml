// A pill-shaped button: "primary" (black), "secondary" (white, outlined),
// "danger" (white, red text) or "ghost" (no border).
import QtQuick

Rectangle {
    id: btn
    property string text: ""
    property string kind: "secondary"
    property string icon: ""            // "plus", "stop", "send", "back" or ""
    property bool small: false
    property bool tiny: false           // the 28 px action buttons under an answer
    property var theme
    signal clicked()

    readonly property bool primary: kind === "primary"
    implicitHeight: tiny ? 28 : small ? 32 : 40
    implicitWidth: row.implicitWidth + (tiny ? 20 : small ? 24 : 32)
    radius: height / 2
    opacity: enabled ? 1 : 0.45
    scale: mouse.pressed && enabled ? 0.97 : 1
    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: 140 } }
    Behavior on border.color { ColorAnimation { duration: 140 } }
    Behavior on opacity { NumberAnimation { duration: 140 } }
    color: primary ? (mouse.containsMouse ? theme.primaryHover : theme.primary)
                   : (mouse.containsMouse && kind !== "ghost" ? theme.surfaceMuted : (kind === "ghost" ? "transparent" : theme.surface))
    border.width: primary || kind === "ghost" ? 0 : 1
    border.color: kind === "danger" ? theme.dangerBorder : theme.borderControl

    Accessible.role: Accessible.Button
    Accessible.name: text
    // Screen readers and other accessibility tools press buttons this way.
    Accessible.onPressAction: if (btn.enabled) btn.clicked()
    activeFocusOnTab: true
    Keys.onReturnPressed: if (enabled) btn.clicked()
    Keys.onSpacePressed: if (enabled) btn.clicked()

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Rectangle {
            visible: btn.icon === "stop"
            width: 10; height: 10; radius: 2
            color: btn.primary ? btn.theme.primaryText : btn.theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
        Glyph {
            visible: btn.icon === "send" || btn.icon === "plus" || btn.icon === "back"
            name: btn.icon === "send" ? "arrowUp" : btn.icon === "back" ? "arrowLeft" : "plus"
            size: btn.small ? 13 : 15
            stroke: 1.8
            color: btn.primary ? btn.theme.primaryText : btn.theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: btn.text
            font.family: btn.theme.font
            font.pixelSize: btn.tiny ? 12 : btn.small ? 13 : 14
            font.weight: Font.Medium
            color: btn.primary ? btn.theme.primaryText : (btn.kind === "danger" ? btn.theme.danger : btn.theme.text)
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Rectangle {
        // keyboard focus ring
        anchors.fill: parent; anchors.margins: -3; radius: height / 2
        color: "transparent"; border.width: 2; border.color: btn.theme.accent
        visible: btn.activeFocus
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: btn.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (btn.enabled) btn.clicked()
    }
}
