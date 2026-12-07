pragma ComponentBehavior: Bound
// The memory map (2.3): a project's notes and files grouped into topics, the
// links between them, and remembered facts. Pan by dragging, zoom with the
// wheel or a pinch; click a topic or a document to see what's in it.
//
// The backend lays it out (memoryMap); this page only draws: topic blobs as
// Shapes, documents and facts as small items, links on one Canvas, all in
// screen space so text stays sharp at any zoom.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

Rectangle {
    id: page
    property var store
    property var theme
    signal passageRequested(var passage)

    property var map: null                 // memoryMap() answer
    property bool loading: false
    property string error: ""
    // Selection: {kind: "topic" | "doc" | "fact", index}
    property var selected: null
    property var passages: []              // the selected document's
    property int hoverDoc: -1
    property string folderId: ""           // an imported folder shown lit up ("" = none)
    property string folderTitle: ""

    // View transform: screen = pan + world * zoom
    property real zoom: 1
    property real panX: 0
    property real panY: 0

    readonly property bool dark: theme.dark
    readonly property color violet: dark ? "#9C8CF0" : "#6F5FD0"
    readonly property color violetFill: dark ? "#2A2540" : "#ECE9FB"
    readonly property color violetFillEdge: dark ? "#1E1B2C" : "#F6F4FE"
    readonly property color green: theme.accent
    readonly property color greenFill: dark ? "#163222" : "#E3F4EA"
    readonly property color amber: dark ? "#F2B45E" : "#B06A00"
    color: dark ? "#121212" : theme.surfaceMuted

    function load() {
        if (!store.selectedProjectId) return
        loading = true
        error = ""
        selected = null
        passages = []
        store.memoryMap(store.selectedProjectId, function (m, err) {
            page.loading = false
            if (!m) { page.error = err || "Couldn't draw the map"; return }
            page.map = m
            page.fit()
            if (store.mapFocus) page.focusSource(store.mapFocus)
            linkCanvas.requestPaint()
        })
    }
    onVisibleChanged: if (visible) load()
    Connections {
        target: page.store
        function onMapFocusChanged() { if (page.visible && page.map && page.store.mapFocus) page.focusSource(page.store.mapFocus) }
    }

    function fit() {
        if (!map || !map.width) return
        var w = viewport.width, h = viewport.height
        zoom = Math.max(0.15, Math.min(2.5, Math.min(w / map.width, h / map.height) * 0.94))
        panX = (w - map.width * zoom) / 2
        panY = (h - map.height * zoom) / 2
    }
    function zoomAt(factor, cx, cy) {
        var z = Math.max(0.15, Math.min(6, zoom * factor))
        var k = z / zoom
        panX = cx - (cx - panX) * k
        panY = cy - (cy - panY) * k
        zoom = z
    }
    function centerOn(x, y, z) {
        zoom = z
        panX = viewport.width / 2 - x * zoom
        panY = viewport.height / 2 - y * zoom
    }
    function focusSource(id) {
        if (!map) return
        folderId = ""
        folderTitle = ""
        for (var i = 0; i < map.docs.length; i++)
            if (map.docs[i].id === id) {
                selectDoc(i)
                centerOn(map.docs[i].x, map.docs[i].y, Math.max(zoom, 1.4))
                return
            }
        // An imported folder: light up its files, open the topic most are in.
        var counts = {}, best = -1, n = 0
        for (var k = 0; k < map.docs.length; k++) {
            var d = map.docs[k]
            if (d.rootId !== id) continue
            n++
            folderTitle = d.rootTitle
            counts[d.topic] = (counts[d.topic] || 0) + 1
            if (best < 0 || counts[d.topic] > counts[best]) best = d.topic
        }
        if (n === 0) return
        folderId = id
        fit()
        selectTopic(best)
        linkCanvas.requestPaint()
    }
    // Keep a chosen point in view once the side panel has taken its room.
    function ensureVisible(x, y) {
        Qt.callLater(function () {
            var w = mapRow.width - 330      // the panel is open once something is chosen
            var sx = panX + x * zoom, sy = panY + y * zoom, m = 80
            if (sx > w - m) panX -= sx - (w - m) + 40
            else if (sx < m) panX += m - sx + 40
            if (sy > viewport.height - m) panY -= sy - (viewport.height - m) + 40
            else if (sy < m) panY += m - sy + 40
        })
    }
    function selectTopic(i) { selected = { kind: "topic", index: i }; passages = []; ensureVisible(map.topics[i].x, map.topics[i].y); linkCanvas.requestPaint() }
    function selectFact(i) { selected = { kind: "fact", index: i }; passages = []; ensureVisible(map.facts[i].x, map.facts[i].y); linkCanvas.requestPaint() }
    function selectDoc(i) {
        selected = { kind: "doc", index: i }
        passages = []
        var id = map.docs[i].id
        ensureVisible(map.docs[i].x, map.docs[i].y)
        store.sourcePassages(id, function (list) { if (page.selected && page.selected.kind === "doc" && page.map.docs[page.selected.index].id === id) page.passages = list })
        linkCanvas.requestPaint()
    }
    // What's under a point of the view (screen coordinates inside it).
    function pick(sx, sy) {
        if (!map) return
        var x = (sx - panX) / zoom, y = (sy - panY) / zoom
        var slack = 6 / zoom                     // a few pixels around small dots
        var best = -1, bestD = 1e9, i, d
        for (i = 0; i < map.facts.length; i++) {
            d = Math.hypot(map.facts[i].x - x, map.facts[i].y - y)
            if (d <= Math.max(7, 9 * Math.min(1.6, zoom)) / zoom + slack * 0.5 && d < bestD) { best = i; bestD = d }
        }
        if (best >= 0) { selectFact(best); return }
        for (i = 0; i < map.docs.length; i++) {
            var dd = map.docs[i]
            d = Math.hypot(dd.x - x, dd.y - y)
            if (d <= Math.max(dd.r, 3.5 / zoom) + slack && d < bestD) { best = i; bestD = d }
        }
        if (best >= 0) { selectDoc(best); return }
        for (i = 0; i < map.topics.length; i++) {
            var t = map.topics[i]
            if (Math.hypot(t.x - x, t.y - y) <= t.r * 0.92) { selectTopic(i); return }
        }
        clearSelection()
    }
    function clearSelection() { selected = null; passages = []; folderId = ""; linkCanvas.requestPaint() }
    function selectedTopic() {
        if (!selected || !map) return -1
        if (selected.kind === "topic") return selected.index
        if (selected.kind === "doc") return map.docs[selected.index].topic
        if (selected.kind === "fact") return map.facts[selected.index].topic
        return -1
    }
    // Documents linked to document i.
    function neighbours(i) {
        var out = []
        if (!map) return out
        for (var k = 0; k < map.links.length; k++) {
            var l = map.links[k]
            if (l.topics) continue
            if (l.a === i) out.push(l.b)
            else if (l.b === i) out.push(l.a)
        }
        return out
    }
    function plural(n, w) { return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, ",") + " " + w + (n === 1 ? "" : "s") }

    // A closed blob around (100, 100) in a 200 × 200 box, wobbling a little,
    // the same every time for the same seed (Catmull-Rom through 10 points).
    function blobPath(seed) {
        var pts = [], n = 10
        for (var i = 0; i < n; i++) {
            var a = i / n * Math.PI * 2
            var noise = Math.sin(seed * 12.9898 + i * 78.233) * 43758.5453
            noise = (noise - Math.floor(noise)) * 2 - 1
            var r = 90 + 8 * noise
            pts.push([100 + r * Math.cos(a), 100 + r * Math.sin(a)])
        }
        var d = "M " + pts[0][0].toFixed(1) + " " + pts[0][1].toFixed(1)
        for (var k = 0; k < n; k++) {
            var p0 = pts[(k - 1 + n) % n], p1 = pts[k], p2 = pts[(k + 1) % n], p3 = pts[(k + 2) % n]
            var c1x = p1[0] + (p2[0] - p0[0]) / 6, c1y = p1[1] + (p2[1] - p0[1]) / 6
            var c2x = p2[0] - (p3[0] - p1[0]) / 6, c2y = p2[1] - (p3[1] - p1[1]) / 6
            d += " C " + c1x.toFixed(1) + " " + c1y.toFixed(1) + " " + c2x.toFixed(1) + " " + c2y.toFixed(1) + " " + p2[0].toFixed(1) + " " + p2[1].toFixed(1)
        }
        return d + " Z"
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── Header ──
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24; Layout.rightMargin: 20; Layout.topMargin: 16; Layout.bottomMargin: 12
            spacing: 10
            PillButton { theme: page.theme; small: true; text: "← " + (page.store.currentProject ? page.store.currentProject.name : "Back"); onClicked: page.store.closeMap() }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text { text: "Memory map"; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 20; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: !page.map ? (page.loading ? "Drawing…" : page.error)
                        : page.folderId ? "Files from “" + page.folderTitle + "” are outlined in green · " + page.plural(page.map.topics.length, "topic") + " · " + page.plural(page.map.docs.length, "document")
                        : page.map.mode === "meaning" ? page.plural(page.map.topics.length, "topic") + " found by meaning · " + page.plural(page.map.docs.length, "document") + " · " + page.plural(page.map.facts.length, "remembered fact")
                        : page.map.mode === "folders" ? "Grouped by folder. Turn on meaning search (Settings) to group by topic."
                        : "Nothing in memory yet. Import a folder or write a note."
                    color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                }
            }
            Row {
                spacing: 12
                Repeater {
                    model: [{ c: page.violet, t: "Topic" }, { c: page.violet, t: "Document", dot: true }, { c: page.amber, t: "Remembered", dot: true }]
                    delegate: Row {
                        id: legend
                        required property var modelData
                        spacing: 5
                        Rectangle { width: legend.modelData.dot ? 8 : 14; height: legend.modelData.dot ? 8 : 10; radius: legend.modelData.dot ? 4 : 5; anchors.verticalCenter: parent.verticalCenter
                                    color: legend.modelData.dot ? legend.modelData.c : page.violetFill; border.color: legend.modelData.c; border.width: 1 }
                        Text { text: legend.modelData.t; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }
            PillButton { theme: page.theme; small: true; text: "−"; onClicked: page.zoomAt(1 / 1.3, viewport.width / 2, viewport.height / 2); Accessible.name: "Zoom out" }
            PillButton { theme: page.theme; small: true; text: "+"; onClicked: page.zoomAt(1.3, viewport.width / 2, viewport.height / 2); Accessible.name: "Zoom in" }
            PillButton { theme: page.theme; small: true; text: "Fit"; onClicked: page.fit() }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: page.theme.divider }

        RowLayout {
            id: mapRow
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ── The map ──
            Item {
                id: viewport
                objectName: "mapViewport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                onWidthChanged: if (page.map && !page.selected) page.fit()

                // Drag to pan; a click (no drag) is matched in map coordinates
                // by pick(): a fact, else a document, else a topic's blob.
                // One MouseArea owns the mouse so nothing else can eat a click.
                MouseArea {
                    id: panArea
                    anchors.fill: parent
                    z: -1
                    hoverEnabled: false
                    property real startX: 0
                    property real startY: 0
                    property real lastX: 0
                    property real lastY: 0
                    property bool dragged: false
                    cursorShape: dragged ? Qt.ClosedHandCursor : Qt.ArrowCursor
                    onPressed: function (mouse) { startX = lastX = mouse.x; startY = lastY = mouse.y; dragged = false }
                    onPositionChanged: function (mouse) {
                        if (!dragged && Math.hypot(mouse.x - startX, mouse.y - startY) < 5) return
                        dragged = true
                        page.panX += mouse.x - lastX
                        page.panY += mouse.y - lastY
                        lastX = mouse.x
                        lastY = mouse.y
                    }
                    onReleased: function (mouse) {
                        if (!dragged) page.pick(mouse.x, mouse.y)
                        dragged = false
                    }
                }
                WheelHandler {
                    target: null
                    onWheel: function (event) {
                        page.zoomAt(Math.pow(1.0018, event.angleDelta.y), event.x, event.y)
                    }
                }
                PinchHandler {
                    id: pinch
                    target: null
                    property real lastScale: 1
                    onActiveChanged: lastScale = 1
                    onActiveScaleChanged: {
                        page.zoomAt(activeScale / lastScale, centroid.position.x, centroid.position.y)
                        lastScale = activeScale
                    }
                }

                // Links: one Canvas in screen space.
                Canvas {
                    id: linkCanvas
                    anchors.fill: parent
                    renderStrategy: Canvas.Cooperative
                    property real viewZoom: page.zoom
                    property real px: page.panX
                    property real py: page.panY
                    onViewZoomChanged: requestPaint()
                    onPxChanged: requestPaint()
                    onPyChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        var m = page.map
                        if (!m) return
                        var topicSel = page.selectedTopic()
                        var docSel = page.selected && page.selected.kind === "doc" ? page.selected.index : -1
                        function sx(x) { return page.panX + x * page.zoom }
                        function sy(y) { return page.panY + y * page.zoom }
                        function curve(x1, y1, x2, y2, bend) {
                            var mx = (x1 + x2) / 2, my = (y1 + y2) / 2
                            var dx = x2 - x1, dy = y2 - y1
                            ctx.beginPath()
                            ctx.moveTo(x1, y1)
                            ctx.quadraticCurveTo(mx - dy * bend, my + dx * bend, x2, y2)
                            ctx.stroke()
                        }
                        // Topic to topic
                        for (var i = 0; i < m.links.length; i++) {
                            var l = m.links[i]
                            if (!l.topics) continue
                            var ta = m.topics[l.a], tb = m.topics[l.b]
                            var on = topicSel === l.a || topicSel === l.b
                            ctx.strokeStyle = on ? page.green : page.violet
                            ctx.globalAlpha = on ? 0.75 : 0.18 + 0.25 * l.weight
                            ctx.lineWidth = 1 + 2 * l.weight
                            curve(sx(ta.x), sy(ta.y), sx(tb.x), sy(tb.y), 0.12)
                        }
                        // Document to document
                        for (var j = 0; j < m.links.length; j++) {
                            var k = m.links[j]
                            if (k.topics) continue
                            var da = m.docs[k.a], db = m.docs[k.b]
                            var lit = docSel >= 0 ? (k.a === docSel || k.b === docSel) : (topicSel >= 0 && (da.topic === topicSel || db.topic === topicSel))
                            ctx.strokeStyle = lit ? page.green : page.violet
                            ctx.globalAlpha = lit ? 0.85 : (docSel >= 0 || topicSel >= 0 ? 0.05 : 0.16)
                            ctx.lineWidth = lit ? 1.4 : 0.8
                            curve(sx(da.x), sy(da.y), sx(db.x), sy(db.y), da.topic === db.topic ? 0.18 : 0.08)
                        }
                        ctx.globalAlpha = 1
                    }
                }
                Connections {
                    target: page.theme
                    function onDarkChanged() { linkCanvas.requestPaint() }
                }

                // Topics
                Repeater {
                    model: page.map ? page.map.topics : []
                    delegate: Item {
                        id: topic
                        required property var modelData
                        required property int index
                        readonly property bool active: page.selectedTopic() === index
                        readonly property real size: modelData.r * 2 * page.zoom
                        x: page.panX + (modelData.x - modelData.r) * page.zoom
                        y: page.panY + (modelData.y - modelData.r) * page.zoom
                        width: size
                        height: size
                        z: 1

                        // Drawn at screen size so its edges stay smooth.
                        Item {
                            anchors.fill: parent
                            layer.enabled: topic.size < 4000
                            layer.samples: 4
                            Shape {
                                width: 200
                                height: 200
                                transform: Scale { xScale: topic.size / 200; yScale: topic.size / 200 }
                                ShapePath {
                                    strokeColor: topic.active ? page.green : page.violet
                                    strokeWidth: (topic.active ? 1.6 : 1) * 200 / Math.max(1, topic.size)
                                    fillGradient: RadialGradient {
                                        centerX: 100; centerY: 100; centerRadius: 100
                                        focalX: 82; focalY: 70
                                        GradientStop { position: 0; color: topic.active ? page.greenFill : page.violetFill }
                                        GradientStop { position: 1; color: Qt.alpha(topic.active ? page.greenFill : page.violetFill, page.dark ? 0.55 : 0.75) }
                                    }
                                    PathSvg { path: page.blobPath(topic.index + 1) }
                                }
                            }
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        Accessible.role: Accessible.Button
                        Accessible.name: "Topic " + topic.modelData.label + ", " + topic.modelData.docs + " documents"
                        Accessible.onPressAction: page.selectTopic(topic.index)

                    }
                }

                // Documents
                Repeater {
                    model: page.map ? page.map.docs : []
                    delegate: Item {
                        id: doc
                        required property var modelData
                        required property int index
                        readonly property bool active: page.selected && page.selected.kind === "doc" && page.selected.index === index
                        readonly property bool inTopic: page.selectedTopic() === modelData.topic
                        readonly property bool inFolder: page.folderId !== "" && modelData.rootId === page.folderId
                        readonly property real size: Math.max(7, modelData.r * 2 * page.zoom)
                        x: page.panX + modelData.x * page.zoom - size / 2
                        y: page.panY + modelData.y * page.zoom - size / 2
                        width: size
                        height: size
                        z: active ? 4 : 2
                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: doc.active ? page.green : (doc.modelData.kind === "note" ? page.amber : page.violet)
                            opacity: doc.active || doc.inTopic || doc.inFolder || page.selectedTopic() < 0 ? 0.9 : 0.35
                            border.color: doc.inFolder && !doc.active ? page.green : (page.dark ? "#121212" : "#FFFFFF")
                            border.width: doc.inFolder ? 2 : 1
                        }
                        HoverHandler { id: docHover; cursorShape: Qt.PointingHandCursor; onHoveredChanged: page.hoverDoc = hovered ? doc.index : (page.hoverDoc === doc.index ? -1 : page.hoverDoc) }
                        Accessible.role: Accessible.Button
                        Accessible.name: "Document " + doc.modelData.path
                        Accessible.onPressAction: page.selectDoc(doc.index)
                        // Its name: when zoomed in, hovered or chosen.
                        Rectangle {
                            visible: doc.active || docHover.hovered || page.zoom > 1.6
                            x: doc.width + 4
                            y: (doc.height - height) / 2
                            width: docLabel.implicitWidth + 10
                            height: docLabel.implicitHeight + 4
                            radius: 4
                            color: Qt.alpha(page.dark ? "#121212" : "#FFFFFF", 0.85)
                            Text {
                                id: docLabel
                                anchors.centerIn: parent
                                text: doc.modelData.label
                                textFormat: Text.PlainText
                                color: doc.active ? page.green : page.theme.textBody
                                font.family: page.theme.font
                                font.pixelSize: 11
                            }
                        }
                    }
                }

                // Remembered facts
                Repeater {
                    model: page.map ? page.map.facts : []
                    delegate: Item {
                        id: fact
                        required property var modelData
                        required property int index
                        readonly property bool active: page.selected && page.selected.kind === "fact" && page.selected.index === index
                        width: Math.max(10, 14 * Math.min(1.6, page.zoom))
                        height: width
                        x: page.panX + modelData.x * page.zoom - width / 2
                        y: page.panY + modelData.y * page.zoom - height / 2
                        z: 3
                        Text {
                            anchors.centerIn: parent
                            text: "★"
                            color: fact.active ? page.green : page.amber
                            font.pixelSize: parent.width
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        Accessible.role: Accessible.Button
                        Accessible.name: "Remembered: " + fact.modelData.text
                        Accessible.onPressAction: page.selectFact(fact.index)
                    }
                }

                // Topic names, above the documents
                Repeater {
                    model: page.map ? page.map.topics : []
                    delegate: Column {
                        id: name
                        required property var modelData
                        required property int index
                        readonly property bool active: page.selectedTopic() === index
                        readonly property real size: modelData.r * 2 * page.zoom
                        x: page.panX + modelData.x * page.zoom - width / 2
                        y: page.panY + modelData.y * page.zoom - height / 2
                        width: size * 0.62
                        z: 5
                        spacing: 3
                        visible: size > 70
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: name.modelData.label.toUpperCase()
                            textFormat: Text.PlainText
                            color: name.active ? page.green : (page.dark ? "#D4CCFB" : "#3F31A3")
                            style: Text.Outline
                            styleColor: name.active ? page.greenFill : page.violetFill
                            font.family: page.theme.font
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.6
                            font.pixelSize: Math.max(10, Math.min(24, name.size / 15))
                        }
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: page.plural(name.modelData.docs, "document")
                            color: page.theme.textSecondary
                            style: Text.Outline
                            styleColor: name.active ? page.greenFill : page.violetFill
                            font.family: page.theme.font
                            font.pixelSize: Math.max(9, Math.min(13, name.size / 28))
                        }
                    }
                }

                // Loading / empty
                Text {
                    anchors.centerIn: parent
                    visible: page.loading || (!!page.map && page.map.mode === "empty") || !!page.error
                    text: page.loading ? "Drawing the map…" : page.error ? page.error : "Nothing in memory yet"
                    color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 14
                }
            }

            // ── What's selected ──
            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: 330
                visible: !!page.selected && !!page.map
                color: page.theme.surface
                Rectangle { anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 1; color: page.theme.divider }
                Flickable {
                    id: side
                    anchors.fill: parent
                    anchors.margins: 18
                    anchors.leftMargin: 20
                    contentHeight: sideCol.implicitHeight
                    clip: true
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    ColumnLayout {
                        id: sideCol
                        width: side.width
                        spacing: 10
                        readonly property var sel: page.selected
                        readonly property var topic: sel && sel.kind === "topic" && page.map ? page.map.topics[sel.index] : null
                        readonly property var doc: sel && sel.kind === "doc" && page.map ? page.map.docs[sel.index] : null
                        readonly property var fact: sel && sel.kind === "fact" && page.map ? page.map.facts[sel.index] : null

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: sideCol.topic ? "Topic" : sideCol.doc ? (sideCol.doc.kind === "note" ? "Note" : "File") : "Remembered"
                                color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                            }
                            Text {
                                text: "✕"
                                color: page.theme.textSecondary; font.pixelSize: 13
                                Accessible.role: Accessible.Button
                                Accessible.name: "Close"
                                Accessible.onPressAction: page.clearSelection()
                                MouseArea { anchors.fill: parent; anchors.margins: -8; cursorShape: Qt.PointingHandCursor; onClicked: page.clearSelection() }
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: sideCol.topic ? sideCol.topic.label : sideCol.doc ? sideCol.doc.label : sideCol.fact ? sideCol.fact.text : ""
                            color: page.theme.text; font.family: page.theme.font; font.pixelSize: sideCol.fact ? 15 : 18; font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: !!sideCol.doc
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                            text: sideCol.doc ? (sideCol.doc.kind === "file" ? sideCol.doc.rootTitle + " / " + sideCol.doc.path : "Note") : ""
                            color: page.theme.textSecondary; font.family: page.theme.mono; font.pixelSize: 11
                        }
                        Text {
                            visible: !!sideCol.doc
                            text: sideCol.doc ? page.plural(sideCol.doc.passages, "passage") : ""
                            color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: !!sideCol.topic
                            text: sideCol.topic ? page.plural(sideCol.topic.docs, "document") + " · " + page.plural(sideCol.topic.passages, "passage") : ""
                            color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                        }
                        // The topic the document or fact is in
                        Text {
                            visible: (!!sideCol.doc || !!sideCol.fact) && page.selectedTopic() >= 0
                            text: page.selectedTopic() >= 0 && page.map ? "In “" + page.map.topics[page.selectedTopic()].label + "”" : ""
                            color: page.green; font.family: page.theme.font; font.pixelSize: 12
                            Accessible.role: Accessible.Link
                            Accessible.name: text
                            Accessible.onPressAction: page.selectTopic(page.selectedTopic())
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.selectTopic(page.selectedTopic()) }
                        }
                        // Topic words
                        Flow {
                            Layout.fillWidth: true
                            visible: !!sideCol.topic
                            spacing: 6
                            Repeater {
                                model: sideCol.topic ? sideCol.topic.terms : []
                                delegate: Rectangle {
                                    id: term
                                    required property string modelData
                                    height: 24; width: termText.implicitWidth + 18; radius: 12
                                    color: page.violetFill; border.color: Qt.alpha(page.violet, 0.5)
                                    Text { id: termText; anchors.centerIn: parent; text: term.modelData; color: page.theme.textBody; font.family: page.theme.font; font.pixelSize: 12 }
                                }
                            }
                        }
                        // Lists: the topic's documents, or the document's neighbours
                        Text {
                            visible: !!sideCol.topic || (!!sideCol.doc && page.neighbours(sideCol.sel.index).length > 0)
                            Layout.topMargin: 6
                            text: sideCol.topic ? "Documents" : "Close in meaning"
                            color: page.theme.text; font.family: page.theme.font; font.pixelSize: 13; font.weight: Font.Medium
                        }
                        Repeater {
                            model: {
                                if (!page.map || !sideCol.sel) return []
                                var out = []
                                if (sideCol.topic) {
                                    for (var i = 0; i < page.map.docs.length && out.length < 60; i++)
                                        if (page.map.docs[i].topic === sideCol.sel.index) out.push(i)
                                } else if (sideCol.doc) out = page.neighbours(sideCol.sel.index)
                                return out
                            }
                            delegate: Rectangle {
                                id: row
                                required property int modelData
                                readonly property var d: page.map.docs[modelData]
                                Layout.fillWidth: true
                                implicitHeight: 34
                                radius: 8
                                color: rowMouse.containsMouse ? page.theme.hover : "transparent"
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: 8
                                    spacing: 8
                                    Rectangle { width: 7; height: 7; radius: 4; anchors.verticalCenter: parent.verticalCenter; color: row.d.kind === "note" ? page.amber : page.violet }
                                    Text { width: side.width - 70; text: row.d.path; textFormat: Text.PlainText; elide: Text.ElideMiddle; color: page.theme.textBody; font.family: page.theme.font; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Text { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: row.d.passages; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 11 }
                                MouseArea {
                                    id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { page.selectDoc(row.modelData); page.centerOn(row.d.x, row.d.y, Math.max(page.zoom, 1.4)) }
                                }
                            }
                        }
                        // The document's passages
                        Text {
                            visible: !!sideCol.doc
                            Layout.topMargin: 6
                            text: page.passages.length ? "Passages" : "Loading passages…"
                            color: page.theme.text; font.family: page.theme.font; font.pixelSize: 13; font.weight: Font.Medium
                        }
                        Repeater {
                            model: sideCol.doc ? page.passages : []
                            delegate: Rectangle {
                                id: psg
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: psgCol.implicitHeight + 16
                                radius: 10
                                color: psgMouse.containsMouse ? page.theme.hover : page.theme.surfaceMuted
                                ColumnLayout {
                                    id: psgCol
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8; anchors.leftMargin: 10
                                    spacing: 2
                                    Text { Layout.fillWidth: true; text: psg.modelData.label; textFormat: Text.PlainText; elide: Text.ElideMiddle; color: page.theme.text; font.family: page.theme.font; font.pixelSize: 12; font.weight: Font.Medium }
                                    Text { Layout.fillWidth: true; text: String(psg.modelData.text || "").replace(/\s+/g, " "); textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 11 }
                                }
                                MouseArea { id: psgMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.passageRequested(psg.modelData) }
                            }
                        }
                        // A fact: what it is
                        Text {
                            Layout.fillWidth: true
                            visible: !!sideCol.fact
                            wrapMode: Text.Wrap
                            text: "A fact LocoBrain remembers for this project. It goes into chats when it bears on the question. Edit or forget it on the project page."
                            color: page.theme.textSecondary; font.family: page.theme.font; font.pixelSize: 12
                        }
                    }
                }
            }
        }
    }
}
