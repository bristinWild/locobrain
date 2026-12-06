pragma ComponentBehavior: Bound
// Pill that shows the project's model and opens a list of local models.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: picker
    property var theme
    property var models: []          // [{id, name, connectorName}]
    property string current: ""      // "" = default
    property string defaultLabel: "Use default"     // shown on the pill when current is ""
    property string menuDefaultLabel: defaultLabel  // the "" entry in the list
    signal chosen(string modelId)

    readonly property bool hasModels: models.length > 0
    implicitHeight: 40
    radius: 20
    color: enabled && mouse.containsMouse ? theme.surfaceMuted : theme.surface
    border.color: theme.borderControl
    opacity: enabled ? 1 : 0.55
    Accessible.role: Accessible.ComboBox
    Accessible.name: "Model: " + (picker.current ? picker.current : picker.defaultLabel)
    Accessible.onPressAction: if (picker.enabled) menu.open()

    RowLayout {
        anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 14; spacing: 8
        Text {
            Layout.fillWidth: true
            text: picker.current ? picker.current : picker.defaultLabel
            font.family: picker.current || picker.defaultLabel.indexOf(":") > 0 ? picker.theme.mono : picker.theme.font
            font.pixelSize: picker.current || picker.defaultLabel.indexOf(":") > 0 ? 12 : 13
            color: picker.theme.text
            elide: Text.ElideRight
        }
        Text { text: "▾"; color: picker.theme.textSecondary; font.pixelSize: 12 }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent; hoverEnabled: true
        cursorShape: picker.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (picker.enabled) menu.open()
    }

    Popup {
        id: menu
        y: picker.height + 6
        width: picker.width
        padding: 6
        background: Rectangle { radius: 14; color: picker.theme.surface; border.color: picker.theme.border }
        contentItem: Column {
            spacing: 2
            Repeater {
                model: [{ id: "", name: picker.menuDefaultLabel, connectorName: "" }].concat(picker.models)
                delegate: Rectangle {
                    id: opt
                    required property var modelData
                    width: menu.width - 12
                    height: 36
                    radius: 10
                    color: optMouse.containsMouse ? picker.theme.hover : "transparent"
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: opt.modelData.id ? opt.modelData.id : opt.modelData.name
                            font.family: opt.modelData.id ? picker.theme.mono : picker.theme.font
                            font.pixelSize: 13; color: picker.theme.text; elide: Text.ElideRight
                        }
                        Text { visible: opt.modelData.id === picker.current; text: "✓"; color: picker.theme.accent; font.pixelSize: 13 }
                    }
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: opt.modelData.id ? opt.modelData.id : opt.modelData.name
                    Accessible.onPressAction: { menu.close(); if (opt.modelData.id !== picker.current) picker.chosen(opt.modelData.id) }
                    MouseArea { id: optMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: { menu.close(); if (opt.modelData.id !== picker.current) picker.chosen(opt.modelData.id) } }
                }
            }
        }
    }
}
