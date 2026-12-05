// LocoBrain's view-side data layer.
//
// Reads the backend replica's properties, calls its SLOTs, and checks AI
// Gateway. Screens bind to this object and never call the backend directly.
//
// Every backend SLOT returns JSON: {"ok": true, ...} or {"ok": false, "error"}.
import QtQuick

QtObject {
    id: store

    // ── Wiring (set by Main.qml) ──────────────────────────────────────────────
    property var backend: null
    property bool viewReady: false          // the replica is connected

    // ── Backend state ────────────────────────────────────────────────────────
    readonly property bool ready: viewReady && backend !== null && !!backend.ready
    readonly property string status: backend ? String(backend.status || "") : ""
    readonly property string appVersion: backend ? String(backend.appVersion || "") : ""
    readonly property string dataPath: backend ? String(backend.dataPath || "") : ""
    readonly property var projects: {
        var v = parse(backend ? backend.projectsJson : "[]")
        return Array.isArray(v) ? v : []
    }

    // ── Navigation ───────────────────────────────────────────────────────────
    property string page: "home"            // home | project | settings
    property string selectedProjectId: ""
    readonly property var currentProject: {
        for (var i = 0; i < projects.length; i++)
            if (projects[i].id === selectedProjectId) return projects[i]
        return null
    }

    // ── AI Gateway ───────────────────────────────────────────────────────────
    property string gateway: "checking"     // checking | found | missing
    property var models: []                 // local models only: [{id, name, connectorName}]
    readonly property string gatewayLine: gateway === "found"
        ? (models.length ? "Ready · " + models.length + " local model" + (models.length === 1 ? "" : "s")
                         : "No local model yet")
        : gateway === "missing" ? "Not found" : "Checking…"

    signal notice(string text, bool isError)

    // ── Helpers ──────────────────────────────────────────────────────────────
    function parse(raw) {
        var s = String(raw === undefined || raw === null ? "" : raw).trim()
        if (s.charAt(0) !== "{" && s.charAt(0) !== "[") return null
        try { return JSON.parse(s) } catch (e) { return null }
    }

    // Runs a backend SLOT call (a pending reply) and hands the parsed answer
    // to onOk, or an error text to onErr (default: a toast).
    function call(pending, onOk, onErr) {
        var fail = function (msg) {
            if (onErr) onErr(msg)
            else store.notice(msg || "Something went wrong", true)
        }
        logos.watch(pending, function (json) {
            var v = store.parse(json)
            if (!v) fail("LocoBrain's backend sent an unreadable answer")
            else if (v.ok === false) fail(String(v.error || "Something went wrong"))
            else if (onOk) onOk(v)
        }, function (err) { fail(String(err)) })
    }

    // ── Projects ─────────────────────────────────────────────────────────────
    function openProject(id) {
        selectedProjectId = id
        page = "project"
    }

    function createProject(name, done) {
        if (!ready) return
        call(backend.createProject(name), function (v) {
            store.openProject(v.project.id)
            store.notice("Project created", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }

    function renameProject(id, name, done) {
        call(backend.renameProject(id, name), function () {
            store.notice("Project renamed", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }

    function setInstructions(id, text, done) {
        call(backend.setProjectInstructions(id, text), function () {
            store.notice("Instructions saved", false)
            if (done) done(true)
        })
    }

    function setModel(id, model) {
        call(backend.setProjectModel(id, model), function () {
            store.notice(model ? "Model set to " + model : "Using the default model", false)
        })
    }

    function deleteProject(id) {
        call(backend.deleteProject(id), function () {
            if (store.selectedProjectId === id) { store.selectedProjectId = ""; store.page = "home" }
            store.notice("Project deleted", false)
        })
    }

    function loadConversations(projectId, done) {
        if (!ready || !projectId) { done([]); return }
        call(backend.listConversations(projectId), function (v) { done(v.conversations || []) },
             function () { done([]) })
    }

    // Opens the most recent project on start, and leaves a deleted one.
    onProjectsChanged: {
        if (selectedProjectId && !currentProject) { selectedProjectId = ""; if (page === "project") page = "home" }
        if (!selectedProjectId && page === "home" && projects.length) openProject(projects[0].id)
    }

    // ── AI Gateway ───────────────────────────────────────────────────────────
    // Calls ai_gateway_core directly, as AI Gateway's own view does. Only a
    // JSON answer counts; LocoBrain lists LOCAL models only (privacy "local"),
    // and every chat asks for minPrivacy "local" (docs/DEVELOPMENT.md §3).
    function gatewayCall(method, args, done) {
        if (typeof logos.callModuleAsync === "function") {
            try { logos.callModuleAsync("ai_gateway_core", method, args, done, 8000) } catch (e) { done("") }
        } else {
            try { done(logos.callModule("ai_gateway_core", method, args)) } catch (e) { done("") }
        }
    }

    function checkGateway() {
        gateway = "checking"
        gatewayCall("models", [], function (r) {
            var v = store.parse(r)
            if (!Array.isArray(v)) { store.gateway = "missing"; store.models = []; return }
            var local = []
            for (var i = 0; i < v.length; i++)
                if (v[i] && v[i].privacy === "local") local.push({ id: String(v[i].id), name: String(v[i].name || v[i].id), connectorName: String(v[i].connectorName || "") })
            store.models = local
            store.gateway = "found"
        })
    }
}
