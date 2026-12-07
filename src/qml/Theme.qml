// Design tokens from the approved design (docs/DEVELOPMENT.md §6), light and
// dark. Every colour on screen comes from here; `dark` is set by Main.qml
// from the user's choice in Settings (light, dark or match the system).
import QtQuick

QtObject {
    id: theme
    property bool dark: false
    function pick(light, darkValue) { return theme.dark ? darkValue : light }

    // Surfaces
    readonly property color surface: pick("#FFFFFF", "#101017")
    readonly property color surfaceMuted: pick("#F8F8FB", "#13131B")     // message area, page bodies
    readonly property color sidebar: pick("#F4F4F8", "#0B0B11")
    readonly property color hover: pick("#ECECF3", "#1B1B26")
    readonly property color tile: pick("#F0F0F6", "#1D1D29")             // icon tiles
    readonly property color codeBg: pick("#FAFAFD", "#16161F")           // code blocks, later steps
    // Text
    readonly property color text: pick("#101018", "#F4F4F9")
    readonly property color textBody: pick("#2A2A2A", "#E0E0E0")
    readonly property color textSoft: pick("#3A3A3A", "#CFCFCF")
    readonly property color textMuted: pick("#5C5C5C", "#B0B0B0")
    readonly property color textSecondary: pick("#6B6B6B", "#9B9B9B")
    // Lines
    readonly property color border: pick("#E8E8F0", "#1F1F2B")          // cards
    readonly property color borderControl: pick("#DCDCE7", "#2D2D3D")   // buttons, inputs
    readonly property color divider: pick("#ECECF3", "#212130")
    readonly property color laterBorder: pick("#DADADA", "#333333")     // steps not reached yet
    readonly property color laterRing: pick("#D0D0D0", "#444444")
    // Primary button: black pill on light, light pill on dark
    readonly property color primary: pick("#14141F", "#F4F4F9")
    readonly property color primaryHover: pick("#2B2B3A", "#DCDCE6")
    readonly property color primaryText: pick("#FFFFFF", "#14141F")
    // Accent and states
    readonly property color accent: pick("#0E8443", "#18A058")
    readonly property color accentText: "#FFFFFF"
    readonly property color accentSoft: pick("#E8F5EE", "#10301F")
    readonly property color warn: pick("#8A4B00", "#F2B45E")
    readonly property color warnSoft: pick("#FFF1DC", "#33260F")
    readonly property color danger: pick("#B42318", "#F27B70")
    readonly property color dangerBorder: pick("#F1C9C9", "#5C2A26")
    readonly property color toast: pick("#1A1A1A", "#2A2A2A")
    readonly property color toastText: "#FFFFFF"
    readonly property color logoTile: "#0A0A13"
    readonly property color selection: pick("#CFE9D9", "#1F5A38")
    readonly property color selectionOnAccent: "#0A5C2F"
    readonly property color shadow: pick("#0D000000", "#33000000")
    readonly property color scrim: pick("#59000000", "#99000000")
    // Brand (from the logo) and the Private marker
    readonly property color brandA: "#2BE3EA"
    readonly property color brandB: "#FF4FA3"
    readonly property color privateText: pick("#C4231B", "#FF8077")
    readonly property color privateBorder: pick("#E5484D", "#EF4B50")
    readonly property color privateSoft: pick("#FFF1F0", "#2B1316")
    // Motion
    readonly property int fast: 130
    readonly property int smooth: 200
    // Shape
    readonly property int radiusCard: 20
    readonly property int radiusItem: 12

    // Type: DM Sans and JetBrains Mono ship with LocoBrain (src/qml/fonts,
    // SIL Open Font License, licence files beside them), so the app looks
    // the same whether or not they are installed. Fixed weights cut from the
    // upstream variable fonts.
    readonly property string font: "DM Sans"
    readonly property string mono: "JetBrains Mono"
    readonly property list<FontLoader> fonts: [
        FontLoader { source: Qt.resolvedUrl("fonts/DMSans-Regular.ttf") },
        FontLoader { source: Qt.resolvedUrl("fonts/DMSans-Medium.ttf") },
        FontLoader { source: Qt.resolvedUrl("fonts/DMSans-SemiBold.ttf") },
        FontLoader { source: Qt.resolvedUrl("fonts/DMSans-Bold.ttf") },
        FontLoader { source: Qt.resolvedUrl("fonts/DMSans-Italic.ttf") },
        FontLoader { source: Qt.resolvedUrl("fonts/JetBrainsMono-Regular.ttf") },
        FontLoader { source: Qt.resolvedUrl("fonts/JetBrainsMono-Bold.ttf") }
    ]
}
