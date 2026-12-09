// Settings → Security: encryption at rest (2.4).
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card
    property var store
    property var theme

    // "" | "enable" | "change"
    property string mode: ""
    property string error: ""
    property bool busy: false

    implicitHeight: col.implicitHeight + 36
    radius: theme.radiusCard; color: theme.surface; border.color: theme.border

    function reset() { mode = ""; error = ""; busy = false; cur.clear(); pw1.clear(); pw2.clear() }
    function finish(ok, err, message) {
        busy = false
        if (ok) { reset(); store.notice(message, false) } else error = err
    }
    function submit() {
        if (busy) return
        error = ""
        if (mode === "change" && !cur.text) { error = "Type your current passphrase."; return }
        if (pw1.text.length < 8) { error = "Use at least 8 characters."; return }
        if (pw1.text !== pw2.text) { error = "The two passphrases don't match."; return }
        busy = true
        if (mode === "enable")
            store.enableEncryption(pw1.text, function (ok, err) { card.finish(ok, err, "Your data is now encrypted") })
        else
            store.changePassphrase(cur.text, pw1.text, function (ok, err) { card.finish(ok, err, "Passphrase changed") })
    }

    ColumnLayout {
        id: col
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text { text: "Security"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
            Rectangle {
                visible: card.store.encrypted
                implicitWidth: pill.implicitWidth + 16; implicitHeight: 22; radius: 11
                color: card.theme.accentSoft
                Text { id: pill; anchors.centerIn: parent; text: "Encrypted"; color: card.theme.accent; font.family: card.theme.font; font.pixelSize: 11; font.weight: Font.Medium }
            }
            Item { Layout.fillWidth: true }
        }

        Text {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: card.store.encrypted && card.store.unattended
                  ? "Everything LocoBrain keeps is encrypted on this device. It was opened at start with the passphrase file named in server.json, so it stays open for agents when this window closes. Lock now closes it until you type the passphrase."
                  : card.store.encrypted
                  ? "Everything LocoBrain keeps (chats, notes, passages, remembered facts) is encrypted on this device. You enter the passphrase each time LocoBrain starts."
                  : "Encrypt everything LocoBrain keeps on this device with a passphrase. Anyone who copies the file without the passphrase sees nothing readable."
            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 13
        }

        // Actions
        RowLayout {
            visible: card.mode === ""
            spacing: 8
            PillButton { visible: !card.store.encrypted; theme: card.theme; kind: "primary"; text: "Turn on encryption"; onClicked: { card.mode = "enable"; pw1.focusField() } }
            PillButton { visible: card.store.encrypted; theme: card.theme; text: "Lock now"; onClicked: card.store.lockNow() }
            PillButton { visible: card.store.encrypted; theme: card.theme; text: "Change passphrase"; onClicked: { card.mode = "change"; cur.focusField() } }
        }

        // 0.4.0: the owner key (agent door management for programs)
        ColumnLayout {
            visible: card.mode === "" && !card.store.locked && !!card.store.agents.ownerKey
            Layout.fillWidth: true
            spacing: 6
            Text {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "Owner key: lets a program on this computer create projects and agent connections through the agent door, without this window. Anyone who can read the file has that power. It is in:"
                color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 13
            }
            Text {
                Layout.fillWidth: true; elide: Text.ElideLeft
                text: card.store.agents.ownerKey || ""
                color: card.theme.textSecondary; font.family: "monospace"; font.pixelSize: 12
            }
            PillButton { theme: card.theme; text: "Replace owner key"; onClicked: card.store.rotateOwnerKey() }
        }

        // Form
        ColumnLayout {
            visible: card.mode !== ""
            Layout.fillWidth: true
            spacing: 8
            Text {
                visible: card.mode === "enable"
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "There is no reset. If you forget this passphrase, your data can't be recovered by anyone, including us. Write it down somewhere safe."
                color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
            }
            PassphraseField { id: cur; visible: card.mode === "change"; Layout.fillWidth: true; theme: card.theme; label: "Current passphrase"; placeholder: "Current passphrase"; onAccepted: pw1.focusField() }
            PassphraseField { id: pw1; Layout.fillWidth: true; theme: card.theme; label: "New passphrase"; placeholder: card.mode === "enable" ? "Passphrase (8+ characters)" : "New passphrase (8+ characters)"; onAccepted: pw2.focusField() }
            PassphraseField { id: pw2; Layout.fillWidth: true; theme: card.theme; label: "Repeat passphrase"; placeholder: "Repeat passphrase"; onAccepted: card.submit() }
            Text {
                visible: !!card.error
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: card.error
                color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
                Accessible.role: Accessible.AlertMessage
            }
            Text {
                visible: card.busy
                text: card.mode === "enable" ? "Encrypting… this can take a moment." : "Changing…"
                color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
            }
            RowLayout {
                spacing: 8
                PillButton { theme: card.theme; text: "Cancel"; enabled: !card.busy; onClicked: card.reset() }
                PillButton { theme: card.theme; kind: "primary"; enabled: !card.busy; text: card.mode === "enable" ? "Encrypt my data" : "Change passphrase"; onClicked: card.submit() }
            }
        }
    }
}
