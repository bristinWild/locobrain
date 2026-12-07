pragma ComponentBehavior: Bound
// One message in a chat (approved design): the user's in a green bubble on
// the right; LocoBrain's answers in a white card with the mark, then Copy,
// Retry and the model that answered.
//
// Answers are rendered from Markdown by markdown.js (safe subset: no images,
// no raw HTML, links copied rather than opened); the user's own messages stay
// plain text. All text is selectable.
import QtQuick
import QtQuick.Layouts
import "markdown.js" as Markdown

Item {
    id: msg
    property var theme
    // One row of Store.messages (filled in by the ListView).
    required property string role
    required property string content
    required property string status
    required property string error
    required property string model
    required property double createdAt
    required property string citations      // JSON: the memory passages it was given (2.1)
    required property string phase          // "searching": matching the question against memory (2.2)
    property bool canRetry: false           // the chat's last answer, nothing else running
    property string errorText: error        // `error` in words that say what to do
    signal copyRequested(string text)
    signal linkRequested(string url)
    signal retryRequested()
    signal setupRequested()
    signal citationRequested(var passage)
    signal rememberRequested(string text)
    readonly property var sources: {
        if (mine || !citations) return []
        try { var v = JSON.parse(citations); return Array.isArray(v) ? v : [] } catch (e) { return [] }
    }

    readonly property bool mine: role === "user"
    readonly property bool streaming: status === "streaming"
    readonly property real maxBubble: Math.max(160, width * (mine ? 0.78 : 0.88) - (mine ? 0 : 42))
    // The answer as text and code segments (re-made as it streams, and when
    // the theme changes since the colours are inside the rich text).
    readonly property var segments: mine ? [] : Markdown.render(content, {
        link: theme.accent, muted: theme.textSecondary, codeBg: theme.tile, border: theme.border, mono: theme.mono })
    readonly property bool hasBlocks: segments.some(function (sg) { return sg.kind === "code" || sg.html.indexOf("<table") >= 0 || sg.html.indexOf("<ul") >= 0 || sg.html.indexOf("<ol") >= 0 })

    implicitHeight: mine ? userCol.implicitHeight : answerRow.implicitHeight

    function timeText(ms) { return ms ? Qt.formatTime(new Date(ms), "h:mm AP") : "" }

    // ── The user's message ───────────────────────────────────────────────────
    ColumnLayout {
        id: userCol
        visible: msg.mine
        anchors.right: parent.right
        spacing: 6
        Text {
            Layout.alignment: Qt.AlignRight
            textFormat: Text.StyledText
            text: "You <font color=\"" + msg.theme.textSecondary + "\" size=\"2\">" + msg.timeText(msg.createdAt) + "</font>"
            color: msg.theme.textSoft; font.family: msg.theme.font; font.pixelSize: 13
        }
        Rectangle {
            id: userBubble
            Layout.alignment: Qt.AlignRight
            implicitWidth: Math.min(msg.maxBubble, userMeasure.implicitWidth + 32)
            implicitHeight: userText.implicitHeight + 24
            radius: 18
            color: msg.theme.accent
            // The design's tail: a tighter bottom-right corner.
            Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; width: 18; height: 18; radius: 4; color: parent.color }
            Text { id: userMeasure; visible: false; text: msg.content; textFormat: Text.PlainText; font: userText.font }
            TextEdit {
                id: userText
                x: 16; y: 12
                width: parent.width - 32
                text: msg.content
                textFormat: TextEdit.PlainText
                readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                color: msg.theme.accentText; selectionColor: msg.theme.selectionOnAccent; selectedTextColor: msg.theme.accentText
                font.family: msg.theme.font; font.pixelSize: 14
            }
        }
    }

    // ── LocoBrain's answer ───────────────────────────────────────────────────
    RowLayout {
        id: answerRow
        visible: !msg.mine
        anchors.left: parent.left
        spacing: 10

        LogoMark { theme: msg.theme; round: true; size: 32; Layout.alignment: Qt.AlignTop }

        ColumnLayout {
            spacing: 6
            Text {
                textFormat: Text.StyledText
                text: "LocoBrain <font color=\"" + msg.theme.textSecondary + "\" size=\"2\">"
                      + (msg.streaming ? "writing…" : msg.timeText(msg.createdAt)) + "</font>"
                color: msg.theme.textSoft; font.family: msg.theme.font; font.pixelSize: 13
            }
            Rectangle {
                Layout.preferredWidth: msg.hasBlocks ? msg.maxBubble : Math.min(msg.maxBubble, Math.max(answerMeasure.implicitWidth, errorText.visible ? errorMeasure.implicitWidth : 0, thinking.visible ? thinking.implicitWidth : 0) + 34 + (msg.streaming ? 12 : 0))
                implicitHeight: answerCol.implicitHeight + 26
                radius: 14
                color: msg.theme.surface
                border.color: msg.status === "error" ? msg.theme.dangerBorder : msg.theme.border
                Text { id: answerMeasure; visible: false; text: msg.content; textFormat: Text.PlainText; font.family: msg.theme.font; font.pixelSize: 14 }
                Text { id: errorMeasure; visible: false; text: errorText.text; textFormat: Text.PlainText; font: errorText.font }

                ColumnLayout {
                    id: answerCol
                    x: 16; y: 13
                    width: parent.width - 34
                    spacing: 8
                    Repeater {
                        model: msg.segments
                        delegate: Loader {
                            id: seg
                            required property var modelData
                            required property int index
                            readonly property bool last: index === msg.segments.length - 1
                            Layout.fillWidth: true
                            sourceComponent: modelData.kind === "code" ? codeBlock : textBlock
                        }
                    }
                    Text {
                        id: thinking
                        visible: msg.streaming && msg.content.length === 0
                        text: msg.phase === "searching" ? "Searching memory…" : "Thinking…"
                        color: msg.theme.textSecondary; font.family: msg.theme.font; font.pixelSize: 14
                        SequentialAnimation on opacity {
                            running: thinking.visible; loops: Animation.Infinite
                            NumberAnimation { from: 1; to: 0.35; duration: 700 }
                            NumberAnimation { from: 0.35; to: 1; duration: 700 }
                        }
                    }
                    Text {
                        id: errorText
                        Layout.fillWidth: true
                        visible: msg.status === "error"
                        text: msg.errorText || "Something went wrong."
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: msg.theme.danger; font.family: msg.theme.font; font.pixelSize: 13
                    }
                    // What AI Gateway actually said, when the words above are ours.
                    Text {
                        Layout.fillWidth: true
                        visible: msg.status === "error" && !!msg.error && msg.errorText.indexOf(msg.error) < 0
                        text: "Details: " + msg.error
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                        color: msg.theme.textSecondary; font.family: msg.theme.mono; font.pixelSize: 11
                    }
                }
            }
            // The memory passages the answer was given (2.1).
            Flow {
                Layout.preferredWidth: msg.maxBubble
                visible: msg.sources.length > 0
                spacing: 6
                Text {
                    height: 26
                    verticalAlignment: Text.AlignVCenter
                    text: "From memory"
                    color: msg.theme.textSecondary; font.family: msg.theme.font; font.pixelSize: 12
                }
                Repeater {
                    model: msg.sources
                    delegate: Rectangle {
                        id: chip
                        required property var modelData
                        height: 26
                        width: Math.min(chipText.implicitWidth + 22, msg.maxBubble)
                        radius: 13
                        color: chipMouse.containsMouse ? msg.theme.hover : msg.theme.surface
                        border.color: msg.theme.borderControl
                        Accessible.role: Accessible.Button
                        Accessible.name: chip.modelData.kind === "fact" ? "Remembered: " + chip.modelData.text : "Source " + chip.modelData.n + ": " + chip.modelData.label
                        Accessible.onPressAction: msg.citationRequested(chip.modelData)
                        Glyph { visible: chip.modelData.kind === "fact"; name: "star"; size: 11; color: msg.theme.accent; x: 11; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            id: chipText
                            anchors.verticalCenter: parent.verticalCenter
                            x: chip.modelData.kind === "fact" ? 27 : 11
                            width: parent.width - x - 11
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                            text: chip.modelData.kind === "fact" ? chip.modelData.text
                                                                 : "[" + chip.modelData.n + "] " + chip.modelData.label
                            color: msg.theme.textSoft; font.family: msg.theme.font; font.pixelSize: 12
                        }
                        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: msg.citationRequested(chip.modelData) }
                    }
                }
            }
            RowLayout {
                visible: !msg.streaming
                spacing: 4
                PillButton { theme: msg.theme; tiny: true; text: "Copy"; visible: msg.content.length > 0; onClicked: msg.copyRequested(msg.content) }
                PillButton { theme: msg.theme; tiny: true; text: "Retry"; visible: msg.canRetry; onClicked: msg.retryRequested() }
                PillButton { theme: msg.theme; tiny: true; text: "Remember"; visible: msg.status === "complete" && msg.content.length > 0; onClicked: msg.rememberRequested(msg.content) }
                PillButton { theme: msg.theme; tiny: true; text: "Open setup"; visible: msg.status === "error" && msg.errorText.indexOf("setup") >= 0; onClicked: msg.setupRequested() }
                Text {
                    Layout.leftMargin: 6
                    text: [msg.model, msg.status === "stopped" ? "stopped" : ""].filter(function (x) { return x }).join(" · ")
                    textFormat: Text.PlainText
                    color: msg.theme.textSecondary; font.family: msg.theme.font; font.pixelSize: 12
                }
            }
        }
    }

    // A run of formatted text. The writing cursor follows the last one.
    Component {
        id: textBlock
        TextEdit {
            id: rich
            readonly property var seg: parent ? parent : null
            text: seg ? seg.modelData.html : ""
            textFormat: TextEdit.RichText
            readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
            color: msg.theme.textBody; selectionColor: msg.theme.selection; selectedTextColor: msg.theme.text
            font.family: msg.theme.font; font.pixelSize: 14
            onLinkActivated: function (link) { msg.linkRequested(link) }
            HoverHandler { cursorShape: rich.hoveredLink ? Qt.PointingHandCursor : Qt.IBeamCursor }
            Rectangle {
                readonly property rect at: rich.width > 0 && rich.contentHeight > 0
                    ? rich.positionToRectangle(rich.length) : Qt.rect(0, 0, 0, 0)
                visible: msg.streaming && !!rich.seg && rich.seg.last
                x: at.x + 2; y: at.y + (at.height - height) / 2
                width: 7; height: 15
                color: msg.theme.accent
                SequentialAnimation on opacity {
                    running: msg.streaming; loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.2; duration: 500 }
                    NumberAnimation { from: 0.2; to: 1; duration: 500 }
                }
            }
        }
    }

    // A fenced code block (design: grey header with the language and Copy).
    Component {
        id: codeBlock
        Rectangle {
            id: block
            readonly property var seg: parent ? parent : null
            readonly property string code: seg ? seg.modelData.code : ""
            implicitHeight: codeCol.implicitHeight
            radius: 12
            color: "transparent"
            border.color: msg.theme.border
            clip: true
            ColumnLayout {
                id: codeCol
                anchors.left: parent.left; anchors.right: parent.right
                spacing: 0
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 30
                    radius: 12
                    color: msg.theme.sidebar
                    Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 12; color: parent.color }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter; x: 12
                        text: block.seg && block.seg.modelData.lang ? block.seg.modelData.lang : "code"
                        textFormat: Text.PlainText
                        color: msg.theme.textSecondary; font.family: msg.theme.font; font.pixelSize: 12
                    }
                    Text {
                        id: copyCode
                        anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right; anchors.rightMargin: 12
                        visible: !(msg.streaming && block.seg && block.seg.modelData.open)
                        text: "Copy"
                        color: copyMouse.containsMouse ? msg.theme.text : msg.theme.textSoft
                        font.family: msg.theme.font; font.pixelSize: 12
                        Accessible.role: Accessible.Button
                        Accessible.name: "Copy code"
                        Accessible.onPressAction: msg.copyRequested(block.code)
                        MouseArea { id: copyMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: msg.copyRequested(block.code) }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: codeText.implicitHeight + 24
                    color: msg.theme.codeBg
                    radius: 12
                    Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 12; color: parent.color }
                    TextEdit {
                        id: codeText
                        x: 12; y: 12; width: parent.width - 24
                        text: block.code
                        textFormat: TextEdit.PlainText
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                        color: msg.theme.textBody; selectionColor: msg.theme.selection; selectedTextColor: msg.theme.text
                        font.family: msg.theme.mono; font.pixelSize: 13
                    }
                }
            }
        }
    }
}
