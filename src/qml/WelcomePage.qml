// Shown when there is no project yet (or none is open).
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: page
    property var store
    property var theme
    signal newProjectRequested()
    color: theme.surfaceMuted

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(440, page.width - 48)
        spacing: 14
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            width: 52; height: 52; radius: 15; color: page.theme.text
            Text { anchors.centerIn: parent; text: "+"; color: page.theme.accent; font.pixelSize: 28; font.bold: true }
        }
        Text { Layout.alignment: Qt.AlignHCenter; text: "Welcome to LocoBrain"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 26; font.weight: Font.DemiBold }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: "A private assistant that knows your stuff. Start with a project: everything in it stays on this device."
            color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 14; lineHeight: 1.3
        }
        PillButton {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 6
            theme: page.theme; kind: "primary"; icon: "plus"
            text: page.store.projects.length ? "New project" : "Create your first project"
            enabled: page.store.ready
            onClicked: page.newProjectRequested()
        }
    }
}
