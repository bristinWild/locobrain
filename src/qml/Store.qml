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
    // checking  first check not answered yet
    // missing   no answer: AI Gateway isn't installed, or its engine isn't running
    // noModels  AI Gateway answers but has no provider (no models at all)
    // noLocal   it has models, but none run on this device
    // ready     at least one local model
    property string gateway: "checking"
    property var models: []                 // local models only: [{id, name, connectorName}]
    property int remoteModelCount: 0        // models LocoBrain won't use (not local)
    property int connectorCount: -1         // providers set up in AI Gateway (-1 = unknown)
    property double lastRefreshAt: 0        // last refreshModels() we asked for
    property string gatewayDefaultModel: "" // AI Gateway's own default
    readonly property bool gatewayReady: gateway === "ready"
    readonly property string defaultModel: backend ? backend.defaultModel : ""
    readonly property string themeMode: backend ? backend.theme : "light"
    function chooseTheme(mode) { call(backend.chooseTheme(mode), function () {}) }

    function hasModel(id) {
        for (let i = 0; i < models.length; i++) if (models[i].id === id) return true
        return false
    }
    function modelInfo(id) {
        for (let i = 0; i < models.length; i++) if (models[i].id === id) return models[i]
        return null
    }
    // The model a chat uses: the project's own, else LocoBrain's default,
    // else AI Gateway's default (if local), else the first local model.
    function modelFor(project) {
        if (project && project.defaultModel && hasModel(project.defaultModel)) return project.defaultModel
        if (defaultModel && hasModel(defaultModel)) return defaultModel
        if (gatewayDefaultModel && hasModel(gatewayDefaultModel)) return gatewayDefaultModel
        return models.length ? models[0].id : ""
    }
    readonly property string chatModel: modelFor(currentProject)
    // A model someone chose that isn't available now ("" = none).
    readonly property string missingModel: !gatewayReady ? ""
        : currentProject && currentProject.defaultModel && !hasModel(currentProject.defaultModel) ? currentProject.defaultModel
        : defaultModel && !hasModel(defaultModel) ? defaultModel : ""

    // Why chatting isn't possible right now ("" = it is).
    readonly property string chatBlocker: gateway === "checking" ? "Checking AI Gateway…"
        : gateway === "missing" ? "AI Gateway isn't running. Open AI Gateway from Basecamp's sidebar once, or install it from Discover Applications."
        : gateway === "noModels" && connectorCount > 0 ? "AI Gateway has a provider set up but sees no model. Make sure Ollama is running and has a model."
        : gateway === "noModels" ? "AI Gateway has no model yet. Add Ollama in AI Gateway → Connectors."
        : gateway === "noLocal" ? "AI Gateway only has remote models. LocoBrain uses models on this device: add Ollama in AI Gateway → Connectors."
        : ""
    readonly property string gatewayLine: gateway === "ready"
        ? "Ready · " + models.length + " local model" + (models.length === 1 ? "" : "s")
        : gateway === "noModels" ? (connectorCount > 0 ? "Provider not answering" : "No model yet")
        : gateway === "noLocal" ? "No local model"
        : gateway === "missing" ? "Not running" : "Checking…"

    function chooseDefaultModel(id) {
        call(backend.chooseDefaultModel(id), function () {
            store.notice(id ? "Default model: " + id : "Default model: AI Gateway's choice", false)
        })
    }

    // A chat error from AI Gateway, in words that say what to do. The raw
    // text stays saved with the message and is shown under this.
    function friendlyError(raw) {
        var e = String(raw || "")
        var low = e.toLowerCase()
        if (!e) return "Something went wrong."
        if (/ai gateway isn.t running/.test(low))
            return "AI Gateway isn't running. Click AI Gateway in Basecamp's sidebar to start it, then press Retry."
        if (/connection refused|couldn.t connect|could not connect|failed to connect|econnrefused|unreachable|timed out|timeout|network error|host not found|connection reset/.test(low))
            return "Couldn't reach the model runtime. Make sure Ollama is running, then press Retry."
        if (/model/.test(low) && /not found|no such|unknown|try pulling|pull/.test(low))
            return "This model isn't available in Ollama. Pull it again or pick another model, then press Retry."
        if (/privacy|no model|no connector|no provider|no route|no available/.test(low))
            return "No model on this device is available in AI Gateway right now. Open setup to connect one."
        if (/lost contact|didn.t answer|not running/.test(low))
            return "AI Gateway stopped answering. Open AI Gateway, then press Retry."
        return "Couldn't get an answer: " + e
    }

    // Setup: shown once per session when the first check finds AI Gateway
    // not ready, and any time from the sidebar's AI Gateway card.
    property bool setupDismissed: false
    property bool firstCheckDone: false
    function openSetup() { leaveChat(); page = "setup" }
    function finishSetup() {
        setupDismissed = true
        if (projects.length) {
            if (!currentProject) selectedProjectId = projects[0].id
            newChat()
        } else page = "home"
    }
    function lookAround() {
        setupDismissed = true
        if (currentProject) openProject(currentProject.id)
        else if (projects.length) openProject(projects[0].id)
        else page = "home"
    }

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

    // Basecamp answers for a module that isn't running with its own notice,
    // e.g. {"error": "timeout", "method": "models", "module": "ai_gateway_core"}.
    // That is not AI Gateway talking.
    function isHostError(v) {
        return v !== null && typeof v === "object" && !Array.isArray(v)
            && typeof v.error === "string" && v.module !== undefined && v.ok === undefined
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

    // If models() never answers, don't stay "Checking…" for good.
    readonly property Timer checkWatchdog: Timer {
        interval: 10000
        onTriggered: if (store.checkInFlight) {
            store.checkInFlight = false
            store.gatewayDiag = "no answer within 10 s"
            store.applyGatewayState("missing", [], 0)
        }
    }

    // Re-check on its own: every 5 s until AI Gateway is ready (so opening
    // AI Gateway or adding Ollama is picked up without a click), then every
    // minute, and whenever AI Gateway says its models changed.
    readonly property Timer recheck: Timer {
        interval: store.gatewayReady ? 60000 : 5000
        repeat: true
        running: store.firstCheckDone
        onTriggered: store.checkGateway(false)
    }
    property Connections gatewayEvents: Connections {
        target: (typeof logos !== "undefined") ? logos : null
        ignoreUnknownSignals: true
        function onModuleEventReceived(module, event, data) {
            if (module === "ai_gateway_core" && event === "modelsChanged") store.checkGateway(false)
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

    property bool checkInFlight: false
    // manual: a button press, shows "Checking…" while it runs. Background
    // checks change nothing on screen until the answer differs.
    function checkGateway(manual) {
        if (checkInFlight) return
        checkInFlight = true
        if (manual) gateway = "checking"
        checkWatchdog.restart()
        gatewayCall("settings", [], function (r) {
            var v = store.parse(r)
            store.gatewayDefaultModel = v && v.defaultModel ? String(v.defaultModel) : ""
        })
        gatewayCall("models", [], function (r) {
            if (!store.checkInFlight) return      // the watchdog already gave up
            store.checkInFlight = false
            store.checkWatchdog.stop()
            store.gatewayDiag = store.describeAnswer(r)
            var v = store.parse(r)
            // Any JSON answer means AI Gateway is there. The list may come bare
            // or wrapped ({models: […]}); an error object means "there, no models".
            if (v === null || store.isHostError(v)) { store.applyGatewayState("missing", [], 0); return }
            if (!Array.isArray(v)) v = Array.isArray(v.models) ? v.models : []
            var local = [], remote = 0
            for (let i = 0; i < v.length; i++) {
                if (!v[i]) continue
                if (v[i].privacy === "local") local.push({ id: String(v[i].id), name: String(v[i].name || v[i].id), connectorName: String(v[i].connectorName || "") })
                else remote++
            }
            store.applyGatewayState(local.length ? "ready" : remote ? "noLocal" : "noModels", local, remote)
            // AI Gateway fills its model list from its providers when its own
            // app asks (refreshModels). Until then models() can be empty even
            // with Ollama set up and running, so ask for that ourselves, at
            // most every 20 s; modelsChanged or the next check picks it up.
            if (!local.length && Date.now() - store.lastRefreshAt > 20000) {  // (only reached when AI Gateway answered)
                store.lastRefreshAt = Date.now()
                store.gatewayCall("refreshModels", [], function () { Qt.callLater(function () { store.checkGateway(false) }) })
            }
        })
        gatewayCall("connectors", [], function (r) {
            var v = store.parse(r)
            if (v === null || store.isHostError(v)) { store.connectorCount = -1; return }
            if (!Array.isArray(v)) v = Array.isArray(v.connectors) ? v.connectors : []
            store.connectorCount = v.length
        })
    }

    function sameModels(a, b) {
        if (a.length !== b.length) return false
        for (let i = 0; i < a.length; i++) if (a[i].id !== b[i].id || a[i].connectorName !== b[i].connectorName) return false
        return true
    }
    function applyGatewayState(state, local, remote) {
        var was = gateway, first = !firstCheckDone
        if (!sameModels(models, local)) models = local
        remoteModelCount = remote
        gateway = state
        firstCheckDone = true
        if (first && state !== "ready" && !setupDismissed && (page === "home" || page === "project")) openSetup()
        if (!first && was !== "ready" && was !== "checking" && state === "ready")
            notice("AI Gateway connected · " + local.length + " local model" + (local.length === 1 ? "" : "s"), false)
    }
}
