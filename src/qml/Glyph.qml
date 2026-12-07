// Small icons drawn with code (no icon font, no emoji, no image files), so they
// look the same everywhere and follow the theme colour.
// name: check close plus chevronDown chevronRight arrowUp arrowLeft star
//       folder pencil enter gear dot
import QtQuick

Canvas {
    id: g
    property string name: ""
    property color color: "#888888"
    property int size: 14
    property real stroke: Math.max(1.4, size / 9)
    width: size; height: size
    antialiasing: true
    onNameChanged: requestPaint()
    onColorChanged: requestPaint()
    onSizeChanged: requestPaint()
    onStrokeChanged: requestPaint()
    Component.onCompleted: requestPaint()

    onPaint: {
        var c = getContext("2d")
        c.reset()
        c.clearRect(0, 0, width, height)
        var s = size
        c.strokeStyle = g.color; c.fillStyle = g.color
        c.lineWidth = g.stroke; c.lineCap = "round"; c.lineJoin = "round"
        function P(x, y) { return [x * s, y * s] }
        function line(pts) {
            c.beginPath(); c.moveTo(pts[0][0] * s, pts[0][1] * s)
            for (var i = 1; i < pts.length; ++i) c.lineTo(pts[i][0] * s, pts[i][1] * s)
            c.stroke()
        }
        switch (g.name) {
        case "check": line([[0.18, 0.54], [0.42, 0.76], [0.82, 0.28]]); break
        case "close": line([[0.26, 0.26], [0.74, 0.74]]); line([[0.74, 0.26], [0.26, 0.74]]); break
        case "plus": line([[0.5, 0.2], [0.5, 0.8]]); line([[0.2, 0.5], [0.8, 0.5]]); break
        case "chevronDown": line([[0.2, 0.36], [0.5, 0.66], [0.8, 0.36]]); break
        case "chevronRight": line([[0.36, 0.2], [0.66, 0.5], [0.36, 0.8]]); break
        case "arrowUp": line([[0.5, 0.84], [0.5, 0.18]]); line([[0.24, 0.44], [0.5, 0.18], [0.76, 0.44]]); break
        case "arrowLeft": line([[0.84, 0.5], [0.18, 0.5]]); line([[0.44, 0.24], [0.18, 0.5], [0.44, 0.76]]); break
        case "star":
            c.beginPath()
            for (var i = 0; i < 10; ++i) {
                var r = (i % 2 === 0 ? 0.46 : 0.19) * s, a = -Math.PI / 2 + i * Math.PI / 5
                var x = s / 2 + r * Math.cos(a), y = s / 2 + 0.03 * s + r * Math.sin(a)
                if (i === 0) c.moveTo(x, y); else c.lineTo(x, y)
            }
            c.closePath(); c.fill(); break
        case "folder":
            line([[0.1, 0.78], [0.1, 0.24], [0.38, 0.24], [0.48, 0.35], [0.9, 0.35], [0.9, 0.78], [0.1, 0.78]]); break
        case "pencil":
            line([[0.16, 0.84], [0.22, 0.6], [0.62, 0.2], [0.8, 0.38], [0.4, 0.78], [0.16, 0.84]]); line([[0.5, 0.32], [0.68, 0.5]]); break
        case "enter":
            line([[0.8, 0.24], [0.8, 0.56], [0.24, 0.56]]); line([[0.42, 0.38], [0.24, 0.56], [0.42, 0.74]]); break
        case "gear":
            c.beginPath(); c.arc(s / 2, s / 2, 0.27 * s, 0, 2 * Math.PI); c.stroke()
            for (var k = 0; k < 8; ++k) {
                var t = k * Math.PI / 4
                c.beginPath()
                c.moveTo(s / 2 + 0.27 * s * Math.cos(t), s / 2 + 0.27 * s * Math.sin(t))
                c.lineTo(s / 2 + 0.43 * s * Math.cos(t), s / 2 + 0.43 * s * Math.sin(t))
                c.stroke()
            }
            c.beginPath(); c.arc(s / 2, s / 2, 0.09 * s, 0, 2 * Math.PI); c.fill(); break
        case "dot":
            c.beginPath(); c.arc(s / 2, s / 2, 0.3 * s, 0, 2 * Math.PI); c.fill(); break
        }
    }
}
