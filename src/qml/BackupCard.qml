// Settings → Backup: an encrypted copy in Logos Storage (2.6).
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card
    property var store
    property var theme

    readonly property var b: store.backup
    readonly property bool busy: !!b.busy
    readonly property bool ready: b.state === "ready"
    readonly property bool canBackup: ready && !!store.encrypted && !busy
    property bool restoring: false
    property bool fromId: false          // restoring from a backup ID (another device's) instead of the latest
    property string error: ""
    signal copyRequested(string text)
    readonly property bool canRestoreFromId: ready && !busy

    implicitHeight: col.implicitHeight + 36
    radius: theme.radiusCard; color: theme.surface; border.color: theme.border

    Component.onCompleted: store.checkBackup()

    function ago(ms) {
        var m = Math.round((Date.now() - ms) / 60000)
        if (m < 1) return "just now"
        if (m < 60) return m + " min ago"
        var h = Math.round(m / 60)
        if (h < 24) return h + " h ago"
        return Math.round(h / 24) + " d ago"
    }
    function size(n) { return n < 1048576 ? Math.max(1, Math.round(n / 1024)) + " KB" : (n / 1048576).toFixed(1) + " MB" }
    function phaseText() {
        var p = b.phase
        if (p === "snapshot") return "Making a copy…"
        if (p === "uploading") return "Uploading" + (b.total > 0 ? " · " + Math.round(100 * b.bytes / b.total) + "%" : "…")
        if (p === "publishing") return "Finishing…"
        if (p === "downloading") return "Downloading" + (b.total > 0 ? " · " + Math.round(100 * b.bytes / b.total) + "%" : "…")
        if (p === "restoring") return "Restoring…"
        return "Working…"
    }
    function reset() { restoring = false; fromId = false; error = ""; pass.clear(); idField.text = "" }
    function submit() {
        if (fromId && !idField.text.trim()) { error = "Paste the backup ID from your other device."; return }
        if (!pass.text) { error = "Type the passphrase the backup was made with."; return }
        error = ""
        var done = function (ok, err) { if (ok) card.reset(); else card.error = err }
        if (fromId) store.restoreBackupFrom(idField.text.trim(), pass.text, done)
        else store.restoreBackup(pass.text, done)
    }

    ColumnLayout {
        id: col
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text { text: "Backup"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
            Rectangle {
                visible: card.ready
                implicitWidth: pill.implicitWidth + 16; implicitHeight: 22; radius: 11
                color: card.theme.accentSoft
                Text { id: pill; anchors.centerIn: parent; text: "Storage ready"; color: card.theme.accent; font.family: card.theme.font; font.pixelSize: 11; font.weight: Font.Medium }
            }
            Item { Layout.fillWidth: true }
        }

        Text {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: card.b.share ? "Keep an encrypted copy in Logos Storage. Other devices of yours can download it by its ID, and only your passphrase opens it."
                               : "Keep an encrypted copy in Logos Storage on this device. Only you can open it, with your passphrase. It is not shared with other peers."
            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 13
        }

        Text {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: !card.store.encrypted || !card.ready
            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 13; font.italic: true
            text: !card.store.encrypted ? "Turn on encryption first. Backups are the encrypted file, never plain text."
                  : card.b.state === "stopped" ? "Logos Storage isn't running. Start it in Basecamp, then check again."
                  : card.b.state === "unavailable" ? "Logos Storage isn't installed or isn't answering."
                  : "Checking Logos Storage…"
        }

        Text {
            visible: !!card.b.last
            Layout.fillWidth: true; wrapMode: Text.Wrap
            color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13
            text: card.b.last ? "Last backup " + card.ago(card.b.last.at) + " · " + card.size(card.b.last.bytes) + " · " + String(card.b.last.cid).slice(0, 10) + "…" : ""
        }
        // The newest backup's ID, to restore it on another device.
        RowLayout {
            visible: !!card.b.last && !!card.b.share
            Layout.fillWidth: true
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: card.b.last ? "Backup ID  " + card.b.last.cid : ""
                elide: Text.ElideMiddle
                color: card.theme.textSecondary; font.family: card.theme.mono; font.pixelSize: 11
            }
            PillButton { theme: card.theme; small: true; text: "Copy ID"; onClicked: card.copyRequested(card.b.last ? String(card.b.last.cid) : "") }
        }
        Text {
            visible: card.busy
            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
            text: card.phaseText()
            Accessible.role: Accessible.StatusBar
        }

        RowLayout {
            visible: !card.restoring
            spacing: 8
            PillButton { theme: card.theme; kind: "primary"; text: "Back up now"; enabled: card.canBackup; onClicked: card.store.backupNow() }
            PillButton { theme: card.theme; text: "Restore"; enabled: card.canBackup && !!card.b.last; onClicked: { card.fromId = false; card.restoring = true; pass.focusField() } }
            PillButton { theme: card.theme; text: "Restore from an ID"; enabled: card.canRestoreFromId; onClicked: { card.fromId = true; card.restoring = true; idField.forceActiveFocus() } }
            PillButton { theme: card.theme; small: true; kind: "ghost"; visible: !card.ready; text: "Check again"; onClicked: card.store.checkBackup() }
        }

        // Daily automatic backup
        RowLayout {
            visible: card.store.encrypted
            Layout.fillWidth: true
            spacing: 10
            Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Back up automatically once a day when something changed"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13 }
            PillButton {
                theme: card.theme; small: true
                text: card.b.auto ? "On" : "Off"
                kind: card.b.auto ? "primary" : "secondary"
                Accessible.checkable: true; Accessible.checked: !!card.b.auto
                onClicked: card.store.setBackupAuto(!card.b.auto)
            }
        }

        // Let other devices download my backups
        RowLayout {
            visible: card.store.encrypted
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Let my other devices download my backups"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13 }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap
                    visible: !!card.b.share
                    text: "New backups can be fetched from the Storage network by their ID. They stay encrypted: without your passphrase they are unreadable. Press Back up now after turning this on."
                    color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                }
            }
            PillButton {
                theme: card.theme; small: true
                text: card.b.share ? "On" : "Off"
                kind: card.b.share ? "primary" : "secondary"
                Accessible.checkable: true; Accessible.checked: !!card.b.share
                onClicked: card.store.setBackupShare(!card.b.share)
            }
        }

        // Restore form
        ColumnLayout {
            visible: card.restoring
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: card.fromId ? "This replaces everything on this device with that backup. Your current data is kept next to it as a file ending .before-restore. The other device must be online and have shared that backup."
                                  : "This replaces everything with the last backup: anything added since then is lost. Your current data is kept next to it as a file ending .before-restore."
                color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
            }
            Rectangle {
                visible: card.fromId
                Layout.fillWidth: true
                implicitHeight: 42; radius: 21
                color: card.theme.surface
                border.color: idField.activeFocus ? card.theme.text : card.theme.borderControl
                TextInput {
                    id: idField
                    objectName: "backupIdField"
                    anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16
                    verticalAlignment: TextInput.AlignVCenter
                    color: card.theme.text; font.family: card.theme.mono; font.pixelSize: 12
                    selectByMouse: true; clip: true
                    selectionColor: card.theme.selection; selectedTextColor: card.theme.text
                    Accessible.name: "Backup ID"
                    onTextChanged: card.error = ""
                    onAccepted: pass.focusField()
                    Text { anchors.verticalCenter: parent.verticalCenter; visible: !idField.text; text: "Backup ID from your other device"; color: card.theme.textSecondary; font: idField.font }
                }
            }
            PassphraseField { id: pass; Layout.fillWidth: true; theme: card.theme; label: "Backup passphrase"; placeholder: "Passphrase the backup was made with"; onAccepted: card.submit() }
            Text {
                visible: !!card.error
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: card.error
                color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
                Accessible.role: Accessible.AlertMessage
            }
            RowLayout {
                spacing: 8
                PillButton { theme: card.theme; text: "Cancel"; onClicked: card.reset() }
                PillButton { theme: card.theme; kind: "danger"; text: "Replace with backup"; onClicked: card.submit() }
            }
        }
    }
}
