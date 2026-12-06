// LocoBrain's Model client: the only code that talks to a model.
//
// Runs one answer at a time through AI Gateway's core (docs/DEVELOPMENT.md §3):
//   chat("locobrain", {model, messages, minPrivacy: "local"}) -> {jobId, watchId}
//   job(jobId) -> {state, text, model, error}, polled every 400 ms and on each
//   jobUpdate event for our watchId (events carry no text).
// "minPrivacy": "local" is always sent, so AI Gateway can only route the
// request to a model on this device, whatever providers the user configured.
//
// start() takes two callbacks:
//   onText(text)                          the whole answer so far, as it grows
//   onEnd(state, text, model, error)      state: "done" | "cancelled" | "error"
import QtQuick

QtObject {
    id: client

    property string caller: "locobrain"
    property string jobId: ""
    property string watchId: ""
    property string text: ""
    property bool starting: false
    readonly property bool running: starting || jobId !== ""

    property bool stopRequested: false
    property int misses: 0                  // failed polls in a row
    property bool polling: false
    property double pollSentAt: 0
    property var textCallback: null
    property var endCallback: null

    // Answers arrive as JSON text, an already-parsed value, or (from
    // Basecamp 0.4.1's QML bridge) JSON text encoded once more as a JSON
    // string: "\"[{…}]\"". Unwrap up to two string layers.
    function parse(raw) {
        var v = raw
        for (let layer = 0; layer < 3; layer++) {
            if (v !== null && typeof v === "object") return v
            const s = String(v === undefined || v === null ? "" : v).trim()
            const c = s.charAt(0)
            if (c !== "{" && c !== "[" && c !== "\"") return null
            try { v = JSON.parse(s) } catch (e) { return null }
            if (typeof v !== "string") return (v !== null && typeof v === "object") ? v : null
        }
        return null
    }

    function call(method, args, done, timeoutMs) {
        var answered = false
        var once = function (r) { if (answered) return; answered = true; done(r) }
        if (typeof logos === "undefined" || !logos) { Qt.callLater(function () { once("") }); return }
        if (typeof logos.callModuleAsync === "function") {
            try { logos.callModuleAsync("ai_gateway_core", method, args, once, timeoutMs) }
            catch (e) { Qt.callLater(function () { once("") }) }
            return
        }
        Qt.callLater(function () { try { once(logos.callModule("ai_gateway_core", method, args)) } catch (e) { once("") } })
    }

    // Basecamp's own notice for a module that isn't running (see Store.qml).
    function isHostError(v) {
        return v !== null && typeof v === "object" && !Array.isArray(v)
            && typeof v.error === "string" && v.module !== undefined && v.ok === undefined
    }

    // Starts an answer. `messages` is [{role, content}] (from the backend's
    // startTurn). Returns false if an answer is already running.
    function start(model, messages, onText, onEnd) {
        if (running) return false
        text = ""; misses = 0; polling = false; stopRequested = false
        textCallback = onText; endCallback = onEnd
        starting = true
        var req = { messages: messages, minPrivacy: "local" }
        if (model) req.model = model
        call("chat", [caller, JSON.stringify(req)], function (r) {
            client.starting = false
            var v = client.parse(r)
            if (!v || client.isHostError(v)) { client.finish("error", "", "", "AI Gateway isn't running"); return }
            if (v.ok === false || !v.jobId) { client.finish("error", "", "", String(v.error || "AI Gateway couldn't start the answer")); return }
            client.jobId = String(v.jobId)
            client.watchId = String(v.watchId || "")
            if (client.stopRequested) { client.stop(); return }
            client.poll()
        }, 20000)
        return true
    }

    // Stops the running answer; what arrived so far is kept.
    function stop() {
        if (starting && !jobId) { stopRequested = true; return }
        if (!jobId) return
        call("cancel", [jobId], function () {}, 8000)
        finish("cancelled", text, "", "")
    }

    function finish(state, finalText, model, error) {
        var cb = endCallback
        jobId = ""; watchId = ""; starting = false; polling = false
        textCallback = null; endCallback = null
        if (cb) cb(state, finalText, model || "", error || "")
    }

    function poll() {
        if (!jobId) return
        // A call that never answered must not block polling for good.
        if (polling && Date.now() - pollSentAt < 10000) return
        polling = true
        pollSentAt = Date.now()
        var id = jobId
        call("job", [id], function (r) {
            if (id !== client.jobId) return       // stopped or replaced meanwhile
            client.polling = false
            var v = client.parse(r)
            if (!v || v.ok === false || client.isHostError(v)) {
                if (++client.misses >= 8)
                    client.finish("error", client.text, "", v && v.error ? String(v.error) : "Lost contact with AI Gateway")
                return
            }
            client.misses = 0
            var t = String(v.text || "")
            var state = String(v.state || "running")
            // Two polls can cross (an event polls at once): never go backwards.
            if (state === "running" && t.length < client.text.length) return
            if (t !== client.text) {
                client.text = t
                if (client.textCallback) client.textCallback(t)
            }
            if (state === "done") client.finish("done", t, String(v.model || ""), "")
            else if (state === "error") client.finish("error", t, String(v.model || ""), String(v.error || "The model couldn't answer"))
            else if (state === "cancelled") client.finish("cancelled", t, String(v.model || ""), "")
        }, 8000)
    }

    property Timer poller: Timer {
        interval: 400
        repeat: true
        running: client.jobId !== ""
        onTriggered: client.poll()
    }

    // AI Gateway announces job changes to every module; it says only "this
    // watch changed", so we poll at once. (May not reach apps that don't
    // depend on ai_gateway_core: the timer covers that.)
    property Connections events: Connections {
        target: (typeof logos !== "undefined") ? logos : null
        ignoreUnknownSignals: true
        function onModuleEventReceived(module, event, data) {
            if (module !== "ai_gateway_core" || event !== "jobUpdate" || !client.watchId) return
            var args = Array.isArray(data) ? data : null
            var w = args ? args[0] : (data && (data.arg0 || data.watchId))
            if (w === client.watchId) { client.polling = false; client.poll() }
        }
    }
}
