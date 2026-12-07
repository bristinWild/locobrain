pragma ComponentBehavior: Bound
// Setup (approved design, Setup board): what LocoBrain needs before it can
// chat, as three steps that tick themselves off as AI Gateway changes. The
// Store re-checks AI Gateway every few seconds, so nothing here needs a click
// to notice progress; Check again is there for impatience.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: page
    property var store
    property var theme
    signal copyRequested(string text)

    color: theme.sidebar

    readonly property string gw: store.gateway
    readonly property bool step1Done: gw !== "missing" && gw !== "checking"
    readonly property bool step2Done: store.gatewayReady
    readonly property string pullCommand: "ollama pull qwen2.5:0.5b"
    property bool showModelHelp: false

    // One step: a numbered card that is done (green tick), current (black
    // outline, "Needs attention") or later (dashed, muted).
    component Step: Rectangle {
        id: step
        property int number: 1
        property string title: ""
        property string body: ""
        property string state_: "later"     // done | current | later
        default property alias extra: extraCol.data
        Layout.fillWidth: true
        implicitHeight: stepRow.implicitHeight + 36
        radius: page.theme.radiusCard
        color: state_ === "later" ? page.theme.codeBg : page.theme.surface
        border.width: state_ === "current" ? 1.5 : 1
        border.color: state_ === "current" ? page.theme.text : state_ === "later" ? page.theme.laterBorder : page.theme.border

        RowLayout {
            id: stepRow
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 18
            spacing: 14
            Rectangle {
                Layout.alignment: Qt.AlignTop
                width: 30; height: 30; radius: 15
                color: step.state_ === "done" ? page.theme.accent : step.state_ === "current" ? page.theme.text : "transparent"
                border.width: step.state_ === "later" ? 1 : 0
                border.color: page.theme.laterRing
                Glyph { anchors.centerIn: parent; visible: step.state_ === "done"; name: "check"; size: 14; stroke: 2; color: page.theme.accentText }
                Text {
                    anchors.centerIn: parent
                    visible: step.state_ !== "done"
                    text: String(step.number)
                    color: step.state_ === "later" ? page.theme.textSecondary : step.state_ === "done" ? page.theme.accentText : page.theme.primaryText
                    font.family: page.theme.font; font.pixelSize: 13; font.weight: Font.DemiBold
                }
            }
            ColumnLayout {
                id: extraCol
                Layout.fillWidth: true
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            text: step.title
                            color: step.state_ === "later" ? page.theme.textSoft : page.theme.text
                            font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.DemiBold
                        }
                        Rectangle {
                            visible: step.state_ === "current"
                            width: badge.implicitWidth + 20; height: badge.implicitHeight + 4; radius: height / 2
                            color: page.theme.warnSoft
                            Text { id: badge; anchors.centerIn: parent; text: "Needs attention"; color: page.theme.warn; font.family: page.theme.font; font.pixelSize: 12 }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: step.body !== ""
                        text: step.body
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: step.state_ === "later" ? page.theme.textSecondary : page.theme.textMuted
                        font.family: page.theme.font; font.pixelSize: 13
                    }
                }
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight + 96
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: col
            width: Math.min(640, parent.width - 40)
            x: (parent.width - width) / 2
            y: 48
            spacing: 20

            // ── Heading ───────────────────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 12
                LogoMark { Layout.alignment: Qt.AlignHCenter; theme: page.theme; size: 52 }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: page.step2Done ? "LocoBrain is ready" : "Set up LocoBrain"
                    color: page.theme.text; font.family: page.theme.font; font.pixelSize: 28; font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 480
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: page.step2Done
                          ? "AI Gateway is connected to a model on this device. Pick a default and start chatting."
                          : "LocoBrain runs AI on your own machine through AI Gateway. Finish these steps once, then start chatting."
                    color: page.theme.textMuted; font.family: page.theme.font; font.pixelSize: 14
                }
            }

            // ── 1. AI Gateway ─────────────────────────────────────────────
            Step {
                number: 1
                title: page.gw === "checking" ? "Looking for AI Gateway…" : page.step1Done ? "AI Gateway is running" : "Start AI Gateway"
                state_: page.step1Done ? "done" : page.gw === "checking" ? "later" : "current"
                body: page.step1Done ? "Done. LocoBrain can reach AI Gateway."
                    : page.gw === "checking" ? ""
                    : "Click AI Gateway in Basecamp's sidebar to start it; LocoBrain connects by itself a few seconds later. Don't have it? Install AI Gateway from Discover Applications."
            }

            // ── 2. A local model ──────────────────────────────────────────
            Step {
                number: 2
                title: "Connect a model on this device"
                state_: page.step2Done ? "done" : page.step1Done ? "current" : "later"
                body: page.step2Done
                      ? "Done. " + page.store.models.length + " local model" + (page.store.models.length === 1 ? "" : "s") + " through " + (page.store.models.length ? page.store.models[0].connectorName || "AI Gateway" : "AI Gateway") + "."
                      : page.gw === "noModels" && page.store.connectorCount > 0
                        ? "AI Gateway has a provider set up but sees no model. Make sure the Ollama app is running and has a model (the command below), then wait a few seconds."
                      : page.gw === "noLocal"
                        ? "AI Gateway only has remote providers, and LocoBrain only uses models on this device. Install Ollama, download a model, then in AI Gateway → Connectors add Ollama and press Add and test."
                        : "AI Gateway has no provider yet. Install Ollama (ollama.com), download a model, then in AI Gateway → Connectors add Ollama and press Add and test."

                // Terminal block with Copy (design: "Terminal … Copy")
                Rectangle {
                    Layout.fillWidth: true
                    visible: page.step1Done && !page.step2Done
                    implicitHeight: termCol.implicitHeight
                    radius: 12; color: "transparent"; border.color: page.theme.border
                    clip: true
                    ColumnLayout {
                        id: termCol
                        anchors.left: parent.left; anchors.right: parent.right
                        spacing: 0
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 30; color: page.theme.sidebar; radius: 12
                            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 12; color: parent.color }
                            Text { anchors.verticalCenter: parent.verticalCenter; x: 12; text: "Terminal"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12 }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right; anchors.rightMargin: 12
                                text: "Copy"; color: copyMouse.containsMouse ? page.theme.text : page.theme.textSoft
                                font.family: page.theme.font; font.pixelSize: 12
                                Accessible.role: Accessible.Button; Accessible.name: "Copy command"
                                Accessible.onPressAction: page.copyRequested(page.pullCommand)
                                MouseArea { id: copyMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: page.copyRequested(page.pullCommand) }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: cmd.implicitHeight + 24
                            color: page.theme.codeBg
                            radius: 12
                            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 12; color: parent.color }
                            TextEdit {
                                id: cmd
                                x: 12; y: 12; width: parent.width - 24
                                text: page.pullCommand
                                readOnly: true; selectByMouse: true
                                textFormat: TextEdit.PlainText
                                color: page.theme.textBody; selectionColor: page.theme.selection
                                font.family: page.theme.mono; font.pixelSize: 13
                            }
                        }
                    }
                }
                Text {
                    visible: page.step1Done && !page.step2Done
                    text: page.showModelHelp ? "Hide model advice" : "Which model should I pick?"
                    color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13; font.underline: true
                    Accessible.role: Accessible.Button; Accessible.name: text
                    Accessible.onPressAction: page.showModelHelp = !page.showModelHelp
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.showModelHelp = !page.showModelHelp }
                }
                Text {
                    Layout.fillWidth: true
                    visible: page.step1Done && !page.step2Done && page.showModelHelp
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: "qwen2.5:0.5b: tiny and quick, fine for trying LocoBrain (about 400 MB).\nllama3.2:3b: better answers, runs on most laptops (about 2 GB).\nqwen2.5:7b or llama3.1:8b: best of these, needs 8 GB of memory or more (about 5 GB)."
                    color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13; lineHeight: 1.3
                }
            }

            // ── 3. Default model ──────────────────────────────────────────
            Step {
                number: 3
                title: "Pick your default model"
                state_: page.step2Done ? "done" : "later"
                body: page.step2Done
                      ? "LocoBrain uses " + page.store.chatModel + " unless a project picks its own. You can change it here or in Settings."
                      : "Available once a model is connected. You can change it per project later."
                ModelPicker {
                    Layout.preferredWidth: 280
                    visible: page.step2Done
                    implicitHeight: 36
                    theme: page.theme
                    models: page.store.models
                    current: page.store.defaultModel
                    defaultLabel: "AI Gateway's choice"
                    onChosen: function (modelId) { page.store.chooseDefaultModel(modelId) }
                }
            }

            // ── Actions ───────────────────────────────────────────────────
            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: 10
                PillButton {
                    visible: page.step2Done
                    theme: page.theme; kind: "primary"
                    text: page.store.projects.length ? "Start chatting" : "Create a project"
                    onClicked: page.store.finishSetup()
                }
                PillButton {
                    visible: !page.step2Done
                    theme: page.theme; kind: "primary"
                    text: page.gw === "checking" ? "Checking…" : "Check again"
                    enabled: page.gw !== "checking"
                    onClicked: page.store.checkGateway(true)
                }
                PillButton {
                    visible: !page.step2Done
                    theme: page.theme
                    text: "Look around first"
                    onClicked: page.store.lookAround()
                }
            }

            // ── Privacy note ──────────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: note.implicitHeight + 28
                radius: page.theme.radiusCard; color: page.theme.surface; border.color: page.theme.border
                RowLayout {
                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 18; anchors.rightMargin: 18
                    spacing: 12
                    Rectangle { width: 9; height: 9; radius: 4.5; color: page.theme.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 4 }
                    Text {
                        id: note
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: "Your projects and chats are saved on this device only. LocoBrain sends nothing to the internet, and it only uses models that run on this device."
                        color: page.theme.textMuted; font.family: page.theme.font; font.pixelSize: 13
                    }
                }
            }
        }
    }
}
