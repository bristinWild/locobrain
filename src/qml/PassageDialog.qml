// One memory passage, opened from an answer's sources or from a search
// result (2.1): where it comes from and its text.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dlg
    property var theme
    property var passage: ({})
    signal copyRequested(string text)

    function show(p) { passage = p || {}; open() }

    readonly property bool isFile: passage.kind === "file"
    readonly property bool isFact: passage.kind === "fact"
    signal mapRequested(string sourceId)

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, (parent ? parent.width : 640) - 48)
    height: Math.min(520, (parent ? parent.height : 520) - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: dlg.theme.scrim }
    background: Rectangle { radius: dlg.theme.radiusCard; color: dlg.theme.surface; border.color: dlg.theme.border }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 190; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 110 } }

    contentItem: ColumnLayout {
        id: col
        spacing: 10
        Text {
            Layout.fillWidth: true
            text: dlg.isFact ? "Remembered" : (dlg.passage.n ? "[" + dlg.passage.n + "]  " : "") + (dlg.passage.label || "")
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
            color: dlg.theme.text; font.family: dlg.theme.font; font.pixelSize: 16; font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            text: dlg.isFact ? "A fact LocoBrain remembers for this project" : dlg.isFile ? "From the folder “" + (dlg.passage.title || "") + "”" : "From a note"
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 13
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 80
            radius: 12
            color: dlg.theme.codeBg
            border.color: dlg.theme.border
            Flickable {
                id: flick
                anchors.fill: parent
                anchors.margins: 12
                contentHeight: body.implicitHeight
                clip: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                TextEdit {
                    id: body
                    width: flick.width - 8
                    text: dlg.passage.text || ""
                    textFormat: TextEdit.PlainText
                    readOnly: true; selectByMouse: true
                    wrapMode: dlg.isFile ? TextEdit.WrapAnywhere : TextEdit.Wrap
                    color: dlg.theme.textBody; selectionColor: dlg.theme.selection; selectedTextColor: dlg.theme.text
                    font.family: dlg.isFile ? dlg.theme.mono : dlg.theme.font
                    font.pixelSize: dlg.isFile ? 12 : 14
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: "Saved with the answer, so it shows what the model was given even if the file changes later."
                visible: !!dlg.passage.n || dlg.isFact
                wrapMode: Text.Wrap
                color: dlg.theme.textSecondary; font.family: dlg.theme.font; font.pixelSize: 12
            }
            Item { Layout.fillWidth: true; visible: !dlg.passage.n && !dlg.isFact }
            PillButton { theme: dlg.theme; small: true; text: "Show on map"; visible: !dlg.isFact && !!dlg.passage.sourceId; onClicked: { dlg.close(); dlg.mapRequested(dlg.passage.sourceId) } }
            PillButton { theme: dlg.theme; small: true; text: "Copy"; onClicked: dlg.copyRequested(dlg.passage.text || "") }
            PillButton { theme: dlg.theme; small: true; kind: "primary"; text: "Close"; onClicked: dlg.close() }
        }
    }
}
