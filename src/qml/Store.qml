// LocoBrain's view-side data layer.
//
// Reads the backend replica's properties and calls its SLOTs. Screens bind to
// this object and never call the backend directly. Since 1.7 the backend also
// runs AI Gateway (gatewayJson, streamJson): the view has no other route into
// Logos.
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
    // 2.4: the database is encrypted; locked until the passphrase is given.
    readonly property bool encrypted: viewReady && backend !== null && !!backend.encrypted
    readonly property bool locked: viewReady && backend !== null && !!backend.locked
    // 0.4.0: opened at start by the owner's passphrase file.
    readonly property bool unattended: viewReady && backend !== null && !!backend.unattended
    readonly property string dataPath: backend ? String(backend.dataPath || "") : ""
    readonly property var projects: {
        var v = parse(backend ? backend.projectsJson : "[]")
        return Array.isArray(v) ? v : []
    }

    // ── Navigation ───────────────────────────────────────────────────────────
    property string page: "home"            // home | project | chat | settings | setup | map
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
    // The answer being written, or the last one that ended, as the backend
    // reports it (1.7: the backend runs answers and saves them).
    readonly property var stream: parse(backend ? backend.streamJson : "") || ({})
    readonly property bool answering: stream.status === "streaming"
    readonly property string streamingMessageId: answering ? String(stream.messageId || "") : ""
    readonly property string streamingConversationId: answering ? String(stream.conversationId || "") : ""

    // ── AI Gateway ───────────────────────────────────────────────────────────
    // checking  first check not answered yet
    // missing   no answer: AI Gateway isn't installed, or its engine isn't running
    // noModels  AI Gateway answers but has no provider (no models at all)
    // noLocal   it has models, but none run on this device
    // ready     at least one local model
    // Kept current by the backend (1.7), which checks AI Gateway by itself.
    readonly property var gw: parse(backend ? backend.gatewayJson : "") || ({ state: "checking", models: [] })
    readonly property string gateway: String(gw.state || "checking")
    readonly property var models: gw.models || []                       // local models only: [{id, name, connectorName}]
    readonly property int remoteModelCount: gw.remoteCount || 0          // models LocoBrain won't use (not local)
    readonly property int connectorCount: gw.connectorCount === undefined ? -1 : gw.connectorCount
    readonly property string gatewayDefaultModel: String(gw.gatewayDefault || "")
    readonly property string gatewayDiag: String(gw.diag || "")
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
        // Embedding-only models (nomic-embed-text, ...) can't chat: skip them.
        for (let i = 0; i < models.length; i++)
            if (!/embed/i.test(models[i].id)) return models[i].id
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

    // ── Encryption at rest (2.4) ─────────────────────────────────────────────
    // done(ok, errorText). Passphrases are never stored or logged here.
    function unlock(pass, done) {
        call(backend.unlock(pass), function () { done(true, "") }, function (err) { done(false, err) })
    }
    function enableEncryption(pass, done) {
        call(backend.enableEncryption(pass), function () { done(true, "") }, function (err) { done(false, err) })
    }
    function changePassphrase(current, next, done) {
        call(backend.changePassphrase(current, next), function () { done(true, "") }, function (err) { done(false, err) })
    }
    function rotateOwnerKey() {
        call(backend.rotateOwnerKey(), function () { notice("New owner key written. The old one no longer works.", false) })
    }
    function lockNow() {
        call(backend.lockNow(), function () {
            projectsReset()
        })
    }
    // Forget what was on screen so nothing stays visible after locking.
    function projectsReset() {
        conversations = []; conversation = null; sources = []; facts = []; connections = []; readers = []; accessLog = []
        messages.clear()
        selectedProjectId = ""
        page = "home"
    }

    // ── Backup to Logos Storage (2.6) ────────────────────────────────────────
    readonly property var backup: parse(backend ? backend.backupJson : "") || ({ state: "checking" })
    property double lastBackupSeq: 0
    onBackupChanged: {
        var r = backup.result
        if (!r || !r.seq || r.seq <= lastBackupSeq) return
        lastBackupSeq = r.seq
        if (r.kind === "restore" && r.ok) projectsReset()
        // Automatic backups stay quiet unless they fail.
        if (r.ok && r.auto) return
        notice(String(r.message || (r.ok ? "Done" : "Something went wrong")), !r.ok)
    }
    function checkBackup() { if (ready) quiet(backend.checkBackup()) }
    function backupNow() { call(backend.backupNow(), function () {}) }
    // done(ok, errorText): ok only means the restore started; the outcome arrives as a notice.
    function restoreBackup(pass, done) {
        call(backend.restoreBackup(pass), function () { done(true, "") }, function (err) { done(false, err) })
    }
    function restoreBackupFrom(cid, pass, done) {
        call(backend.restoreBackupFrom(cid, pass), function () { done(true, "") }, function (err) { done(false, err) })
    }
    function setBackupAuto(on) { quiet(backend.setBackupAuto(on)) }
    function setBackupShare(on) { quiet(backend.setBackupShare(on)) }

    // ── Agents (3.1) and the access log (3.2) ───────────────────────────────
    // The door's state: {state: off | listening, socket, helper, helperFound, seq}
    readonly property var agents: parse(backend ? backend.agentJson : "") || ({ state: "off" })
    readonly property bool connectable: currentProject ? currentProject.privacyMode === "connectable" : false
    property var connections: []       // [{id, label, access, expiresAt, createdAt, lastUsedAt, revokedAt, active, grants: [...]}]
    property var readers: []           // 0.4.0: other projects' connections that may read this one
    property var accessLog: []         // [{id, label, action, detail, outcome, at}] newest first
    property double lastAgentSeq: 0
    // An agent did something: reload what the page shows.
    onAgentsChanged: {
        var seq = agents.seq || 0
        if (seq === lastAgentSeq) return
        lastAgentSeq = seq
        if (page === "project") { refreshAccess(); refreshConnections(); refreshFacts() }
    }
    function refreshConnections() {
        var pid = selectedProjectId
        if (!ready || !pid || !backend) { connections = []; readers = []; return }
        quiet(backend.listConnections(pid), function (v) {
            if (store.selectedProjectId !== pid) return
            store.connections = v.connections || []
            store.readers = v.readers || []
        })
    }
    function refreshAccess() {
        var pid = selectedProjectId
        if (!ready || !pid || !backend) { accessLog = []; return }
        quiet(backend.listAccess(pid), function (v) { if (store.selectedProjectId === pid) store.accessLog = v.entries || [] })
    }
    function setPrivacy(mode, done) {
        call(backend.setProjectPrivacy(selectedProjectId, mode), function () {
            store.refreshConnections(); store.refreshAccess()
            store.notice(mode === "connectable" ? "Agents can now be connected to this project" : "This project is Private again: agents are blocked", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }
    // done(ok, errorOrResult): the result has token and commands (shown once).
    function createConnection(label, access, days, done) {
        call(backend.createConnection(selectedProjectId, label, access, days), function (v) {
            store.refreshConnections()
            done(true, v)
        }, function (err) { done(false, err) })
    }
    function revokeConnection(id) { call(backend.revokeConnection(id), function () { store.refreshConnections(); store.notice("Connection revoked", false) }) }
    function grantRead(connectionId, projectId, days) {
        call(backend.grantRead(connectionId, projectId, days), function () { store.refreshConnections(); store.refreshAccess(); store.notice("It can now read that project too", false) })
    }
    function revokeGrant(connectionId, projectId) {
        call(backend.revokeGrant(connectionId, projectId), function () { store.refreshConnections(); store.notice("Reading stopped", false) })
    }
    function removeConnection(id) { call(backend.removeConnection(id), function () { store.refreshConnections() }) }
    function clearAccessLog() { call(backend.clearAccessLog(selectedProjectId), function () { store.refreshAccess(); store.notice("Activity cleared", false) }) }

    // ── Projects ─────────────────────────────────────────────────────────────
    function openProject(id) {
        leaveChat()
        if (selectedProjectId !== id) { conversations = []; sources = []; facts = []; connections = []; readers = []; accessLog = [] }
        selectedProjectId = id
        page = "project"
        refreshConversations()
        refreshSources()
        refreshFacts()
        refreshConnections()
        refreshAccess()
        // Its folders are re-checked quietly (2.3: automatic refresh).
        if (ready) quiet(backend.projectOpened(id))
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
                 error: m.error ? String(m.error) : "", createdAt: Number(m.createdAt || 0),
                 // 2.1: the memory passages the answer was given (JSON text:
                 // ListModel roles can't hold arrays of objects).
                 citations: JSON.stringify(Array.isArray(m.citations) ? m.citations : []),
                 // 2.2: "searching" while the question is matched against memory
                 phase: "" }
    }
    // The answer as the backend last announced it: startTurn's reply can
    // arrive after streamJson already said "searching" (or more), and that
    // update found no message to apply to.
    function withStream(f) {
        if (f.messageId === String(stream.messageId || "") && f.role === "assistant") {
            f.content = String(stream.content || f.content || "")
            f.status = String(stream.status || f.status)
            f.phase = String(stream.stage || "")
            if (Array.isArray(stream.citations) && stream.citations.length) f.citations = JSON.stringify(stream.citations)
        }
        return f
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
                if (f.messageId === store.streamingMessageId) {
                    f.content = String(store.stream.content || "")
                    f.phase = String(store.stream.stage || "")
                    if (Array.isArray(store.stream.citations) && store.stream.citations.length) f.citations = JSON.stringify(store.stream.citations)
                }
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

    // Sends a message in the open chat; the backend runs the answer and
    // reports it in streamJson. done(ok) lets the composer keep the text if
    // it couldn't be sent.
    function send(text, done) {
        var c = conversation
        if (!ready || !c || answering || chatBlocker || !String(text).trim()) { if (done) done(false); return }
        call(backend.startTurn(c.id, text, chatModel), function (v) {
            if (store.conversation && store.conversation.id === c.id) {
                store.conversation = v.conversation
                store.messages.append(store.messageFields(v.userMessage))
                store.messages.append(store.withStream(store.messageFields(v.assistantMessage)))
            }
            store.refreshConversations()
            if (done) done(true)
        }, function (err) { store.notice(err, true); if (done) done(false) })
    }

    // Writes a new answer to the chat's last question, replacing the old one.
    function retry(messageId) {
        if (!ready || answering || chatBlocker) return
        call(backend.retryTurn(messageId, chatModel), function (v) {
            var i = store.indexOfMessage(messageId)
            if (i >= 0) store.messages.set(i, store.withStream(store.messageFields(v.assistantMessage)))
        })
    }

    function stop() { if (ready) quiet(backend.stopAnswer()) }

    // The backend's progress on the answer being written: show it in the
    // open chat; when it ends, refresh the chat list (previews, order).
    onStreamChanged: {
        var st = stream
        if (!st.messageId) return
        var fields = { content: String(st.content || ""), status: String(st.status || "streaming"),
                       error: String(st.error || ""), model: String(st.model || ""), phase: String(st.stage || "") }
        // 2.2: the memory passages arrive with the answer, not with startTurn.
        if (Array.isArray(st.citations) && st.citations.length) fields.citations = JSON.stringify(st.citations)
        setMessage(String(st.messageId), fields)
        if (st.status !== "streaming") refreshConversations()
    }

    // The first project can open before the backend is ready: load its chats
    // once it is.
    onReadyChanged: if (ready && selectedProjectId) { refreshConversations(); refreshSources(); refreshFacts() }

    // ── AI Gateway ───────────────────────────────────────────────────────────
    // Check again: the backend shows "checking" and answers in gatewayJson.
    function checkGateway(manual) { if (ready) quiet(backend.checkGateway()) }

    // The first answer about AI Gateway opens setup if it isn't ready; a later
    // change to ready says so.
    property bool firstCheckDone: false
    property string lastGateway: "checking"
    onGatewayChanged: {
        var was = lastGateway
        lastGateway = gateway
        if (gateway === "checking") return
        if (!firstCheckDone) {
            firstCheckDone = true
            if (gateway !== "ready" && !setupDismissed && (page === "home" || page === "project")) openSetup()
            return
        }
        if (gateway === "ready" && was !== "ready" && was !== "checking")
            notice("AI Gateway connected · " + models.length + " local model" + (models.length === 1 ? "" : "s"), false)
    }

    // ── Memory (2.1) ─────────────────────────────────────────────────────────
    // The open project's notes and imported folders, newest change first:
    // [{id, kind: note | folder, title, path, bytes, status, error, files,
    //   passages, updatedAt}]
    property var sources: []
    function refreshSources() {
        var pid = selectedProjectId
        if (!ready || !pid) { sources = []; return }
        quiet(backend.listSources(pid), function (v) { if (store.selectedProjectId === pid) store.sources = v.sources || [] })
    }

    // The import running, or the last one that ended (backend.importJson):
    // {projectId, sourceId, title, state: scanning | reading | done |
    //  cancelled | error, filesTotal, filesDone, added, updated, unchanged,
    //  removed, skipped, passages, error}
    readonly property var importState: parse(backend ? backend.importJson : "") || ({})
    readonly property bool importing: importState.state === "scanning" || importState.state === "reading"
    // A quiet automatic refresh (2.3): no progress bar, a toast only if
    // something changed.
    readonly property bool importingVisibly: importing && !importState.auto
    property string lastImportState: ""
    onImportStateChanged: {
        var st = importState
        var was = lastImportState
        lastImportState = String(st.state || "")
        if (st.projectId && st.projectId === selectedProjectId && st.state !== was) refreshSources()
        if (was !== "scanning" && was !== "reading") return   // only report imports seen running
        if (st.auto) {
            var n = (st.added || 0) + (st.updated || 0) + (st.removed || 0)
            if (st.state === "done" && n > 0)
                notice("“" + st.title + "” changed on disk: " + n + " file" + (n === 1 ? "" : "s") + " updated in memory", false)
            return
        }
        if (st.state === "done") {
            var parts = []
            if (st.added) parts.push(st.added + " added")
            if (st.updated) parts.push(st.updated + " updated")
            if (st.removed) parts.push(st.removed + " removed")
            if (!parts.length) parts.push("no changes")
            notice("“" + st.title + "”: " + parts.join(", ") + " · " + (st.passages || 0) + " passages", false)
        } else if (st.state === "cancelled") {
            notice("Import cancelled. What was read so far is kept.", false)
        } else if (st.state === "error") {
            notice(String(st.error || "The import failed"), true)
        }
    }

    function addNote(title, body, done) {
        var pid = selectedProjectId
        call(backend.addNote(pid, title, body), function () {
            store.refreshSources()
            store.notice("Note saved to memory", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }
    function updateNote(id, title, body, done) {
        call(backend.updateNote(id, title, body), function () {
            store.refreshSources()
            store.notice("Note saved", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }
    function getSource(id, done) { call(backend.getSource(id), function (v) { done(v.source) }) }
    function deleteSource(id) {
        call(backend.deleteSource(id), function () {
            store.refreshSources()
            store.notice("Removed from memory", false)
        })
    }
    function importFolder(path, done) {
        call(backend.importFolder(selectedProjectId, path), function () { if (done) done(true, "") },
             function (err) { if (done) done(false, err); else store.notice(err, true) })
    }
    function refreshSource(id) { call(backend.refreshSource(id), function () {}) }
    function cancelImport() { quiet(backend.cancelImport()) }
    function browseFolder(path, done) {
        call(backend.browseFolder(path), function (v) { done(v, "") }, function (err) { done(null, err) })
    }
    function searchMemory(text, done) {
        var pid = selectedProjectId
        call(backend.searchMemory(pid, text), function (v) { done(v.results || []) }, function () { done([]) })
    }

    // ── Meaning search (2.2) ─────────────────────────────────────────────────
    // {state: checking | offline | noModel | indexing | ready | error, model,
    //  done, total, address, error} (backend.embedJson)
    readonly property var embed: parse(backend ? backend.embedJson : "") || ({ state: "checking" })
    readonly property string meaningState: String(embed.state || "checking")
    readonly property bool meaningOn: meaningState === "ready" || meaningState === "indexing"
    readonly property string meaningModel: String(embed.model || "").replace(/:latest$/, "")
    function count(n) { return String(n || 0).replace(/\B(?=(\d{3})+(?!\d))/g, ",") }
    readonly property string meaningLine: meaningState === "ready" ? "Meaning search on · " + meaningModel
        : meaningState === "indexing" ? "Preparing meaning search: " + count(embed.done) + " of " + count(embed.total) + " passages"
        : meaningState === "offline" ? "Keyword search · meaning search needs Ollama running"
        : meaningState === "noModel" ? "Keyword search · add an embedding model for meaning search"
        : meaningState === "error" ? "Keyword search · meaning search paused"
        : "Checking for meaning search…"
    function checkEmbeddings() { if (ready) quiet(backend.checkEmbeddings()) }

    // ── Remembered facts (2.3) ───────────────────────────────────────────────
    // The open project's facts: candidates (to review) first, then active:
    // [{id, text, status: candidate | active, origin: user | answer | manual,
    //   conversationId, messageId, createdAt, updatedAt}]
    property var facts: []
    readonly property int factCount: currentProject ? (currentProject.factCount || 0) : 0
    readonly property int candidateCount: currentProject ? (currentProject.candidateCount || 0) : 0
    readonly property string learningMode: currentProject ? String(currentProject.learning || "review") : "review"
    function refreshFacts() {
        var pid = selectedProjectId
        if (!ready || !pid || !backend) { facts = []; return }
        quiet(backend.listFacts(pid), function (v) { if (store.selectedProjectId === pid) store.facts = v.facts || [] })
    }
    // New candidates or facts (learning, review elsewhere): reload the list.
    onFactCountChanged: refreshFacts()
    onCandidateCountChanged: refreshFacts()

    function addFact(text, done) {
        call(backend.addFact(selectedProjectId, text), function () {
            store.refreshFacts()
            store.notice("Remembered", false)
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }
    function updateFact(id, text, done) {
        call(backend.updateFact(id, text), function () {
            store.refreshFacts()
            if (done) done(true, "")
        }, function (err) { if (done) done(false, err); else store.notice(err, true) })
    }
    function acceptFact(id) { call(backend.setFactStatus(id, "active"), function () { store.refreshFacts() }) }
    function rejectFact(id) { call(backend.setFactStatus(id, "rejected"), function () { store.refreshFacts() }) }
    function forgetFact(id) { call(backend.deleteFact(id), function () { store.refreshFacts(); store.notice("Forgotten", false) }) }
    function setLearning(mode) {
        var pid = selectedProjectId
        call(backend.setProjectLearning(pid, mode), function () {
            store.notice(mode === "off" ? "LocoBrain won't learn from chats in this project"
                         : mode === "auto" ? "LocoBrain remembers what you tell it; facts from answers wait for you"
                         : "LocoBrain will ask before remembering", false)
        })
    }

    // The learning step after an answer (backend.learnJson).
    readonly property var learn: parse(backend ? backend.learnJson : "") || ({})
    property double lastLearnSeq: 0
    onLearnChanged: {
        var l = learn
        if (!l.seq || l.seq <= lastLearnSeq) return
        lastLearnSeq = l.seq
        if (l.state !== "done") return
        if (l.remembered > 0)
            notice("Remembered " + l.remembered + " thing" + (l.remembered === 1 ? "" : "s") + " you said"
                   + (l.added > 0 ? " · " + l.added + " to review" : ""), false)
        else if (l.added > 0)
            notice("LocoBrain learned " + l.added + " thing" + (l.added === 1 ? "" : "s") + " to review in the project", false)
    }

    // ── Memory map (2.3) ─────────────────────────────────────────────────────
    property string mapFocus: ""            // a note or file to show first ("" = none)
    property string mapReturnPage: "project"
    function openMap(sourceId) {
        if (!selectedProjectId) return
        if (page !== "map") mapReturnPage = page === "chat" ? "chat" : "project"
        mapFocus = sourceId || ""
        page = "map"
    }
    function closeMap() {
        mapFocus = ""
        page = mapReturnPage === "chat" && conversation ? "chat" : "project"
    }
    function memoryMap(projectId, done) {
        call(backend.memoryMap(projectId), function (v) { done(v, "") }, function (err) { done(null, err) })
    }
    function sourcePassages(sourceId, done) {
        quiet(backend.sourcePassages(sourceId), function (v) { done(v.passages || []) })
    }
}
