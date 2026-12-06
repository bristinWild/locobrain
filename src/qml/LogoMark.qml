// LocoBrain's mark: a green ring with a plus on a black tile or circle.
import QtQuick

Rectangle {
    id: mark
    property var theme
    property bool round: false
    property int size: 30
    width: size; height: size
    radius: round ? size / 2 : size * 0.3
    color: theme.logoTile

    Rectangle {
        anchors.centerIn: parent
        width: Math.round(mark.size * 0.5); height: width; radius: width / 2
        color: "transparent"
        border.color: mark.theme.accent
        border.width: Math.max(1.5, mark.size / 16)
    }
    Rectangle { anchors.centerIn: parent; width: Math.round(mark.size * 0.27); height: Math.max(1.5, mark.size / 16); radius: 1; color: mark.theme.accent }
    Rectangle { anchors.centerIn: parent; height: Math.round(mark.size * 0.27); width: Math.max(1.5, mark.size / 16); radius: 1; color: mark.theme.accent }
}
