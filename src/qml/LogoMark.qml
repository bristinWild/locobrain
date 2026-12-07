// LocoBrain's mark: the app logo (a neon brain), as a rounded tile or circle.
import QtQuick

Item {
    id: mark
    property var theme
    property bool round: false
    property int size: 30
    width: size; height: size

    Image {
        anchors.fill: parent
        source: "logo.png"
        sourceSize.width: mark.size * 3; sourceSize.height: mark.size * 3
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        visible: !mark.round
    }
    // The round version crops the tile to a circle (a clipped copy, no effects needed).
    Item {
        anchors.fill: parent
        visible: mark.round
        clip: true
        Rectangle { anchors.fill: parent; radius: width / 2; color: "#0A0A13" }
        Image {
            anchors.centerIn: parent
            width: mark.size * 0.8; height: width
            source: "logo.png"
            sourceSize.width: mark.size * 3; sourceSize.height: mark.size * 3
            smooth: true; mipmap: true
        }
    }
}
