pragma ComponentBehavior: Bound
// The project's memory (2.1), on the project page: what LocoBrain knows about
// this project (notes and imported folders), the import in progress, and a
// search box that finds what a chat would find.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: card
    property var store
    property var theme
    signal addNoteRequested()
    signal editNoteRequested(var source)
    signal importRequested()
    signal deleteRequested(var source)
    signal passageRequested(var passage)
    signal mapRequested(string sourceId)    // "" = the whole project

    readonly property var sources: store.sources
    readonly property var imp: store.importState
    readonly property bool importingHere: store.importingVisibly && imp.projectId === store.selectedProjectId
    property var results: []
    property string searched: ""

    function formatDate(ms) { return ms ? Qt.formatDate(new Date(ms), "d MMM yyyy") : "" }
    function plural(n, word) { return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, ",") + " " + word + (n === 1 ? "" : "s") }
    function size(bytes) {
        if (bytes >= 1048576) return (bytes / 1048576).toFixed(1) + " MB"
        if (bytes >= 1024) return Math.round(bytes / 1024) + " KB"
        return bytes + " bytes"
    }
    function meta(s) {
        if (s.kind === "folder") {
            if (s.status === "importing") return "Importing…"
            return plural(s.files, "file") + " · " + plural(s.passages, "passage") + " · " + size(s.bytes) + " · updated " + formatDate(s.updatedAt)
        }
        return "Note · " + plural(s.passages, "passage") + " · edited " + formatDate(s.updatedAt)
    }
    function search() {
        var t = searchField.text.trim()
        if (!t) { results = []; searched = ""; return }
        store.searchMemory(t, function (list) { card.results = list; card.searched = t })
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

        // Header
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { text: "Memory"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 15; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "What LocoBrain knows about this project. Every chat here searches it, on this device."
                    color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                }
                // Meaning search (2.2): on, preparing, or keywords only (why: Settings).
                Row {
                    Layout.topMargin: 2
                    spacing: 6
                    Rectangle {
                        width: 7; height: 7; radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: card.store.meaningState === "ready" ? card.theme.accent
                             : card.store.meaningState === "indexing" || card.store.meaningState === "checking" ? card.theme.textSecondary
                             : card.theme.warn
                    }
                    Text {
                        text: card.store.meaningLine
                        color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
                    }
                    Text {
                        visible: !card.store.meaningOn && card.store.meaningState !== "checking"
                        text: "How to turn on"
                        color: card.theme.accent; font.family: card.theme.font; font.pixelSize: 12
                        Accessible.role: Accessible.Link
                        Accessible.name: "How to turn on meaning search"
                        Accessible.onPressAction: card.store.page = "settings"
                        MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: card.store.page = "settings" }
                    }
                }
            }
            PillButton { theme: card.theme; small: true; text: "Map"; visible: card.sources.length > 0; onClicked: card.mapRequested("") }
            PillButton { theme: card.theme; small: true; icon: "plus"; text: "Note"; onClicked: card.addNoteRequested() }
            PillButton { theme: card.theme; small: true; kind: "primary"; text: "Import folder"; enabled: !card.store.importingVisibly; onClicked: card.importRequested() }
        }

        // Import in progress
        Rectangle {
            Layout.fillWidth: true
            visible: card.importingHere
            implicitHeight: impCol.implicitHeight + 20
            radius: 12
            color: card.theme.accentSoft
            ColumnLayout {
                id: impCol
                anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 14; anchors.rightMargin: 10
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: card.imp.state === "scanning"
                              ? "Looking through “" + (card.imp.title || "") + "”…"
                              : "Reading “" + (card.imp.title || "") + "”: " + (card.imp.filesDone || 0) + " of " + (card.imp.filesTotal || 0) + " files"
                        color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13
                    }
                    PillButton { theme: card.theme; tiny: true; text: "Cancel"; onClicked: card.store.cancelImport() }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 4
                    radius: 2
                    color: card.theme.border
                    Rectangle {
                        height: parent.height; radius: 2
                        color: card.theme.accent
                        width: card.imp.filesTotal > 0 ? parent.width * Math.min(1, card.imp.filesDone / card.imp.filesTotal) : parent.width * 0.08
                    }
                }
            }
        }

        // Search
        Rectangle {
            Layout.fillWidth: true
            visible: card.sources.length > 0
            implicitHeight: 40
            radius: 20
            color: card.theme.surface
            border.color: searchField.activeFocus ? card.theme.text : card.theme.borderControl
            TextInput {
                id: searchField
                anchors.fill: parent
                anchors.leftMargin: 16; anchors.rightMargin: 40
                verticalAlignment: TextInput.AlignVCenter
                color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13
                selectByMouse: true
                selectionColor: card.theme.selection
                selectedTextColor: card.theme.text
                clip: true
                Accessible.name: "Search this project's memory"
                onAccepted: card.search()
                onTextChanged: if (!text) { card.results = []; card.searched = "" }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !searchField.text
                    text: "Search this project's memory, e.g. how does sync work"
                    color: card.theme.textSecondary; font: searchField.font
                }
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                text: searchField.text ? "✕" : "⏎"
                color: card.theme.textSecondary; font.pixelSize: 12
                Accessible.role: Accessible.Button
                Accessible.name: searchField.text ? "Clear search" : "Search"
                Accessible.onPressAction: { if (searchField.text) searchField.text = ""; else card.search() }
                MouseArea { anchors.fill: parent; anchors.margins: -8; cursorShape: Qt.PointingHandCursor
                    onClicked: { if (searchField.text) searchField.text = ""; else card.search() } }
            }
        }

        // Search results
        ColumnLayout {
            Layout.fillWidth: true
            visible: !!card.searched
            spacing: 6
            Text {
                text: card.results.length ? card.plural(card.results.length, "passage") + " found" : "Nothing in memory matches “" + card.searched + "”."
                textFormat: Text.PlainText
                color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12
            }
            Repeater {
                model: card.results
                delegate: Rectangle {
                    id: hit
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: hitCol.implicitHeight + 20
                    radius: 10
                    color: hitMouse.containsMouse ? card.theme.hover : card.theme.surfaceMuted
                    Accessible.role: Accessible.Button
                    Accessible.name: "Open passage " + hit.modelData.label
                    Accessible.onPressAction: card.passageRequested(hit.modelData)
                    MouseArea { id: hitMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.passageRequested(hit.modelData) }
                    ColumnLayout {
                        id: hitCol
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10; anchors.leftMargin: 12
                        spacing: 2
                        Text { Layout.fillWidth: true; text: hit.modelData.label; textFormat: Text.PlainText; elide: Text.ElideMiddle; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 13; font.weight: Font.Medium }
                        Text { Layout.fillWidth: true; text: String(hit.modelData.text || "").replace(/\s+/g, " "); textFormat: Text.PlainText; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap; color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12 }
                    }
                }
            }
        }

        // Sources
        Repeater {
            model: card.sources
            delegate: Rectangle {
                id: src
                required property var modelData
                readonly property bool folder: modelData.kind === "folder"
                readonly property bool busy: card.importingHere && (card.imp.sourceId === modelData.id || modelData.status === "importing")
                Layout.fillWidth: true
                implicitHeight: srcRow.implicitHeight + 20
                radius: 12
                color: srcMouse.containsMouse && !src.busy ? card.theme.hover : card.theme.surface
                border.color: card.theme.border
                // The row opens the memory map on this folder or note.
                MouseArea {
                    id: srcMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !src.busy && src.modelData.status !== "error"
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.mapRequested(src.modelData.id)
                }
                Accessible.role: Accessible.Button
                Accessible.name: "Show " + src.modelData.title + " on the memory map"
                Accessible.onPressAction: card.mapRequested(src.modelData.id)
                RowLayout {
                    id: srcRow
                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 12; anchors.rightMargin: 10
                    spacing: 10
                    Rectangle {
                        implicitWidth: 32; implicitHeight: 32; radius: 8
                        color: card.theme.tile
                        Text { anchors.centerIn: parent; text: src.folder ? "▤" : "✎"; color: card.theme.textSoft; font.pixelSize: 14 }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text { Layout.fillWidth: true; text: src.modelData.title; textFormat: Text.PlainText; elide: Text.ElideRight; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 14; font.weight: Font.Medium }
                        Text { Layout.fillWidth: true; text: card.meta(src.modelData); textFormat: Text.PlainText; elide: Text.ElideRight; color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 12 }
                        Text {
                            Layout.fillWidth: true
                            visible: src.folder && !!src.modelData.path
                            text: src.modelData.path || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: card.theme.textSecondary; font.family: card.theme.mono; font.pixelSize: 11
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: src.modelData.status === "error" && !src.busy
                            text: src.modelData.error || "Something went wrong"
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: card.theme.warn; font.family: card.theme.font; font.pixelSize: 12
                        }
                    }
                    PillButton {
                        theme: card.theme; tiny: true
                        visible: src.folder
                        enabled: !card.store.importingVisibly
                        text: "Refresh"
                        onClicked: card.store.refreshSource(src.modelData.id)
                    }
                    PillButton {
                        theme: card.theme; tiny: true
                        visible: !src.folder
                        text: "Edit"
                        onClicked: card.store.getSource(src.modelData.id, function (full) { card.editNoteRequested(full) })
                    }
                    PillButton {
                        theme: card.theme; tiny: true; kind: "danger"
                        enabled: !src.busy
                        text: "Remove"
                        onClicked: card.deleteRequested(src.modelData)
                    }
                }
            }
        }

        // Empty
        Rectangle {
            Layout.fillWidth: true
            visible: card.sources.length === 0 && !card.importingHere
            implicitHeight: emptyCol.implicitHeight + 36
            radius: 12
            color: card.theme.surfaceMuted
            ColumnLayout {
                id: emptyCol
                anchors.centerIn: parent
                width: parent.width - 40
                spacing: 4
                Text { Layout.alignment: Qt.AlignHCenter; text: "Nothing in memory yet"; color: card.theme.text; font.family: card.theme.font; font.pixelSize: 14; font.weight: Font.DemiBold }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: "Import the project's folder (a repo, docs, notes) or write a note. LocoBrain then answers from it and shows its sources."
                    color: card.theme.textSecondary; font.family: card.theme.font; font.pixelSize: 13
                }
            }
        }
    }
}
