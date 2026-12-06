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
    property string page: "home"            // home | project | chat | settings
    property string selectedProjectId: ""
    readonly property var currentProject: {
        for (let i = 0; i < projects.length; i++)
            if (projects[i].id === selectedProjectId) return projects[i]
        return null
    }

    // ── Chats (1.4) ──────────────────────────────────────────────────────────
    property var conversations: []          // the open project's chats, newest activity first
    property var conversation: null         // the open chat: {id, projectId, title, createdAt, …}
    // The open chat's messages. Roles: messageId, role, content, model,
    // status (complete | streaming | stopped | error), error, createdAt.
    readonly property ListModel messages: ListModel {}
    // The one answer being written (it may be in a chat that isn't open).
    property string streamingMessageId: ""
    property string streamingConversationId: ""
    readonly property bool answering: streamingMessageId !== ""
    property double lastSaveAt: 0

    readonly property GatewayClient client: GatewayClient {}

    // ── AI Gateway ───────────────────────────────────────────────────────────
    property string gateway: "checking"     // checking | found | missing
    property var models: []                 // local models only: [{id, name, connectorName}]
    property string gatewayDefaultModel: "" // AI Gateway's default, if it is local

    // The model a chat in this project uses: the project's own, else AI
    // Gateway's default, else the first local model.
    function hasModel(id) {
        for (let i = 0; i < models.length; i++) if (models[i].id === id) return true
        return false
    }
    function modelInfo(id) {
        for (let i = 0; i < models.length; i++) if (models[i].id === id) return models[i]
        return null
    }
    function modelFor(project) {
        if (project && project.defaultModel && hasModel(project.defaultModel)) return project.defaultModel
        if (gatewayDefaultModel && hasModel(gatewayDefaultModel)) return gatewayDefaultModel
        return models.length ? models[0].id : ""
    }
    readonly property string chatModel: modelFor(currentProject)
    // Why chatting isn't possible right now ("" = it is).
    readonly property string chatBlocker: gateway === "checking" ? "Checking AI Gateway…"
        : gateway === "missing" ? "AI Gateway isn't running. Install it from the Basecamp catalog to chat."
        : !models.length ? "No local model yet. Connect Ollama in AI Gateway → Connectors."
        : ""
    readonly property string gatewayLine: gateway === "found"
        ? (models.length ? "Ready · " + models.length + " local model" + (models.length === 1 ? "" : "s")
                         : "No local model yet")
        : gateway === "missing" ? "Not found" : "Checking…"

    signal notice(string text, bool isError)

    // ── Helpers ──────────────────────────────────────────────────────────────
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

    // A call whose failure the user doesn't need to hear about.
    function quiet(pending, onOk) { call(pending, onOk, function () {}) }

    // ── Projects ─────────────────────────────────────────────────────────────
    function openProject(id) {
        leaveChat()
        if (selectedProjectId !== id) conversations = []
        selectedProjectId = id
        page = "project"
        refreshConversations()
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
        if (conversation && conversation.projectId === id) { conversation = null; messages.clear() }
        if (answering && conversations.some(function (c) { return c.id === store.streamingConversationId })) client.stop()
        call(backend.deleteProject(id), function () {
            if (store.selectedProjectId === id) { store.selectedProjectId = ""; store.conversations = []; store.page = "home" }
            store.notice("Project deleted", false)
        })
    }

    function loadConversations(projectId, done) {
        if (!ready || !projectId) { done([]); return }
        call(backend.listConversations(projectId), function (v) { done(v.conversations || []) },
             function () { done([]) })
    }

    function refreshConversations() {
        var pid = selectedProjectId
        loadConversations(pid, function (list) { if (store.selectedProjectId === pid) store.conversations = list })
    }

    // ── Chats ────────────────────────────────────────────────────────────────
    function messageFields(m) {
        return { messageId: String(m.id), role: String(m.role), content: String(m.content || ""),
                 model: m.model ? String(m.model) : "", status: String(m.status || "complete"),
                 error: m.error ? String(m.error) : "", createdAt: Number(m.createdAt || 0) }
    }
    function indexOfMessage(id) {
        for (let i = 0; i < messages.count; i++) if (messages.get(i).messageId === id) return i
        return -1
    }
    function setMessage(id, fields) {
        var i = indexOfMessage(id)
        if (i < 0) return
        for (let k in fields) messages.setProperty(i, k, fields[k])
    }

    // A chat made with New chat and left without a message (or a name) is
    // removed, so New chat doesn't leave empty chats behind. Only that one:
    // other empty chats are the user's to keep.
    property string freshChatId: ""
    function leaveChat() {
        var c = conversation
        if (c && c.id === freshChatId && messages.count === 0 && !c.title && streamingConversationId !== c.id)
            quiet(backend.deleteConversation(c.id), function () { store.refreshConversations() })
        freshChatId = ""
        conversation = null
        messages.clear()
    }

    function openChat(id, fresh) {
        if (!ready || !id) return
        if (conversation && conversation.id === id) { page = "chat"; return }
        leaveChat()
        call(backend.listMessages(id), function (v) {
            store.conversation = v.conversation
            store.freshChatId = fresh ? id : ""
            store.selectedProjectId = v.conversation.projectId
            store.messages.clear()
            var list = v.messages || []
            for (let i = 0; i < list.length; i++) {
                const f = store.messageFields(list[i])
                // The answer being written is newer here than in the database.
                if (f.messageId === store.streamingMessageId) f.content = store.client.text
                store.messages.append(f)
            }
            store.page = "chat"
        })
    }

    // A new chat in the open project, or in the most recently active one
    // when none is open (e.g. from Settings).
    function newChat() {
        var p = currentProject || (projects.length ? projects[0] : null)
        if (!ready || !p) return
        if (!currentProject) selectedProjectId = p.id
        // Already on an empty chat in this project: stay there.
        if (page === "chat" && conversation && conversation.projectId === p.id && messages.count === 0) return
        call(backend.createConversation(p.id), function (v) {
            store.refreshConversations()
            store.openChat(v.conversation.id, true)
        })
    }

    function renameChat(id, title, done) {
        call(backend.renameConversation(id, title), function (v) {
            if (store.conversation && store.conversation.id === id) store.conversation = v.conversation
            store.refreshConversations()
            store.notice("Chat renamed", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }

    function deleteChat(id) {
        if (streamingConversationId === id) client.stop()
        call(backend.deleteConversation(id), function () {
            if (store.conversation && store.conversation.id === id) {
                store.conversation = null
                store.messages.clear()
                if (store.page === "chat") store.page = "project"
            }
            store.refreshConversations()
            store.notice("Chat deleted", false)
        })
    }

    // Sends a message in the open chat. done(ok) lets the composer keep the
    // text if it couldn't be sent.
    function send(text, done) {
        var c = conversation
        if (!ready || !c || answering || chatBlocker || !String(text).trim()) { if (done) done(false); return }
        var model = chatModel
        call(backend.startTurn(c.id, text, model), function (v) {
            if (store.conversation && store.conversation.id === c.id) {
                store.conversation = v.conversation
                store.messages.append(store.messageFields(v.userMessage))
                store.messages.append(store.messageFields(v.assistantMessage))
            }
            store.runAnswer(v.assistantMessage.id, c.id, v.prompt, model)
            store.refreshConversations()
            if (done) done(true)
        }, function (err) { store.notice(err, true); if (done) done(false) })
    }

    // Writes a new answer to the chat's last question, replacing the old one.
    function retry(messageId) {
        if (!ready || answering || chatBlocker) return
        var c = conversation
        var model = chatModel
        call(backend.retryTurn(messageId, model), function (v) {
            var i = store.indexOfMessage(messageId)
            if (i >= 0) store.messages.set(i, store.messageFields(v.assistantMessage))
            store.runAnswer(v.assistantMessage.id, c ? c.id : "", v.prompt, model)
        })
    }

    function stop() { client.stop() }

    // Runs the answer in AI Gateway, showing it as it arrives and saving it
    // every 1.5 s while it streams and once when it ends.
    function runAnswer(messageId, conversationId, prompt, model) {
        streamingMessageId = messageId
        streamingConversationId = conversationId
        lastSaveAt = Date.now()
        var started = client.start(model, prompt, function (text) {
            store.setMessage(messageId, { content: text })
            if (Date.now() - store.lastSaveAt > 1500) {
                store.lastSaveAt = Date.now()
                store.quiet(store.backend.saveReply(messageId, text, "streaming", "", ""))
            }
        }, function (state, text, usedModel, error) {
            var status = state === "done" ? "complete" : state === "cancelled" ? "stopped" : "error"
            var err = status === "error" ? (error || "The model couldn't answer") : ""
            store.setMessage(messageId, { content: text, status: status, error: err, model: usedModel || model })
            store.streamingMessageId = ""
            store.streamingConversationId = ""
            store.call(store.backend.saveReply(messageId, text, status, usedModel || "", err),
                       function () { store.refreshConversations() },
                       function (e) { store.notice("Couldn't save the answer: " + e, true) })
        })
        if (!started) {
            // Can't happen while `answering` guards send/retry; never leave a
            // placeholder streaming forever if it does.
            streamingMessageId = ""; streamingConversationId = ""
            setMessage(messageId, { status: "error", error: "Another answer is still being written" })
            quiet(backend.saveReply(messageId, "", "error", "", "Another answer is still being written"))
        }
    }

    // Opens the most recent project on start, and leaves a deleted one.
    onProjectsChanged: {
        if (selectedProjectId && !currentProject) { selectedProjectId = ""; conversations = []; if (page === "project" || page === "chat") page = "home" }
        if (!selectedProjectId && page === "home" && projects.length) openProject(projects[0].id)
    }

    // ── AI Gateway ───────────────────────────────────────────────────────────
    // Calls ai_gateway_core directly, as AI Gateway's own view does. Only a
    // JSON answer counts; LocoBrain lists LOCAL models only (privacy "local"),
    // and every chat asks for minPrivacy "local" (docs/DEVELOPMENT.md §3).
    // Calls AI Gateway's core; done(answer) gets "" if the call throws.
    function gatewayCall(method, args, done) {
        if (typeof logos === "undefined" || !logos) { Qt.callLater(function () { done("") }); return }
        if (typeof logos.callModuleAsync === "function") {
            try { logos.callModuleAsync("ai_gateway_core", method, args, done, 8000) }
            catch (e) { Qt.callLater(function () { done("") }) }
        } else {
            try { const r = logos.callModule("ai_gateway_core", method, args); Qt.callLater(function () { done(r) }) }
            catch (e2) { Qt.callLater(function () { done("") }) }
        }
    }

    // If models() never answers, don't stay on "Checking…" for good.
    readonly property Timer checkWatchdog: Timer {
        interval: 10000
        onTriggered: if (store.gateway === "checking") {
            store.gateway = "missing"; store.models = []; store.gatewayDiag = "no answer within 10 s"
        }
    }

    // What AI Gateway last answered to models(), for Settings: helps tell
    // "not installed" from "installed, no providers" from "answered oddly".
    property string gatewayDiag: ""
    function describeAnswer(r) {
        if (r === undefined || r === null || r === "") return "no answer"
        var t = typeof r === "object" ? JSON.stringify(r) : String(r)
        return (typeof r) + ": " + (t.length > 160 ? t.substring(0, 160) + "…" : t)
    }

    onReadyChanged: if (ready && selectedProjectId) refreshConversations()

    function checkGateway() {
        gateway = "checking"
        checkWatchdog.restart()
        gatewayCall("settings", [], function (r) {
            var v = store.parse(r)
            store.gatewayDefaultModel = v && v.defaultModel ? String(v.defaultModel) : ""
        })
        gatewayCall("models", [], function (r) {
            store.checkWatchdog.stop()
            store.gatewayDiag = store.describeAnswer(r)
            var v = store.parse(r)
            // Any JSON answer means AI Gateway is there. The list may come bare
            // or wrapped ({models: […]}); an error object means "there, no models".
            if (v === null) { store.gateway = "missing"; store.models = []; return }
            if (!Array.isArray(v)) v = Array.isArray(v.models) ? v.models : []
            var local = []
            for (let i = 0; i < v.length; i++)
                if (v[i] && v[i].privacy === "local") local.push({ id: String(v[i].id), name: String(v[i].name || v[i].id), connectorName: String(v[i].connectorName || "") })
            store.models = local
            store.gateway = "found"
        })
    }
}
