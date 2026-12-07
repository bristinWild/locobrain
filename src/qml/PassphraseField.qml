// One passphrase input: dots, a "Show" toggle, Enter to submit.
import QtQuick

Rectangle {
    id: box
    property var theme
    property string placeholder: ""
    property string label: "Passphrase"
    property alias text: input.text
    property alias input: input
    signal accepted()

    implicitHeight: 42
    radius: 21
    color: theme.surface
    border.color: input.activeFocus ? theme.text : theme.borderControl

    function clear() { input.text = "" }
    function focusField() { input.forceActiveFocus() }

    TextInput {
        id: input
        anchors.left: parent.left; anchors.right: showBtn.left
        anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.leftMargin: 16; anchors.rightMargin: 6
        verticalAlignment: TextInput.AlignVCenter
        echoMode: showBtn.shown ? TextInput.Normal : TextInput.Password
        passwordCharacter: "•"
        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
        maximumLength: 256
        color: box.theme.text; font.family: box.theme.font; font.pixelSize: 14
        selectByMouse: true
        selectionColor: box.theme.selection
        selectedTextColor: box.theme.text
        clip: true
        Accessible.name: box.label
        Accessible.role: Accessible.EditableText
        onAccepted: box.accepted()
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: !input.text
            text: box.placeholder
            color: box.theme.textSecondary; font: input.font
        }
    }
    Text {
        id: showBtn
        property bool shown: false
        anchors.right: parent.right; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: shown ? "Hide" : "Show"
        color: box.theme.textSecondary; font.family: box.theme.font; font.pixelSize: 12
        Accessible.role: Accessible.Button
        Accessible.name: shown ? "Hide passphrase" : "Show passphrase"
        MouseArea { anchors.fill: parent; anchors.margins: -8; cursorShape: Qt.PointingHandCursor; onClicked: showBtn.shown = !showBtn.shown }
    }
}
