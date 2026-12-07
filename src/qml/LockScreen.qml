// Shown instead of the app while the database is encrypted and locked.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: lock
    property var store
    property var theme
    color: theme.sidebar

    property string error: ""
    property bool busy: false

    function submit() {
        if (busy || !field.text) { if (!field.text) error = "Type your passphrase."; return }
        busy = true; error = ""
        store.unlock(field.text, function (ok, err) {
            busy = false
            if (ok) field.clear()
            else { error = err; field.focusField() }
        })
    }
    onVisibleChanged: if (visible) { field.clear(); error = ""; field.focusField() }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(360, lock.width - 48)
        spacing: 14
        Text { Layout.alignment: Qt.AlignHCenter; text: "LocoBrain"; color: lock.theme.text; font.family: lock.theme.font; font.pixelSize: 20; font.weight: Font.DemiBold }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: "Your data is encrypted. Enter your passphrase to open it."
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true; wrapMode: Text.Wrap
            color: lock.theme.textSecondary; font.family: lock.theme.font; font.pixelSize: 13
        }
        PassphraseField {
            id: field
            Layout.fillWidth: true
            theme: lock.theme
            placeholder: "Passphrase"
            onAccepted: lock.submit()
        }
        Text {
            visible: !!lock.error
            Layout.fillWidth: true; wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: lock.error
            color: lock.theme.danger; font.family: lock.theme.font; font.pixelSize: 12
            Accessible.role: Accessible.AlertMessage
        }
        PillButton {
            Layout.alignment: Qt.AlignHCenter
            theme: lock.theme; kind: "primary"
            text: lock.busy ? "Opening…" : "Unlock"
            enabled: !lock.busy
            onClicked: lock.submit()
        }
    }
}
