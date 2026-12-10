pragma ComponentBehavior: Bound
// Agents (3.1) and their activity (3.2), on the project page: whether outside
// agents may use this project, who is connected, and what they did.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card
    property var store
    property var theme
    signal copyRequested(string text, string message)

    readonly property bool connectable: store.connectable
    // "" | "confirm" (before making it Connectable) | "form" (a new connection)
    property string mode: ""
    property string error: ""
    property bool busy: false
    property string access: "read"
    property int days: 30
    property var created: null            // the token and commands, shown once
    property bool showAllActivity: false

    implicitHeight: col.implicitHeight + 32
    radius: theme.radiusCard
    color: theme.surface
    border.color: theme.border

    // The token panel belongs to the project it was made in: drop it when another project opens.
    Connections {
        target: card.store
        function onSelectedProjectIdChanged() { card.created = null; card.resetForm() }
    }

    function resetForm() { mode = ""; error = ""; busy = false; access = "read"; days = 30; nameField.text = "" }
    function when(ms) { return ms ? Qt.formatDateTime(new Date(ms), "d MMM, HH:mm") : "" }
    // 0.4.0 read grants: other Connectable projects a connection could also read.
    function grantCandidates(c) {
        var out = []
        var have = {}
        for (var i = 0; i < (c.grants || []).length; i++) have[c.grants[i].projectId] = true
        for (var j = 0; j < store.projects.length; j++) {
            var p = store.projects[j]
            if (p.id === store.selectedProjectId || have[p.id] || p.privacyMode !== "connectable") continue
            out.push(p)
        }
        return out
    }
    function untilText(ms) { return ms ? "until " + Qt.formatDateTime(new Date(ms), "d MMM") : "no expiry" }
    function accessText(a) { return a === "read_write" ? "Read and write" : "Read only" }
    function connectionNote(c) {
        if (c.revokedAt) return "Revoked " + when(c.revokedAt)
        if (c.expiresAt && c.expiresAt <= Date.now()) return "Expired " + when(c.expiresAt)
        var t = c.expiresAt ? "Until " + when(c.expiresAt) : "Never expires"
        return t + (c.lastUsedAt ? " · last used " + when(c.lastUsedAt) : " · not used yet")
    }
    function actionText(e) {
        return e.action === "connect" ? "connected"
             : e.action === "recall" ? "searched"
             : e.action === "read_passage" ? "read a passage"
             : e.action === "get_project_context" ? "read the project overview"
             : e.action === "list_memories" ? "listed the facts"
             : e.action === "remember" ? "suggested a fact"
             : e.action === "owner:create_project" ? "created this project"
             : e.action === "owner:set_project_access" ? "set access to " + e.detail
             : e.action === "owner:create_connection" ? "connected an agent"
             : e.action === "owner:revoke_connection" ? "revoked a connection"
             : e.action === "owner:grant_read" || e.action === "grant_read" ? "let an agent from another project read this one"
             : e.action === "owner:revoke_grant" ? "stopped an agent from another project reading this one" : e.action
    }
    function create() {
        if (busy) return
        var name = nameField.text.trim()
        if (!name) { error = "Give the agent a name, for example Claude Code."; return }
        error = ""; busy = true
        store.createConnection(name, access, days, function (ok, res) {
            card.busy = false
            if (!ok) { card.error = res; return }
            card.created = res
            card.resetForm()
        })
    }

    ColumnLayout {
        id: col
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: 16; anchors.leftMargin: 18; anchors.rightMargin: 18
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                RowLayout {
                    spacing: 8
                    Text { text: "Agents"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 15; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                    StatusPill { theme: card.theme; small: true; tone: card.connectable ? "open" : "private"; text: card.connectable ? "Connectable" : "Private" }
                }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: card.connectable
                          ? "Agents with a connection below can search this project and, if you allow it, suggest facts. Everything they do is listed under Activity."
                          : "Only LocoBrain's own chat can use this project. Outside agents (Claude Code and others) are blocked."
                    color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                }
            }
            PillButton {
                visible: !card.connectable && card.mode === ""
                theme: card.theme; small: true; text: "Allow agents…"
                onClicked: card.mode = "confirm"
            }
            PillButton {
                visible: card.connectable
                theme: card.theme; small: true; text: "Make private"
                onClicked: card.store.setPrivacy("private")
            }
        }

        // Before making it Connectable
        ColumnLayout {
            visible: card.mode === "confirm"
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "An agent you connect reads this project's notes and facts. If it uses an online model (Claude Code does), what it reads is sent to that model's provider. LocoBrain can't control that. Nothing leaves this computer unless you connect an agent."
                color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
            }
            RowLayout {
                spacing: 8
                PillButton { theme: card.theme; text: "Cancel"; onClicked: card.mode = "" }
                PillButton { theme: card.theme; kind: "primary"; text: "Make Connectable"; onClicked: { card.mode = ""; card.store.setPrivacy("connectable") } }
            }
        }

        // ── Connectable ──────────────────────────────────────────────────────
        ColumnLayout {
            visible: card.connectable
            Layout.fillWidth: true
            spacing: 12

            Text {
                visible: card.store.agents.helperFound === false
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "LocoBrain couldn't write its small helper script" + (card.store.agents.helper ? " (" + card.store.agents.helper + ")" : "") + ". Agents can't connect until it can. Check that LocoBrain's data folder is writable."
                color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
            }

            // The token, shown once
            Rectangle {
                visible: card.created !== null
                Layout.fillWidth: true
                implicitHeight: tokenCol.implicitHeight + 24
                radius: 12
                color: card.theme.accentSoft
                ColumnLayout {
                    id: tokenCol
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12
                    spacing: 8
                    Text { text: "Connect it"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.DemiBold }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.Wrap
                        text: "Copy this command and run it in a terminal to add the project to Claude Code. The copy holds the connection's token, which you can copy only until you close this panel. Anyone who has it can use this connection until you revoke it."
                        color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                    }
                    TextEdit {
                        Layout.fillWidth: true
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                        text: card.created ? (card.created.commands.shown || card.created.commands.claude) : ""
                        color: card.theme.text; font.family: card.theme.mono; font.pixelSize: 11
                        selectionColor: card.theme.selection; selectedTextColor: card.theme.text
                        Accessible.name: "Command to connect Claude Code"
                    }
                    RowLayout {
                        spacing: 8
                        PillButton { theme: card.theme; small: true; kind: "primary"; text: "Copy command"
                            onClicked: card.copyRequested(card.created.commands.claude, "Command copied") }
                        PillButton { theme: card.theme; small: true; text: "Copy settings for other agents"
                            onClicked: card.copyRequested(card.created.commands.config, "Settings copied") }
                        Item { Layout.fillWidth: true }
                        PillButton { theme: card.theme; small: true; kind: "ghost"; text: "Done"; onClicked: card.created = null }
                    }
                }
            }

            // Connections
            Text {
                visible: card.store.connections.length > 0
                text: "Connections"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.Medium
            }
            Repeater {
                model: card.store.connections
                delegate: Rectangle {
                    id: conn
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: connRow.implicitHeight + 18
                    radius: 12
                    color: card.theme.surface
                    border.color: card.theme.border
                    opacity: conn.modelData.active ? 1 : 0.6
                    RowLayout {
                        id: connRow
                        anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12; anchors.rightMargin: 10
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: 8
                                Text { text: conn.modelData.label; textFormat: Text.PlainText; elide: Text.ElideRight; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.Medium }
                                Text { text: card.accessText(conn.modelData.access); color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11 }
                            }
                            Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: card.connectionNote(conn.modelData); color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11 }
                        }
                        PillButton { visible: conn.modelData.active; theme: card.theme; tiny: true; text: "Revoke"; onClicked: card.store.revokeConnection(conn.modelData.id) }
                        PillButton { visible: !conn.modelData.active; theme: card.theme; tiny: true; kind: "ghost"; text: "Remove"; onClicked: card.store.removeConnection(conn.modelData.id) }
                    }
                }
            }
            // 0.4.0: what each connection may also read (writes stay in this project)
            Repeater {
                model: card.store.connections
                delegate: ColumnLayout {
                    id: grantBox
                    required property var modelData
                    property bool picking: false
                    visible: modelData.active && ((modelData.grants || []).length > 0 || card.grantCandidates(modelData).length > 0)
                    Layout.fillWidth: true
                    spacing: 4
                    Text {
                        text: grantBox.modelData.label + " may also read"
                        visible: (grantBox.modelData.grants || []).length > 0
                        color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11
                    }
                    Repeater {
                        model: grantBox.modelData.grants || []
                        delegate: RowLayout {
                            required property var modelData
                            spacing: 8
                            opacity: modelData.active ? 1 : 0.6
                            Text { text: modelData.projectName + " · read only · " + card.untilText(modelData.expiresAt) + (modelData.active ? "" : " · not active"); color: card.theme.text; font.family: card.theme.font; font.pixelSize: 12 }
                            PillButton { theme: card.theme; tiny: true; kind: "ghost"; text: "Stop"; onClicked: card.store.revokeGrant(grantBox.modelData.id, modelData.projectId) }
                        }
                    }
                    PillButton {
                        visible: !grantBox.picking && card.grantCandidates(grantBox.modelData).length > 0
                        theme: card.theme; tiny: true; icon: "plus"; text: "Let " + grantBox.modelData.label + " read another project"
                        onClicked: grantBox.picking = true
                    }
                    Flow {
                        visible: grantBox.picking
                        Layout.fillWidth: true
                        spacing: 6
                        Text { text: "Read for 30 days:"; color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12 }
                        Repeater {
                            model: grantBox.picking ? card.grantCandidates(grantBox.modelData) : []
                            delegate: PillButton {
                                required property var modelData
                                theme: card.theme; tiny: true; text: modelData.name
                                onClicked: { card.store.grantRead(grantBox.modelData.id, modelData.id, 30); grantBox.picking = false }
                            }
                        }
                        PillButton { theme: card.theme; tiny: true; kind: "ghost"; text: "Cancel"; onClicked: grantBox.picking = false }
                    }
                }
            }

            // 0.4.0: agents from other projects that may read this one
            Text {
                visible: card.store.readers.length > 0
                text: "Read by agents of other projects"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.Medium
            }
            Repeater {
                model: card.store.readers
                delegate: RowLayout {
                    required property var modelData
                    spacing: 8
                    opacity: modelData.active ? 1 : 0.6
                    Text { text: modelData.label + " (from " + modelData.fromProject + ") · read only · " + card.untilText(modelData.expiresAt); color: card.theme.text; font.family: card.theme.font; font.pixelSize: 12 }
                    PillButton { theme: card.theme; tiny: true; kind: "ghost"; text: "Stop"; onClicked: card.store.revokeGrant(modelData.connectionId, modelData.projectId) }
                }
            }

            PillButton {
                visible: card.mode !== "form"
                theme: card.theme; small: true; icon: "plus"; text: "Connect an agent"
                onClicked: { card.created = null; card.mode = "form"; nameField.forceActiveFocus() }
            }

            // New connection
            ColumnLayout {
                visible: card.mode === "form"
                Layout.fillWidth: true
                spacing: 8
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 42; radius: 21
                    color: card.theme.surface
                    border.color: nameField.activeFocus ? card.theme.text : card.theme.borderControl
                    TextInput {
                        id: nameField
                        anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16
                        verticalAlignment: TextInput.AlignVCenter
                        maximumLength: 60
                        color: card.theme.text; font.family: card.theme.font; font.pixelSize: 14
                        selectByMouse: true; selectionColor: card.theme.selection; selectedTextColor: card.theme.text
                        clip: true
                        Accessible.name: "Agent name"
                        Accessible.role: Accessible.EditableText
                        onAccepted: card.create()
                        Text { anchors.verticalCenter: parent.verticalCenter; visible: !nameField.text; text: "Agent name, for example Claude Code"; color: card.theme.textSecondary; font: nameField.font }
                    }
                }
                RowLayout {
                    spacing: 6
                    Text { text: "Can"; color: card.theme.textSoft; font.family: card.theme.font; font.pixelSize: 12; Layout.rightMargin: 4 }
                    Repeater {
                        model: [{ key: "read", label: "Read only" }, { key: "read_write", label: "Read and suggest facts" }]
                        delegate: PillButton {
                            required property var modelData
                            theme: card.theme; tiny: true
                            kind: card.access === modelData.key ? "primary" : "secondary"
                            text: modelData.label
                            Accessible.checkable: true; Accessible.checked: card.access === modelData.key
                            onClicked: card.access = modelData.key
                        }
                    }
                }
                RowLayout {
                    spacing: 6
                    Text { text: "Lasts"; color: card.theme.textSoft; font.family: card.theme.font; font.pixelSize: 12; Layout.rightMargin: 4 }
                    Repeater {
                        model: [{ d: 1, label: "1 day" }, { d: 7, label: "7 days" }, { d: 30, label: "30 days" }, { d: 90, label: "90 days" }, { d: 0, label: "Never expires" }]
                        delegate: PillButton {
                            required property var modelData
                            theme: card.theme; tiny: true
                            kind: card.days === modelData.d ? "primary" : "secondary"
                            text: modelData.label
                            Accessible.checkable: true; Accessible.checked: card.days === modelData.d
                            onClicked: card.days = modelData.d
                        }
                    }
                }
                Text {
                    visible: card.access === "read_write"
                    Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: "Suggested facts wait in Remembered for you to accept. An agent can't change or delete anything else."
                    color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                }
                Text {
                    visible: !!card.error
                    Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: card.error
                    color: card.theme.danger; font.family: card.theme.font; font.pixelSize: 12
                    Accessible.role: Accessible.AlertMessage
                }
                RowLayout {
                    spacing: 8
                    PillButton { theme: card.theme; text: "Cancel"; enabled: !card.busy; onClicked: card.resetForm() }
                    PillButton { theme: card.theme; kind: "primary"; text: "Create connection"; enabled: !card.busy; onClicked: card.create() }
                }
            }

            // Activity (3.2)
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text { text: "Activity"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.Medium }
                Item { Layout.fillWidth: true }
                PillButton { visible: card.store.accessLog.length > 0; theme: card.theme; tiny: true; kind: "ghost"; text: "Clear"; onClicked: card.store.clearAccessLog() }
            }
            Text {
                visible: card.store.accessLog.length === 0
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "Nothing yet. Every time an agent connects, searches, reads or suggests something, it shows up here."
                color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
            }
            Repeater {
                model: card.showAllActivity ? card.store.accessLog : card.store.accessLog.slice(0, 6)
                delegate: RowLayout {
                    id: entry
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle {
                        Layout.alignment: Qt.AlignTop; Layout.topMargin: 5
                        width: 8; height: 8; radius: 4
                        color: entry.modelData.outcome === "ok" ? card.theme.accent : card.theme.danger
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: entry.modelData.label + " " + card.actionText(entry.modelData)
                                  + (entry.modelData.outcome === "denied" ? " (turned down)" : entry.modelData.outcome === "error" ? " (failed)" : "")
                            color: card.theme.text; font.family: card.theme.font; font.pixelSize: 12
                        }
                        Text {
                            visible: !!entry.modelData.detail
                            Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
                            text: "“" + entry.modelData.detail + "”"
                            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11
                        }
                    }
                    Text { Layout.alignment: Qt.AlignTop; text: card.when(entry.modelData.at); color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11 }
                }
            }
            PillButton {
                visible: card.store.accessLog.length > 6
                theme: card.theme; tiny: true; kind: "ghost"
                text: card.showAllActivity ? "Show less" : "Show all " + card.store.accessLog.length
                onClicked: card.showAllActivity = !card.showAllActivity
            }
        }
    }
}
