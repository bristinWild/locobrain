// LocoBrain: milestone 1.1 skeleton view.
//
// Proves the three connections Phase 1 depends on:
//   1. Basecamp loads LocoBrain's view.
//   2. The view reaches its C++ backend (replica of src/locobrain.rep).
//   3. The view can reach AI Gateway's core (logos.callModuleAsync).
// The real screens (docs/DEVELOPMENT.md §6, approved design) replace this
// card from milestone 1.3.

import QtQuick
import QtQuick.Layouts

Item {
    id: root

    // ── Backend ───────────────────────────────────────────────────────────────
    readonly property var backend: logos.module("locobrain")
    property bool ready: false
    property var hello: null                 // the parsed answer of backend.hello()
    property string helloError: ""

    // ── AI Gateway ────────────────────────────────────────────────────────────
    property string gateway: "checking"      // checking | found | missing
    property string gatewayVersion: ""

    // ── Approved design tokens (docs/DEVELOPMENT.md §6) ──────────────────────
    readonly property color cSidebar: "#F6F6F6"
    readonly property color cCard: "#FFFFFF"
    readonly property color cBorder: "#ECECEC"
    readonly property color cText: "#111111"
    readonly property color cSecondary: "#6B6B6B"
    readonly property color cAccent: "#0E8443"
    readonly property color cWarn: "#8A4B00"

    function parse(raw) {
        var s = String(raw === undefined || raw === null ? "" : raw).trim()
        if (s.charAt(0) !== "{" && s.charAt(0) !== "[") return null
        try { return JSON.parse(s) } catch (e) { return null }
    }

    function sayHello() {
        if (!root.ready || !root.backend) return
        logos.watch(root.backend.hello(),
                    function (json) { root.hello = root.parse(json); root.helloError = root.hello ? "" : "unreadable answer" },
                    function (err) { root.helloError = String(err) })
    }

    // Any answer from ai_gateway_core.about() means the core is installed and running.
    function checkGateway() {
        root.gateway = "checking"
        // Only a real JSON answer counts: an empty reply, an error string or
        // {"ok": false, ...} means the core isn't there (e.g. under `nix run`,
        // where AI Gateway isn't installed).
        var done = function (r) {
            var v = root.parse(r)
            var ok = v !== null && !(v.ok === false || v.error)
            root.gateway = ok ? "found" : "missing"
            root.gatewayVersion = ok && v.version ? String(v.version) : ""
        }
        if (typeof logos.callModuleAsync === "function") {
            try { logos.callModuleAsync("ai_gateway_core", "about", [], done, 5000) } catch (e) { done("") }
        } else {
            try { done(logos.callModule("ai_gateway_core", "about", [])) } catch (e) { done("") }
        }
    }

    onReadyChanged: sayHello()

    Connections {
        target: logos
        ignoreUnknownSignals: true
        function onViewModuleReadyChanged(moduleName, isReady) {
            if (moduleName === "locobrain") root.ready = isReady && root.backend !== null
        }
    }

    Component.onCompleted: {
        root.ready = root.backend !== null && logos.isViewModuleReady("locobrain")
        root.checkGateway()
    }

    // ── View ──────────────────────────────────────────────────────────────────
    Rectangle {
        anchors.fill: parent
        color: root.cSidebar

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 440)
            height: card.implicitHeight + 48
            radius: 18
            color: root.cCard
            border.color: root.cBorder

            ColumnLayout {
                id: card
                anchors.fill: parent
                anchors.margins: 24
                spacing: 16

                RowLayout {
                    spacing: 12
                    Rectangle {
                        width: 40; height: 40; radius: 12; color: root.cText
                        Text { anchors.centerIn: parent; text: "+"; color: root.cAccent; font.pixelSize: 24; font.bold: true }
                    }
                    ColumnLayout {
                        spacing: 0
                        Text { text: "LocoBrain"; color: root.cText; font.pixelSize: 20; font.weight: Font.DemiBold }
                        Text {
                            textFormat: Text.PlainText
                            text: root.backend && root.backend.appVersion ? "Version " + root.backend.appVersion : "Version …"
                            color: root.cSecondary; font.pixelSize: 13
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: root.cBorder }

                // One status row per connection.
                Repeater {
                    model: [
                        { label: "Backend",
                          ok: !!(root.hello && root.hello.ok && root.hello.ready),
                          text: root.helloError ? root.helloError
                                : root.hello ? String(root.hello.status)
                                : root.ready ? "Connecting…" : "Waiting for Basecamp…" },
                        { label: "AI Gateway",
                          ok: root.gateway === "found",
                          text: root.gateway === "found" ? "Connected" + (root.gatewayVersion ? " · core " + root.gatewayVersion : "")
                                : root.gateway === "missing" ? "Not found: install AI Gateway"
                                : "Checking…" }
                    ]
                    delegate: RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Rectangle { width: 8; height: 8; radius: 4; color: modelData.ok ? root.cAccent : root.cWarn }
                        Text { text: modelData.label; color: root.cText; font.pixelSize: 14; font.weight: Font.Medium; Layout.preferredWidth: 96 }
                        Text { textFormat: Text.PlainText; text: modelData.text; color: root.cSecondary; font.pixelSize: 14; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                }

                Rectangle {
                    Layout.alignment: Qt.AlignLeft
                    implicitWidth: againLabel.implicitWidth + 32
                    implicitHeight: 36
                    radius: 18
                    color: root.cText
                    Text { id: againLabel; anchors.centerIn: parent; text: "Check again"; color: "#FFFFFF"; font.pixelSize: 13; font.weight: Font.Medium }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.sayHello(); root.checkGateway() } }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "Milestone 1.1 skeleton. Everything stays on this device."
                    color: root.cSecondary; font.pixelSize: 12
                }
            }
        }
    }
}
