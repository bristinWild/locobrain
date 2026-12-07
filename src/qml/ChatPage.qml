pragma ComponentBehavior: Bound
// A chat (approved design, Main board): header with the project and title,
// the Private label, model and a ⋯ menu; the messages; the composer; and the
// project panel on the right when there is room.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: page
    property var store
    property var theme
    readonly property var chat: store.conversation
    readonly property var project: store.currentProject
    signal renameRequested()
    signal deleteRequested()
    signal copyRequested(string text)
    signal linkRequested(string url)
    signal passageRequested(var passage)
    signal rememberRequested(string text)

    color: theme.surface

    function dayTime(ms) {
        if (!ms) return ""
        var d = new Date(ms), now = new Date()
        var day = d.toDateString() === now.toDateString() ? "today" : Qt.formatDate(d, "d MMM yyyy")
        return day + ", " + Qt.formatTime(d, "h:mm AP")
    }
    function ago(ms) {
        if (!ms) return ""
        var s = Math.max(0, (Date.now() - ms) / 1000)
        if (s < 60) return "just now"
        if (s < 3600) return Math.floor(s / 60) + " min ago"
        if (s < 86400) return Math.floor(s / 3600) + " h ago"
        return Qt.formatDate(new Date(ms), "d MMM yyyy")
    }
    readonly property bool answeringHere: store.answering && !!chat && store.streamingConversationId === chat.id
    readonly property bool answeringElsewhere: store.answering && !answeringHere

    // Index of the last answer: only it can be retried.
    function lastAnswerIndex() {
        for (let i = store.messages.count - 1; i >= 0; i--) if (store.messages.get(i).role === "assistant") return i
        return -1
    }

    // Focus the message box whenever a chat opens.
    onChatChanged: if (chat && visible) composer.focusField()
    onVisibleChanged: if (chat && visible) composer.focusField()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── Header ───────────────────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.topMargin: 16; Layout.bottomMargin: 12
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    text: page.project ? page.project.name : ""
                    textFormat: Text.PlainText
                    color: projMouse.containsMouse ? page.theme.text : page.theme.textSecondary
                    font.family: page.theme.font; font.pixelSize: 12
                    MouseArea { id: projMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Link; Accessible.name: "Open project " + (page.project ? page.project.name : "")
                        Accessible.onPressAction: if (page.project) page.store.openProject(page.project.id)
                        onClicked: if (page.project) page.store.openProject(page.project.id) }
                }
                Text {
                    Layout.fillWidth: true
                    text: page.chat && page.chat.title ? page.chat.title : "New chat"
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: page.theme.text; font.family: page.theme.font; font.pixelSize: 22; font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
            }
            Rectangle {
                implicitHeight: 36; implicitWidth: privRow.implicitWidth + 28; radius: 18
                color: "transparent"; border.color: page.theme.borderControl
                Row { id: privRow; anchors.centerIn: parent; spacing: 6
                    Text { text: "🔒"; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: "Private"; color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter } }
            }
            ModelPicker {
                Layout.preferredWidth: 190
                implicitHeight: 36
                theme: page.theme
                models: page.store.models
                enabled: page.store.gatewayReady && !!page.project
                current: page.project && page.project.defaultModel ? page.project.defaultModel : ""
                defaultLabel: page.store.chatModel ? page.store.chatModel : "No model"
                menuDefaultLabel: "Use default"
                onChosen: function (modelId) { page.store.setModel(page.project.id, modelId) }
            }
            Rectangle {
                id: moreBtn
                width: 36; height: 36; radius: 18
                color: moreMouse.containsMouse ? page.theme.surfaceMuted : page.theme.surface
                border.color: page.theme.borderControl
                Accessible.role: Accessible.Button
                Accessible.name: "More options"
                Accessible.onPressAction: moreMenu.open()
                Text { anchors.centerIn: parent; text: "⋯"; color: page.theme.textSoft; font.pixelSize: 16 }
                MouseArea { id: moreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: moreMenu.open() }
                Popup {
                    id: moreMenu
                    y: moreBtn.height + 6
                    x: moreBtn.width - width
                    width: 180
                    padding: 6
                    background: Rectangle { radius: 14; color: page.theme.surface; border.color: page.theme.border }
                    contentItem: Column {
                        spacing: 2
                        Repeater {
                            model: [{ key: "rename", label: "Rename chat" }, { key: "delete", label: "Delete chat" }]
                            delegate: Rectangle {
                                id: opt
                                required property var modelData
                                width: moreMenu.width - 12; height: 36; radius: 10
                                color: optMouse.containsMouse ? page.theme.hover : "transparent"
                                Text { anchors.verticalCenter: parent.verticalCenter; x: 10; text: opt.modelData.label
                                    color: opt.modelData.key === "delete" ? page.theme.danger : page.theme.text
                                    font.family: page.theme.font; font.pixelSize: 13 }
                                Accessible.role: Accessible.MenuItem; Accessible.name: opt.modelData.label
                                Accessible.onPressAction: { moreMenu.close(); if (opt.modelData.key === "rename") page.renameRequested(); else page.deleteRequested() }
                                MouseArea { id: optMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { moreMenu.close(); if (opt.modelData.key === "rename") page.renameRequested(); else page.deleteRequested() } }
                            }
                        }
                    }
                }
            }
        }

        // ── Meta row ─────────────────────────────────────────────────────────
        Row {
            Layout.leftMargin: 24; Layout.bottomMargin: 12
            spacing: 16
            Text { textFormat: Text.StyledText; text: "<b>" + page.store.messages.count + "</b> message" + (page.store.messages.count === 1 ? "" : "s"); color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
            Text { textFormat: Text.StyledText; text: "Runs on <b>this device</b>"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
            Text { textFormat: Text.StyledText; text: "Started <b>" + page.dayTime(page.chat ? page.chat.createdAt : 0) + "</b>"; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13 }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: page.theme.divider }

        // ── Body: messages + composer, and the project panel ─────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: page.theme.surfaceMuted

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    ListView {
                        id: list
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: page.store.messages
                        spacing: 18
                        topMargin: 20; bottomMargin: 20
                        leftMargin: 24; rightMargin: 24
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        // Follow the answer as it grows, unless the user scrolled up.
                        property bool follow: true
                        onMovementEnded: follow = atYEnd
                        onCountChanged: { follow = true; Qt.callLater(list.positionViewAtEnd) }
                        onContentHeightChanged: if (follow) Qt.callLater(list.positionViewAtEnd)

                        delegate: MessageItem {
                            required property int index
                            required property string messageId
                            width: list.width - list.leftMargin - list.rightMargin
                            theme: page.theme
                            errorText: page.store.friendlyError(error)
                            canRetry: role === "assistant" && index === page.lastAnswerIndex() && !page.store.answering && !page.store.chatBlocker
                            onCopyRequested: function (text) { page.copyRequested(text) }
                            onLinkRequested: function (url) { page.linkRequested(url) }
                            onRetryRequested: page.store.retry(messageId)
                            onSetupRequested: page.store.openSetup()
                            onCitationRequested: function (passage) { page.passageRequested(passage) }
                            onRememberRequested: function (text) { page.rememberRequested(text) }
                        }

                        // Empty chat
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(420, list.width - 48)
                            visible: list.count === 0 && !!page.chat
                            spacing: 8
                            LogoMark { Layout.alignment: Qt.AlignHCenter; theme: page.theme; size: 44 }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.topMargin: 6
                                text: "Ask anything about " + (page.project ? page.project.name : "this project")
                                textFormat: Text.PlainText
                                color: page.theme.text; font.family: page.theme.font; font.pixelSize: 17; font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: page.store.chatModel
                                      ? "Answers come from " + page.store.chatModel + " on this device, with your project's instructions."
                                      : "Answers come from a local model on this device."
                                color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13
                            }
                        }
                    }

                    // Why you can't chat right now.
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.leftMargin: 24; Layout.rightMargin: 24
                        visible: !!page.store.chatBlocker || page.answeringElsewhere
                        implicitHeight: bannerRow.implicitHeight + 20
                        radius: 14
                        color: page.theme.warnSoft
                        RowLayout {
                            id: bannerRow
                            anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 16; anchors.rightMargin: 8
                            spacing: 10
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: page.store.chatBlocker ? page.store.chatBlocker : "LocoBrain is answering in another chat. You can send here when it's done."
                                color: page.theme.warn; font.family: page.theme.font; font.pixelSize: 13
                            }
                            PillButton {
                                visible: !!page.store.chatBlocker && page.store.gateway !== "checking"
                                theme: page.theme; small: true; text: "Set up"
                                onClicked: page.store.openSetup()
                            }
                            PillButton {
                                visible: !!page.store.chatBlocker && page.store.gateway !== "checking"
                                theme: page.theme; small: true; text: "Check again"
                                onClicked: page.store.checkGateway(true)
                            }
                        }
                    }

                    // A chosen model that isn't available: say which one is used instead.
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.topMargin: 8
                        visible: !!page.store.missingModel && !page.store.chatBlocker && !!page.store.chatModel
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: page.store.missingModel + " isn't available in AI Gateway right now, so " + page.store.chatModel + " answers instead."
                        color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                    }

                    Composer {
                        id: composer
                        Layout.fillWidth: true
                        Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.topMargin: 12; Layout.bottomMargin: 16
                        theme: page.theme
                        busy: page.answeringHere
                        blocked: !!page.store.chatBlocker || page.answeringElsewhere
                        placeholder: page.project ? "Message " + page.project.name + "…" : "Type a message…"
                        onSendRequested: function (text) {
                            composer.clear()
                            page.store.send(text, function (sent) { if (!sent) composer.restore(text) })
                        }
                        onStopRequested: page.store.stop()
                    }
                }
            }

            // ── Project panel ────────────────────────────────────────────────
            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: 290
                visible: page.width >= 1040 && !!page.project
                color: page.theme.surface
                Rectangle { anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 1; color: page.theme.divider }

                ColumnLayout {
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 12
                    Text {
                        textFormat: Text.StyledText
                        text: "Updated <font color=\"" + page.theme.textSecondary + "\">" + page.ago(page.chat ? page.chat.updatedAt : 0) + "</font>"
                        color: page.theme.textSoft; font.family: page.theme.font; font.pixelSize: 13
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: projCol.implicitHeight + 36
                        radius: page.theme.radiusCard
                        color: "transparent"; border.color: page.theme.border
                        ColumnLayout {
                            id: projCol
                            anchors.centerIn: parent
                            width: parent.width - 36
                            spacing: 8
                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                width: 64; height: 64; radius: 18; color: page.theme.tile
                                // A folder, drawn: tab + body.
                                Rectangle { x: 18; y: 22; width: 12; height: 6; radius: 2; color: "transparent"; border.color: page.theme.text; border.width: 1.6 }
                                Rectangle { x: 18; y: 26; width: 28; height: 18; radius: 3; color: page.theme.tile; border.color: page.theme.text; border.width: 1.6 }
                            }
                            Text { Layout.alignment: Qt.AlignHCenter; text: page.project ? page.project.name : ""; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.maximumWidth: projCol.width
                                color: page.theme.text; font.family: page.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                textFormat: Text.StyledText
                                text: "<b>" + page.store.conversations.length + "</b> chat" + (page.store.conversations.length === 1 ? "" : "s") + " · <b>Private</b> · on this device"
                                color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13
                            }
                            PillButton { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4; theme: page.theme; small: true; text: "Open project"
                                onClicked: page.store.openProject(page.project.id) }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: insCol.implicitHeight + 32
                        radius: page.theme.radiusCard
                        color: "transparent"; border.color: page.theme.border
                        ColumnLayout {
                            id: insCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                            spacing: 6
                            Text { text: "Instructions"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.Medium }
                            Text {
                                Layout.fillWidth: true
                                text: page.project && page.project.instructions ? page.project.instructions : "None yet. Add some on the project page."
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap; maximumLineCount: 8; elide: Text.ElideRight
                                color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13
                            }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: mCol.implicitHeight + 32
                        radius: page.theme.radiusCard
                        color: "transparent"; border.color: page.theme.border
                        ColumnLayout {
                            id: mCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                            spacing: 6
                            Text { text: "Model"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 14; font.weight: Font.Medium }
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: {
                                    var id = page.store.chatModel
                                    if (!id) return "No local model available"
                                    var info = page.store.modelInfo(id)
                                    return id + (info && info.connectorName ? " through " + info.connectorName : "")
                                }
                                textFormat: Text.PlainText
                                color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 13
                            }
                        }
                    }
                }
            }
        }
    }
}
