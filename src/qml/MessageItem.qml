// One message in a chat (approved design): the user's in a green bubble on
// the right; LocoBrain's answers in a white card with the mark, then Copy,
// Retry and the model that answered.
//
// Text is plain for now (selectable). Markdown comes in 1.6, with images
// switched off: a Markdown image would make Qt fetch a remote URL.
import QtQuick
import QtQuick.Layouts

Item {
    id: item
    property var theme
    // One row of Store.messages (filled in by the ListView).
    required property string role
    required property string content
    required property string status
    required property string error
    required property string model
    required property double createdAt
    property bool canRetry: false           // the chat's last answer, nothing else running
    property string errorText: error        // `error` in words that say what to do
    signal copyRequested(string text)
    signal retryRequested()
    signal setupRequested()

    readonly property bool mine: role === "user"
    readonly property bool streaming: status === "streaming"
    readonly property real maxBubble: Math.max(160, width * (mine ? 0.78 : 0.88) - (mine ? 0 : 42))

    implicitHeight: mine ? userCol.implicitHeight : answerRow.implicitHeight

    function timeText(ms) { return ms ? Qt.formatTime(new Date(ms), "h:mm AP") : "" }

    // ── The user's message ───────────────────────────────────────────────────
    ColumnLayout {
        id: userCol
        visible: item.mine
        anchors.right: parent.right
        spacing: 6
        Text {
            Layout.alignment: Qt.AlignRight
            textFormat: Text.StyledText
            text: "You <font color=\"" + item.theme.textSecondary + "\" size=\"2\">" + item.timeText(item.createdAt) + "</font>"
            color: item.theme.textSoft; font.family: item.theme.font; font.pixelSize: 13
        }
        Rectangle {
            id: userBubble
            Layout.alignment: Qt.AlignRight
            implicitWidth: Math.min(item.maxBubble, userMeasure.implicitWidth + 32)
            implicitHeight: userText.implicitHeight + 24
            radius: 18
            color: item.theme.accent
            // The design's tail: a tighter bottom-right corner.
            Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; width: 18; height: 18; radius: 4; color: parent.color }
            Text { id: userMeasure; visible: false; text: item.content; textFormat: Text.PlainText; font: userText.font }
            TextEdit {
                id: userText
                x: 16; y: 12
                width: parent.width - 32
                text: item.content
                textFormat: TextEdit.PlainText
                readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                color: "#FFFFFF"; selectionColor: "#0A5C2F"; selectedTextColor: "#FFFFFF"
                font.family: item.theme.font; font.pixelSize: 14
            }
        }
    }

    // ── LocoBrain's answer ───────────────────────────────────────────────────
    RowLayout {
        id: answerRow
        visible: !item.mine
        anchors.left: parent.left
        spacing: 10

        LogoMark { theme: item.theme; round: true; size: 32; Layout.alignment: Qt.AlignTop }

        ColumnLayout {
            spacing: 6
            Text {
                textFormat: Text.StyledText
                text: "LocoBrain <font color=\"" + item.theme.textSecondary + "\" size=\"2\">"
                      + (item.streaming ? "writing…" : item.timeText(item.createdAt)) + "</font>"
                color: item.theme.textSoft; font.family: item.theme.font; font.pixelSize: 13
            }
            Rectangle {
                Layout.preferredWidth: Math.min(item.maxBubble, Math.max(answerMeasure.implicitWidth, errorText.visible ? errorMeasure.implicitWidth : 0, thinking.visible ? thinking.implicitWidth : 0) + 34 + (item.streaming ? 12 : 0))
                implicitHeight: answerCol.implicitHeight + 26
                radius: 14
                color: item.theme.surface
                border.color: item.status === "error" ? item.theme.dangerBorder : item.theme.border
                Text { id: answerMeasure; visible: false; text: item.content; textFormat: Text.PlainText; font: answerText.font }
                Text { id: errorMeasure; visible: false; text: errorText.text; textFormat: Text.PlainText; font: errorText.font }

                ColumnLayout {
                    id: answerCol
                    x: 16; y: 13
                    width: parent.width - 34
                    spacing: 8
                    TextEdit {
                        id: answerText
                        Layout.fillWidth: true
                        visible: item.content.length > 0
                        text: item.content
                        textFormat: TextEdit.PlainText
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                        color: item.theme.textBody; selectionColor: "#CFE9D9"; selectedTextColor: item.theme.text
                        font.family: item.theme.font; font.pixelSize: 14
                        // The design's writing cursor, after the last character.
                        Rectangle {
                            // Re-read on every change of the text or its layout.
                            readonly property rect at: answerText.width > 0 && answerText.contentHeight > 0
                                ? answerText.positionToRectangle(answerText.length) : Qt.rect(0, 0, 0, 0)
                            visible: item.streaming
                            x: at.x + 2; y: at.y + (at.height - height) / 2
                            width: 7; height: 15
                            color: item.theme.accent
                            SequentialAnimation on opacity {
                                running: item.streaming; loops: Animation.Infinite
                                NumberAnimation { from: 1; to: 0.2; duration: 500 }
                                NumberAnimation { from: 0.2; to: 1; duration: 500 }
                            }
                        }
                    }
                    Text {
                        id: thinking
                        visible: item.streaming && item.content.length === 0
                        text: "Thinking…"
                        color: item.theme.textSecondary; font.family: item.theme.font; font.pixelSize: 14
                        SequentialAnimation on opacity {
                            running: thinking.visible; loops: Animation.Infinite
                            NumberAnimation { from: 1; to: 0.35; duration: 700 }
                            NumberAnimation { from: 0.35; to: 1; duration: 700 }
                        }
                    }
                    Text {
                        id: errorText
                        Layout.fillWidth: true
                        visible: item.status === "error"
                        text: item.errorText || "Something went wrong."
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: item.theme.danger; font.family: item.theme.font; font.pixelSize: 13
                    }
                    // What AI Gateway actually said, when the words above are ours.
                    Text {
                        Layout.fillWidth: true
                        visible: item.status === "error" && !!item.error && item.errorText.indexOf(item.error) < 0
                        text: "Details: " + item.error
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                        color: item.theme.textSecondary; font.family: item.theme.mono; font.pixelSize: 11
                    }
                }
            }
            RowLayout {
                visible: !item.streaming
                spacing: 4
                PillButton { theme: item.theme; tiny: true; text: "Copy"; visible: item.content.length > 0; onClicked: item.copyRequested(item.content) }
                PillButton { theme: item.theme; tiny: true; text: "Retry"; visible: item.canRetry; onClicked: item.retryRequested() }
                PillButton { theme: item.theme; tiny: true; text: "Open setup"; visible: item.status === "error" && item.errorText.indexOf("setup") >= 0; onClicked: item.setupRequested() }
                Text {
                    Layout.leftMargin: 6
                    text: [item.model, item.status === "stopped" ? "stopped" : ""].filter(function (x) { return x }).join(" · ")
                    textFormat: Text.PlainText
                    color: item.theme.textSecondary; font.family: item.theme.font; font.pixelSize: 12
                }
            }
        }
    }
}
