// Design tokens from the approved design (docs/DEVELOPMENT.md §6).
import QtQuick

QtObject {
    // Surfaces
    readonly property color surface: "#FFFFFF"
    readonly property color surfaceMuted: "#FAFAFA"     // message area, page bodies
    readonly property color sidebar: "#F6F6F6"
    readonly property color hover: "#EFEFEF"
    // Text
    readonly property color text: "#111111"
    readonly property color textBody: "#2A2A2A"
    readonly property color textSoft: "#3A3A3A"
    readonly property color textSecondary: "#6B6B6B"
    // Lines
    readonly property color border: "#ECECEC"          // cards
    readonly property color borderControl: "#E4E4E4"   // buttons, inputs
    readonly property color divider: "#EFEFEF"
    // Accent and states
    readonly property color accent: "#0E8443"
    readonly property color accentSoft: "#EAF5EE"
    readonly property color warn: "#8A4B00"
    readonly property color warnSoft: "#FFF1DC"
    readonly property color danger: "#B42318"
    readonly property color dangerBorder: "#F1C9C9"
    readonly property color toast: "#1A1A1A"
    // Shape
    readonly property int radiusCard: 18
    readonly property int radiusItem: 10
    // Type
    readonly property string font: "DM Sans"
    readonly property string mono: "JetBrains Mono"
}
