pragma ComponentBehavior: Bound
// Remembered facts (2.3), on the project page: what LocoBrain has learned
// from chats (to review, then used in every chat here) and how it learns.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card
    property var store
    property var theme
    signal addRequested()
    signal editRequested(var fact)

    readonly property var candidates: store.facts.filter(function (f) { return f.status === "candidate" })
    readonly property var active: store.facts.filter(function (f) { return f.status === "active" })
    property bool showAll: false

    function originText(f) {
        if (f.author) return "Suggested by " + f.author + " (an agent)"
        return f.origin === "user" ? "You said this in a chat"
             : f.origin === "answer" ? "From an answer, backed by its sources"
             : "Added by you"
    }

    implicitHeight: col.implicitHeight + 32
    radius: theme.radiusCard
    color: theme.surface
    border.color: theme.border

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
                Text { text: "Remembered"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 15; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "Facts LocoBrain learns from your chats in this project. Accepted facts go into every chat here."
                    color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                }
            }
            PillButton { theme: card.theme; small: true; icon: "plus"; text: "Fact"; onClicked: card.addRequested() }
        }

        // How it learns
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Text { text: "Learn from chats"; color: card.theme.textSoft; font.family: card.theme.font; font.pixelSize: 12; Layout.rightMargin: 4 }
            Repeater {
                model: [{ key: "off", label: "Off" }, { key: "review", label: "Ask me first" }, { key: "auto", label: "Automatically" }]
                delegate: PillButton {
                    required property var modelData
                    theme: card.theme
                    tiny: true
                    kind: card.store.learningMode === modelData.key ? "primary" : "secondary"
                    text: modelData.label
                    Accessible.checkable: true
                    Accessible.checked: card.store.learningMode === modelData.key
                    onClicked: if (card.store.learningMode !== modelData.key) card.store.setLearning(modelData.key)
                }
            }
            Item { Layout.fillWidth: true }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: card.store.learningMode === "off" ? "Nothing is learned from chats. You can still add facts yourself."
                : card.store.learningMode === "auto" ? "What you say is remembered at once. Facts taken from answers still wait for you here."
                : "After each answer, a model on this computer suggests facts. Nothing is remembered until you accept it."
            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
        }

        // To review
        ColumnLayout {
            Layout.fillWidth: true
            visible: card.candidates.length > 0
            spacing: 6
            Text {
                text: card.candidates.length + " to review"
                color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.Medium
            }
            Repeater {
                model: card.candidates
                delegate: Rectangle {
                    id: cand
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: candRow.implicitHeight + 20
                    radius: 12
                    color: card.theme.accentSoft
                    RowLayout {
                        id: candRow
                        anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12; anchors.rightMargin: 10
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { Layout.fillWidth: true; text: cand.modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13 }
                            Text { text: card.originText(cand.modelData); color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11 }
                        }
                        PillButton { theme: card.theme; tiny: true; kind: "primary"; text: "Accept"; onClicked: card.store.acceptFact(cand.modelData.id) }
                        PillButton { theme: card.theme; tiny: true; text: "Edit"; onClicked: card.editRequested(cand.modelData) }
                        PillButton { theme: card.theme; tiny: true; kind: "ghost"; text: "Reject"; onClicked: card.store.rejectFact(cand.modelData.id) }
                    }
                }
            }
        }

        // Remembered
        Repeater {
            model: card.showAll ? card.active : card.active.slice(0, 5)
            delegate: Rectangle {
                id: fact
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: factRow.implicitHeight + 18
                radius: 12
                color: card.theme.surface
                border.color: card.theme.border
                RowLayout {
                    id: factRow
                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 12; anchors.rightMargin: 10
                    spacing: 8
                    Text { text: "★"; color: card.theme.accent; font.pixelSize: 12 }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text { Layout.fillWidth: true; text: fact.modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: card.theme.textBody; font.family: card.theme.font; font.pixelSize: 13 }
                        Text { text: card.originText(fact.modelData); color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 11 }
                    }
                    PillButton { theme: card.theme; tiny: true; text: "Edit"; onClicked: card.editRequested(fact.modelData) }
                    PillButton { theme: card.theme; tiny: true; kind: "danger"; text: "Forget"; onClicked: card.store.forgetFact(fact.modelData.id) }
                }
            }
        }
        Text {
            visible: card.active.length > 5
            text: card.showAll ? "Show fewer" : "Show all " + card.active.length
            color: card.theme.accent; font.family: card.theme.font; font.pixelSize: 12
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.onPressAction: card.showAll = !card.showAll
            MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: card.showAll = !card.showAll }
        }

        // Empty
        Text {
            Layout.fillWidth: true
            visible: card.store.facts.length === 0
            wrapMode: Text.Wrap
            text: card.store.learningMode === "off" ? "Nothing remembered yet." : "Nothing remembered yet. Ask about the project, and what you tell LocoBrain shows up here."
            color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 13
        }
    }
}
