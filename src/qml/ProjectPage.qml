pragma ComponentBehavior: Bound
// Project home (approved design): header, meta row, the project's memory
// (2.1), chats, and the project's instructions, model and data location.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: page
    property var store
    property var theme
    property var project: null
    readonly property var conversations: store.conversations
    property string loadedId: ""
    signal renameRequested()
    signal deleteRequested()
    // Memory (2.1)
    signal addNoteRequested()
    signal editNoteRequested(var source)
    signal importRequested()
    signal deleteSourceRequested(var source)
    signal passageRequested(var passage)
    signal mapRequested(string sourceId)
    // Remembered facts (2.3)
    signal factAddRequested()
    signal factEditRequested(var fact)
    // Agents (3.1)
    signal copyRequested(string text, string message)

    color: theme.surface

    // Reset the editor only when another project opens, not on every update.
    // (Its chats are loaded by the Store when it opens.)
    onProjectChanged: {
        if (!project) { loadedId = ""; return }
        if (project.id !== loadedId) {
            loadedId = project.id
            instructionsEdit.text = project.instructions || ""
        }
    }

    function formatDate(ms) { return ms ? Qt.formatDate(new Date(ms), "d MMM yyyy") : "" }
    readonly property bool instructionsDirty: !!project && instructionsEdit.text !== (project.instructions || "")

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── Header ───────────────────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28; Layout.topMargin: 20; Layout.bottomMargin: 12
            spacing: 12
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Text { text: "Project"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                Text {
                    Layout.fillWidth: true
                    text: page.project ? page.project.name : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: page.theme.text; font.family: page.theme.font; font.pixelSize: 26; font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
            }
            Rectangle {
                implicitHeight: 36; implicitWidth: privRow.implicitWidth + 28; radius: 18
                color: "transparent"; border.color: page.theme.borderControl
                Row { id: privRow; anchors.centerIn: parent; spacing: 6
                    Text { text: page.store.connectable ? "🔌" : "🔒"; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: page.store.connectable ? "Connectable" : "Private"; color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter } }
            }
            PillButton { theme: page.theme; small: true; text: "Rename"; onClicked: page.renameRequested() }
            PillButton { theme: page.theme; kind: "primary"; icon: "plus"; text: "New chat"; enabled: page.store.ready; onClicked: page.store.newChat() }
        }

        // ── Meta row ─────────────────────────────────────────────────────────
        Row {
            Layout.leftMargin: 28; Layout.bottomMargin: 14
            spacing: 16
            Text { textFormat: Text.StyledText; text: "<b>" + page.conversations.length + "</b> chat" + (page.conversations.length === 1 ? "" : "s"); color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
            Text { textFormat: Text.StyledText; text: "<b>" + page.store.sources.length + "</b> in memory"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
            Text { textFormat: Text.StyledText; text: "<b>" + page.store.factCount + "</b> remembered" + (page.store.candidateCount ? " · <b>" + page.store.candidateCount + "</b> to review" : ""); color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
            Text { textFormat: Text.StyledText; text: "Stored on <b>this device</b>"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
            Text { textFormat: Text.StyledText; text: "Created <b>" + page.formatDate(page.project ? page.project.createdAt : 0) + "</b>"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: page.theme.divider }

        // ── Body ─────────────────────────────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: page.theme.surfaceMuted

            Flickable {
                id: flick
                anchors.fill: parent
                contentHeight: body.implicitHeight + 48
                clip: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                GridLayout {
                    id: body
                    x: 28; y: 20
                    width: flick.width - 56
                    columns: width > 760 ? 2 : 1
                    columnSpacing: 20
                    rowSpacing: 20

                    // Memory (2.1): across the top
                    MemoryCard {
                        Layout.fillWidth: true
                        Layout.columnSpan: body.columns
                        store: page.store
                        theme: page.theme
                        onAddNoteRequested: page.addNoteRequested()
                        onEditNoteRequested: function (source) { page.editNoteRequested(source) }
                        onImportRequested: page.importRequested()
                        onDeleteRequested: function (source) { page.deleteSourceRequested(source) }
                        onPassageRequested: function (passage) { page.passageRequested(passage) }
                        onMapRequested: function (sourceId) { page.mapRequested(sourceId) }
                    }

                    // Remembered facts (2.3): across the top, under memory
                    FactsCard {
                        Layout.fillWidth: true
                        Layout.columnSpan: body.columns
                        store: page.store
                        theme: page.theme
                        onAddRequested: page.factAddRequested()
                        onEditRequested: function (fact) { page.factEditRequested(fact) }
                    }

                    // Agents (3.1) and their activity (3.2)
                    AgentsCard {
                        Layout.fillWidth: true
                        Layout.columnSpan: body.columns
                        store: page.store
                        theme: page.theme
                        onCopyRequested: function (text, message) { page.copyRequested(text, message) }
                    }

                    // Chats
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 3
                        spacing: 10
                        Text { text: "Chats"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 15; font.weight: Font.DemiBold }
                        Repeater {
                            model: page.conversations
                            delegate: Rectangle {
                                id: chat
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: chatCol.implicitHeight + 32
                                radius: page.theme.radiusCard
                                color: chatMouse.containsMouse ? page.theme.surfaceMuted : page.theme.surface
                                border.color: page.theme.border
                                Accessible.role: Accessible.Button
                                Accessible.name: chat.modelData.title || "New chat"
                                Accessible.onPressAction: page.store.openChat(chat.modelData.id)
                                MouseArea { id: chatMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: page.store.openChat(chat.modelData.id) }
                                ColumnLayout {
                                    id: chatCol
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                                    anchors.margins: 16; anchors.leftMargin: 18; anchors.rightMargin: 18
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text { Layout.fillWidth: true; text: chat.modelData.title || "New chat"; textFormat: Text.PlainText; elide: Text.ElideRight; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.DemiBold }
                                        Text { text: page.formatDate(chat.modelData.updatedAt); color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                                    }
                                    Text { Layout.fillWidth: true; visible: !!chat.modelData.preview; text: chat.modelData.preview; textFormat: Text.PlainText; elide: Text.ElideRight; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
                                }
                            }
                        }
                        // Empty state
                        Rectangle {
                            visible: page.conversations.length === 0
                            Layout.fillWidth: true
                            implicitHeight: 150
                            radius: page.theme.radiusCard
                            color: page.theme.surface
                            border.color: page.theme.border
                            ColumnLayout {
                                anchors.centerIn: parent
                                spacing: 6
                                Text { Layout.alignment: Qt.AlignHCenter; text: "No chats yet"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 15; font.weight: Font.DemiBold }
                                Text { Layout.alignment: Qt.AlignHCenter; text: "Press New chat to ask your first question."; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
                            }
                        }
                    }

                    // Settings column
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 2
                        Layout.maximumWidth: body.columns === 2 ? 360 : 100000
                        spacing: 12

                        // Instructions
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: insCol.implicitHeight + 32
                            radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                            ColumnLayout {
                                id: insCol
                                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                                spacing: 8
                                Text { text: "Project instructions"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.DemiBold }
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: 120
                                    radius: 12
                                    color: page.theme.surfaceMuted
                                    border.color: instructionsEdit.activeFocus ? page.theme.text : page.theme.borderControl
                                    Flickable {
                                        id: insFlick
                                        anchors.fill: parent; anchors.margins: 10
                                        contentHeight: instructionsEdit.implicitHeight
                                        clip: true
                                        TextEdit {
                                            id: instructionsEdit
                                            width: insFlick.width
                                            wrapMode: TextEdit.Wrap
                                            selectByMouse: true
                                            selectionColor: page.theme.selection
                                            selectedTextColor: page.theme.text
                                            color: page.theme.text; font.family: page.theme.font; font.pixelSize: 13
                                            Accessible.name: "Project instructions"
                                            Text {
                                                visible: !instructionsEdit.text && !instructionsEdit.activeFocus
                                                width: parent.width; wrapMode: Text.Wrap
                                                text: "For example: Answer in short, plain English."
                                                color: page.theme.textSecondary; font: instructionsEdit.font
                                            }
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { Layout.fillWidth: true; text: "Sent with every chat in this project."; wrapMode: Text.Wrap; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                                    PillButton { visible: page.instructionsDirty; theme: page.theme; small: true; kind: "ghost"; text: "Discard"; onClicked: instructionsEdit.text = page.project.instructions || "" }
                                    PillButton { visible: page.instructionsDirty; theme: page.theme; small: true; kind: "primary"; text: "Save"; onClicked: page.store.setInstructions(page.project.id, instructionsEdit.text) }
                                }
                            }
                        }

                        // Model
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: modelCol.implicitHeight + 32
                            radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                            ColumnLayout {
                                id: modelCol
                                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                                spacing: 8
                                Text { text: "Model"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.DemiBold }
                                ModelPicker {
                                    Layout.fillWidth: true
                                    theme: page.theme
                                    models: page.store.models
                                    enabled: page.store.gatewayReady
                                    current: page.project && page.project.defaultModel ? page.project.defaultModel : ""
                                    onChosen: function (modelId) { page.store.setModel(page.project.id, modelId) }
                                }
                                Text {
                                    Layout.fillWidth: true; wrapMode: Text.Wrap
                                    text: page.store.gatewayReady
                                          ? "Local models only. Nothing leaves this device."
                                          : page.store.gateway === "checking" ? "Checking AI Gateway…" : "Set up AI Gateway to choose a model."
                                    color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                                }
                            }
                        }

                        // Data + delete
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: dataCol.implicitHeight + 32
                            radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                            ColumnLayout {
                                id: dataCol
                                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                                spacing: 6
                                Text { text: "Where this project lives"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.DemiBold }
                                Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: page.store.connectable ? "On this device only. Agents you connected under Agents can read it; nothing else outside LocoBrain can." : "On this device only. No agent or app outside LocoBrain can read it."; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
                                PillButton { Layout.topMargin: 6; theme: page.theme; small: true; kind: "danger"; text: "Delete project"; onClicked: page.deleteRequested() }
                            }
                        }
                    }
                }
            }
        }
    }
}
