// Fades a page in when it becomes visible.
import QtQuick

QtObject {
    id: fade
    property Item target
    property Connections watcher: Connections {
        target: fade.target
        function onVisibleChanged() { if (fade.target && fade.target.visible) anim.restart() }
    }
    property NumberAnimation anim: NumberAnimation {
        target: fade.target; property: "opacity"; from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic
    }
}
