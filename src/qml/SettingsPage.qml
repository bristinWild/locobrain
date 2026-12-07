pragma ComponentBehavior: Bound
// Settings (approved design): AI Gateway, meaning search (2.2), appearance,
// your data, version.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: page
    property var store
    property var theme
    signal copyRequested(string text)
    color: theme.surface

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Text {
            Layout.leftMargin: 28; Layout.topMargin: 20; Layout.bottomMargin: 14
            text: "Settings"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 26; font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: page.theme.divider }
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true
            color: page.theme.surfaceMuted
            Flickable {
                id: flick
                anchors.fill: parent
                contentHeight: col.implicitHeight + 40
                clip: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                ColumnLayout {
                    id: col
                    x: 28; y: 20
                    width: Math.min(760, flick.width - 56)
                    spacing: 12

                    // AI Gateway
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: gwCol.implicitHeight + 36
                        radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                        ColumnLayout {
                            id: gwCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
                            spacing: 14
                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 2
                                    Text { text: "AI Gateway"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
                                    Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Where LocoBrain sends chat requests. Providers are managed in AI Gateway. LocoBrain only uses local models."; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
                                }
                                PillButton { theme: page.theme; small: true; text: "Open setup"; visible: !page.store.gatewayReady && page.store.gateway !== "checking"; onClicked: page.store.openSetup() }
                                PillButton { theme: page.theme; small: true; text: "Check again"; onClicked: page.store.checkGateway(true) }
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 3; columnSpacing: 10
                                Repeater {
                                    model: [
                                        { label: "Status", value: ({ ready: "Ready", missing: "Not running", noModels: "No model yet", noLocal: "No local model", checking: "Checking…" })[page.store.gateway] || "Checking…", dot: true },
                                        { label: "Provider", value: page.store.models.length ? (page.store.models[0].connectorName || "Local") + " · local" : "None", dot: false },
                                        { label: "Local models", value: String(page.store.models.length), dot: false }
                                    ]
                                    delegate: Rectangle {
                                        id: tile
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: 62
                                        radius: 14; color: page.theme.surfaceMuted; border.color: page.theme.divider
                                        ColumnLayout {
                                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                                            Text { text: tile.modelData.label; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                                            Row {
                                                spacing: 6
                                                Rectangle { visible: tile.modelData.dot; width: 8; height: 8; radius: 4; anchors.verticalCenter: parent.verticalCenter
                                                            color: page.store.gatewayReady ? page.theme.accent : page.theme.warn }
                                                Text { text: tile.modelData.value; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.Medium }
                                            }
                                        }
                                    }
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: page.store.gateway !== "checking" && page.store.models.length === 0
                                wrapMode: Text.Wrap
                                text: page.store.chatBlocker + " LocoBrain checks again every few seconds."
                                color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: page.store.gatewayDiag !== "" && page.store.models.length === 0
                                wrapMode: Text.WrapAnywhere
                                text: "AI Gateway answered: " + page.store.gatewayDiag
                                textFormat: Text.PlainText
                                color: page.theme.textSecondary; font.family: page.theme.mono; font.pixelSize: 11
                            }
                            // LocoBrain's default model (a project's own model wins).
                            RowLayout {
                                Layout.fillWidth: true
                                visible: page.store.gatewayReady
                                spacing: 12
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 2
                                    Text { text: "Default model"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.Medium }
                                    Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Used by projects that don't pick their own."; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                                }
                                ModelPicker {
                                    Layout.preferredWidth: 260
                                    theme: page.theme
                                    models: page.store.models
                                    current: page.store.defaultModel
                                    defaultLabel: "AI Gateway's choice"
                                    onChosen: function (modelId) { page.store.chooseDefaultModel(modelId) }
                                }
                            }
                        }
                    }

                    // Meaning search (2.2)
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: msCol.implicitHeight + 36
                        radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                        ColumnLayout {
                            id: msCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
                            spacing: 14
                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 2
                                    Text { text: "Meaning search"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
                                    Text {
                                        Layout.fillWidth: true; wrapMode: Text.Wrap
                                        text: "Finds passages by what they mean, not only by their words. Uses an embedding model in Ollama on this computer: LocoBrain asks it directly (AI Gateway has no embeddings yet), and passages never leave this device."
                                        color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13
                                    }
                                }
                                PillButton { theme: page.theme; small: true; text: "Check again"; onClicked: page.store.checkEmbeddings() }
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 3; columnSpacing: 10
                                Repeater {
                                    model: [
                                        { label: "Status", dot: true,
                                          value: ({ ready: "On", indexing: "Preparing…", offline: "Ollama not reachable", noModel: "No embedding model",
                                                    error: "Paused", checking: "Checking…" })[page.store.meaningState] || "Checking…" },
                                        { label: "Model", dot: false, value: page.store.meaningModel || "None" },
                                        { label: "Passages ready", dot: false,
                                          value: page.store.embed.total ? page.store.count(page.store.embed.done) + " of " + page.store.count(page.store.embed.total) : "—" }
                                    ]
                                    delegate: Rectangle {
                                        id: mtile
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: 62
                                        radius: 14; color: page.theme.surfaceMuted; border.color: page.theme.divider
                                        ColumnLayout {
                                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                                            Text { text: mtile.modelData.label; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                                            Row {
                                                spacing: 6
                                                Rectangle { visible: mtile.modelData.dot; width: 8; height: 8; radius: 4; anchors.verticalCenter: parent.verticalCenter
                                                            color: page.store.meaningOn ? page.theme.accent : page.theme.warn }
                                                Text { text: mtile.modelData.value; textFormat: Text.PlainText; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.Medium }
                                            }
                                        }
                                    }
                                }
                            }
                            // What to do when it's off.
                            Text {
                                Layout.fillWidth: true
                                visible: page.store.meaningState === "noModel" || page.store.meaningState === "offline"
                                wrapMode: Text.Wrap
                                text: page.store.meaningState === "offline"
                                      ? "LocoBrain looks for Ollama at " + (page.store.embed.address || "127.0.0.1:11434") + ". Start Ollama, then press Check again. Until then, search uses keywords."
                                      : "Install an embedding model in a terminal (about 270 MB), then press Check again. Until then, search uses keywords."
                                color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: page.store.meaningState === "noModel"
                                spacing: 8
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: 40; radius: 20
                                    color: page.theme.codeBg; border.color: page.theme.divider
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter; x: 16
                                        text: "ollama pull nomic-embed-text"
                                        color: page.theme.textBody; font.family: page.theme.mono; font.pixelSize: 12
                                    }
                                }
                                PillButton { theme: page.theme; small: true; text: "Copy"; onClicked: page.copyRequested("ollama pull nomic-embed-text") }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: page.store.meaningState === "indexing"
                                wrapMode: Text.Wrap
                                text: "New passages are prepared in the background. Chats already use the ones that are ready."
                                color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: (page.store.meaningState === "error" || page.store.meaningState === "offline") && !!page.store.embed.error
                                wrapMode: Text.WrapAnywhere
                                text: "Ollama: " + page.store.embed.error
                                textFormat: Text.PlainText
                                color: page.theme.textSecondary; font.family: page.theme.mono; font.pixelSize: 11
                            }
                        }
                    }

                    // Appearance
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: lookCol.implicitHeight + 36
                        radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                        ColumnLayout {
                            id: lookCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
                            spacing: 12
                            Text { text: "Appearance"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
                            Row {
                                spacing: 8
                                Repeater {
                                    model: [{ key: "light", label: "Light" }, { key: "dark", label: "Dark" }, { key: "system", label: "Match system" }]
                                    delegate: PillButton {
                                        required property var modelData
                                        theme: page.theme
                                        small: true
                                        kind: page.store.themeMode === modelData.key ? "primary" : "secondary"
                                        text: modelData.label
                                        Accessible.checkable: true
                                        Accessible.checked: page.store.themeMode === modelData.key
                                        onClicked: page.store.chooseTheme(modelData.key)
                                    }
                                }
                            }
                        }
                    }

                    SecurityCard {
                        Layout.fillWidth: true
                        store: page.store; theme: page.theme
                    }

                    BackupCard {
                        Layout.fillWidth: true
                        store: page.store; theme: page.theme
                        onCopyRequested: function (text) { page.copyRequested(text) }
                    }

                    // Your data
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: dataCol.implicitHeight + 36
                        radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                        ColumnLayout {
                            id: dataCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
                            spacing: 10
                            Text { text: "Your data"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Projects and chats are saved on this device only. LocoBrain sends nothing to the internet."; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 40; radius: 20
                                color: page.theme.surfaceMuted; border.color: page.theme.divider
                                TextInput {
                                    anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16
                                    verticalAlignment: TextInput.AlignVCenter
                                    readOnly: true; selectByMouse: true; clip: true
                                    text: page.store.dataPath || "…"
                                    color: page.theme.textBody; font.family: page.theme.mono; font.pixelSize: 12
                                    Accessible.name: "Data location"
                                }
                            }
                            Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "To use LocoBrain on another device, share your backups above and restore one there by its ID. Live sync arrives in a later version."; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                        }
                    }

                    Text { text: "LocoBrain " + (page.store.appVersion || "") + " · Phase 2"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                }
            }
        }
    }
}
