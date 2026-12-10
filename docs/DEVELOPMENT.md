# LocoBrain: Developer Guide

The working document for building LocoBrain. The product design lives in [README.md](../README.md) (V1 design); this guide says **what we build, in what order, how, and how we know it's done**. Update it as decisions are made.

> **Current phase: Phase 3, agents.** 0.3.0 adds local MCP for agents and the access log (3.1, 3.2). Phase 2 is built: 0.2.4 has sources and keyword search (2.1), meaning search (2.2), remembered facts and self-learning (2.3), automatic refresh of imported folders, the memory map, and encryption at rest with a passphrase (2.4), and backup to Logos Storage (2.6). Delivery sync and the agent features come next (section 9).

---

## Contents

1. [Phase 1 goal](#1-phase-1-goal)
2. [Architecture for Phase 1](#2-architecture-for-phase-1)
3. [Talking to AI Gateway](#3-talking-to-ai-gateway)
4. [Data and storage](#4-data-and-storage)
5. [Backend ↔ view contract](#5-backend--view-contract)
6. [UI](#6-ui)
7. [Repository layout](#7-repository-layout)
8. [Phase 1 milestones](#8-phase-1-milestones)
9. [Phase 2 and 3: memory and agents](#9-phase-2-and-3-memory-and-agents)
10. [Engineering rules](#10-engineering-rules)
11. [Build, run, test](#11-build-run-test)
12. [Decisions log](#12-decisions-log)
13. [Open questions](#13-open-questions)

---

## 1. Phase 1 goal

**A user installs LocoBrain in Basecamp, creates a project, and chats with a local model through AI Gateway. Conversations are saved per project and are there after a restart.**

In scope:
- Projects: create, rename, delete; a short **project instructions** field (sent as the system prompt for that project's chats).
- Conversations: several per project; new, rename, delete.
- Chat: send, **streamed** answer, stop generation, retry, error states.
- Model choice: default model in settings, override per project.
- AI Gateway status: detect whether it is installed and has a working provider; guide the user if not.
- Everything stored locally in the instance's data folder.

Out of scope for Phase 1 (designed in V1, built later):
- Memory extraction, facts, graph, retrieval.
- Sources (file import, notes).
- Privacy modes beyond "everything is local" (no external access exists yet, so every project is effectively Private).
- MCP server, tokens, access log.
- Logos Storage backup, Delivery sync.
- Encryption at rest (Phase 2; see [Decisions log](#12-decisions-log)).

Phase 1 is deliberately useful on its own: a private, project-organised chat app on local models, the base the memory features plug into.

---

## 2. Architecture for Phase 1

Same proven shape as Forumer: **one `ui_qml` module**, with the logic in a plain C++20 library inside it.

```
┌─ Basecamp ───────────────────────────────────────────────┐
│  QML view (src/qml)                                       │
│    Store.qml              the view's data layer           │
│        │  Qt Remote Objects (src/locobrain.rep)           │
└────────┼──────────────────────────────────────────────────┘
┌────────▼─────────────────────────────────────────┐
│ core module locobrain_backend (C++), 1.7         │
│   LocobrainBackend: storage, prompts, answers    │
│   Gateway (src/gateway.*) ───────────────────────┼──▶ ai_gateway_core ──▶ Ollama (local)
│   links locobrain_core                           │     (typed wrapper from contracts/*.lidl)
└───────────────┬──────────────────────────────────┘
                │
        <host data folder for locobrain_backend>/locobrain.sqlite3
```

| Part | Role |
|---|---|
| **`lib/locobrain_core`** | Plain C++20, no Qt, no UI: project and conversation stores (SQLite), prompt assembly (instructions + history window), gateway request/response shapes (JSON), title generation rules. Unit-tested. Becomes the memory engine in Phase 2. |
| **`src/locobrain_backend.*`** | The Basecamp backend, a core module since 1.7 (`"backend": "module"`): stores projects, chats and messages, assembles the prompt for each turn, runs and saves answers, exposes state through the `.rep` contract. |
| **`src/gateway.*`** | The **Model client** from V1 (1.7, was `GatewayClient.qml`): the only code that talks to AI Gateway (section 3). Reaches it through `GatewayTransport`; the real one is `src/logos_gateway_transport.*` (the generated typed wrapper), and tests use a fake. |
| **`src/data_location.*`** | Where the database lives, and the one-time move of the pre-1.7 database (section 4). |
| **`src/qml`** | The interface. `Store.qml` turns backend properties into what screens show; since 1.7 the view has no route into Logos except its backend. |

**Why one `ui_qml` module now, not core + UI modules:** it builds and ships as one package, like Forumer. When Phase 3 needs a long-running process for the MCP server, `locobrain_core` can be wrapped as its own core module (DhunTwin pattern) without rewriting it, because it has no Qt or UI dependencies.

**Language:** the backend is **C++20** throughout: `locobrain_core`, the Basecamp backend, the gateway client and (in Phase 3) the `locobrain-mcp` helper. This matches logos-module-builder and the Forumer/DhunTwin toolchain (Nix, CMake, generated glue).

---

## 3. Talking to AI Gateway

**Milestone 1.0 done (2026-12-06).** Source: the installed modules' own contract, `ai_gateway_core.lidl` (core **0.1.10**, UI **0.1.13**), and how AI Gateway's own view calls it. Tested against Basecamp **0.4.1**.

### The API (ai_gateway_core.lidl)
```
about() presets() connectors() saveConnector(json) removeConnector(id) testConnector(id)
models() refreshModels()
chat(caller, requestJson)            -> starts a job
job(jobId)                           -> full state of a job
jobDelta(jobId, sinceChars)          -> text after a given length
cancel(jobId)
settings() setSettings(json) serverInfo() rotateServerToken() usage()
openSession(caller, json) sessionChat(sessionId, json) sessions() closeSession(sessionId)
event jobUpdate(watchId, updateJson)   // "something changed", carries no text
event modelsChanged(modelsJson)
```
Every method takes and returns JSON text.

### How a chat works
1. `chat("locobrain", {"model": "...", "messages": [{role, content}], "minPrivacy": "local", "temperature"?, "maxTokens"?})`
   → `{"ok": true, "jobId": "...", "watchId": "..."}` or `{"ok": false, "error": "..."}`.
2. Inference outlives the module-call timeout, so the answer comes as a **job**. `jobUpdate(watchId, …)` only says something changed: events are visible to every module, so they never carry content.
3. Read the job with `job(jobId)` → `{ok, state, text, model, connector, privacy, error, usage, stats}`. `state` is `running`, `done`, `error` or `cancelled`; `text` is the whole answer so far. (`jobDelta(jobId, sinceChars)` returns only the new part: use it so long answers don't resend everything.)
4. Poll on each `jobUpdate` for our `watchId`, plus every ~400 ms while a job runs (AI Gateway's own view does both).
5. **Stop** = `cancel(jobId)`; the job ends as `cancelled`.

**Basecamp 0.4.1 double-encodes answers to QML.** `logos.callModuleAsync` hands a `tstr` result back as JSON text *encoded again as a JSON string* (`"[{\"id\":…}]"`), so one `JSON.parse` yields a string. Both `parse()` functions unwrap up to two string layers. Found in Basecamp, where LocoBrain first showed "Not found" while AI Gateway was running; Settings now shows AI Gateway's raw answer whenever no model is found, for exactly this kind of problem.

**Gateway states (1.5, `Store.qml`).** From `models()`:

| State | Means | LocoBrain shows |
|---|---|---|
| `checking` | first check not answered yet | "Checking…" |
| `missing` | no answer in 10 s | Setup step 1: start AI Gateway from Basecamp's sidebar, or install it |
| `noModels` | answers, no models | Setup step 2: add Ollama in AI Gateway → Connectors |
| `noLocal` | only remote models | Setup step 2, saying LocoBrain only uses models on this device |
| `ready` | at least one `privacy: "local"` model | chat |

**A module that isn't running doesn't stay silent:** Basecamp answers for it with its own JSON notice, `{"error":"timeout","method":"models","module":"ai_gateway_core"}`. LocoBrain treats that shape (`error` + `module`, no `ok`) as "not running", in the status check and in a chat. While AI Gateway answers but lists no model, LocoBrain also asks it to `refreshModels()`, at most every 20 s. `connectors()` tells "no provider" from "a provider is set up but has no model" (Ollama not running or empty).

LocoBrain re-checks by itself every 5 s until `ready`, then every minute, and on AI Gateway's `modelsChanged` event; a change to `ready` shows a toast. The setup screen opens once per session when the first check isn't `ready`, and any time from the sidebar's AI Gateway card. Chat errors from AI Gateway are shown in words that say what to do (runtime unreachable, model missing, no local model), with AI Gateway's own text under them. Model choice: the project's model, else LocoBrain's default, else AI Gateway's default (if local), else the first local model; a chosen model that isn't available is named above the composer.

**What LocoBrain does (1.4; in C++ since 1.7, `src/gateway.cpp`):** polls `job(jobId)` every 400 ms and on each `jobUpdate` for its `watchId`, like AI Gateway's own view. It reads the whole text each time (local answers are short); switch to `jobDelta` if long answers ever make polling heavy. Stop sends `cancel` and ends the answer at once with what arrived. Two polls can cross, so text never goes backwards; after 8 failed polls in a row the answer ends as an error ("Lost contact with AI Gateway").

### Models
`models()` → `[{id, name, connectorName, privacy, privacyRank, privacyNote?}]`; `modelsChanged` fires when the list changes. `settings().defaultModel` is the user's default.

### Privacy tiers: how LocoBrain enforces "local"
Tiers, least to most private: `standard`, `no-retention`, `tee`, `tee-e2ee`, `local`. The core's routing **never goes below the `minPrivacy` a caller asks for**. So LocoBrain sends `"minPrivacy": "local"` on every request by default: even if the user has remote providers configured in AI Gateway, LocoBrain's chats can only run on local models. A future "enhanced" mode (e.g. Venice) would lower this per project, explicitly.

### Things to know
- **User instructions get added.** AI Gateway lets the user set global and per-app instructions (`settings().instructions`); the core adds them after the app's system prompt. LocoBrain's prompt must not assume it is the only system text.
- **Per-app usage** is counted by `caller`; LocoBrain always passes `"locobrain"`.
- **No embeddings.** The contract has no embedding method. Phase 2 gets embeddings from Ollama's local API directly (or a bundled model). Decided by this spike.
- **Sessions API** (`openSession`/`sessionChat`) is for the `ai.session` intent with a consent screen. LocoBrain manages its own history, so it uses plain `chat`.
- **Intents** (`ai.ask`, `ai.chat`) go through AI Gateway's UI with a consent prompt per request: right for occasional calls from other apps, wrong for a chat app. LocoBrain calls the core directly.

### Where the Model client lives
**Since 1.7: in the backend, `src/gateway.*`.** A module backend's view has no route into Logos (only to its backend), so calling the core from QML (`logos.callModuleAsync`, how AI Gateway's own view does it, and LocoBrain until 1.6) no longer works; Basecamp also marks it deprecated. The backend calls AI Gateway through the typed wrapper the builder generates from the vendored contract (`contracts/ai_gateway_core.lidl`, `dependency_overrides`): `modules().ai_gateway_core.<method>AsyncResult(…, callback, Timeout(ms))`, which reports a failed call as an error instead of an empty value. Events arrive through `modules().ai_gateway_core.on("jobUpdate" | "modelsChanged", …)`.

The `Gateway` class knows AI Gateway only through a small `GatewayTransport` interface, so it is tested without the Logos SDK (`tests/backend/gateway_test.cpp`, a scripted fake gateway). It keeps the 1.5 rules: double-encoded answers and Basecamp's "module not running" notice are both understood, `refreshModels()` is asked for when the list is empty, and status is re-checked every 5 s until ready, then every minute.

(1.4–1.6: the Model client was `src/qml/GatewayClient.qml`, with the view asking the backend for the prompt and handing the answer back with `saveReply`.)

### Runtime prerequisites
- AI Gateway + AI Gateway (core) installed (from `https://apps.vpavlin.xyz/logos-repo.json`).
- Ollama running with at least one chat model pulled, and connected in AI Gateway → Connectors. (On the dev Mac, `ollama list` was empty on 2026-12-06: pull a model first.)

## 4. Data and storage

One SQLite file per Basecamp instance:

```
<instancePersistencePath>/                  (0700)   the host's data folder for locobrain_backend
└── locobrain.sqlite3                       (0600)
```
**Since 1.7** the backend is a core module and the host gives it a data folder (`LogosModuleContext::instancePersistencePath()`: survives upgrades, wiped on uninstall). On first start with no database there, `data_location::migrateIfNeeded` copies the pre-1.7 one in with SQLite's `VACUUM INTO` (consistent even with an open WAL), from `$LOGOS_USER_DIR/module_data/locobrain/` or ui-host's folder (`<GenericDataLocation>/Logos/ui-host/module_data/locobrain/`, e.g. `~/Library/Application Support/Logos/ui-host/…` on macOS). Regular files only, never through a symlink; never overwrites; the old file stays where it was. The view shows the resolved path (`dataPath`). Never hard-code Basecamp's folder.

(1.2–1.6: a ui-host backend got no data folder, so it used `$LOGOS_USER_DIR/module_data/locobrain`, else ui-host's `AppDataLocation`.)

### Phase 1 schema
Forward-compatible with the README (V1) section 6 (same table names and ids, so Phase 2 only adds tables/columns).

| Table | Columns |
|---|---|
| `meta` | key, value (schema_version, created_at) |
| `projects` | id (uuid), name, instructions, default_model (nullable), privacy_mode (`private`), created_at, updated_at |
| `conversations` | id, project_id, title, created_at, updated_at |
| `messages` | id, conversation_id, role (`system` / `user` / `assistant`), content, model, status (`complete` / `streaming` / `stopped` / `error`), error, created_at |
| `settings` | key, value (default_model, …) |

### Memory schema (2, from 2.1)
Added by migration 2; follows README §6.

| Table | Columns |
|---|---|
| `sources` | id, project_id, parent_id (a file's folder; null for notes and folders), kind (`note` / `folder` / `file`), title, path_or_ref (folder: absolute root; file: path inside it), body (notes), content_hash (FNV-1a, to spot changed files), bytes, status (`ready` / `importing` / `error`), error, author, created_at, updated_at |
| `chunks` | id (integer, the FTS rowid), source_id, project_id, position, heading (file path or note title, then the Markdown section), line_start, line_end, text, embedding (2.2), embedding_model (2.2) |
| `chunks_fts` | FTS5 index over `chunks(text, heading)`, `unicode61 remove_diacritics 2`, kept in step by triggers (also on cascade deletes) |
| `messages.citations` | JSON: the passages an answer was given (`[{n, sourceId, rootId, title, kind, path, heading, lineStart, lineEnd, label, text}]`) |

**Import** (`locobrain_core/importer.*`) runs on its own thread with its own connection (WAL lets the chat keep writing). It walks the folder without following symlinks; skips hidden entries, dependency and build folders, keys and certificates, binaries and generated text, and what the root `.gitignore` lists (a subset: no negations); keeps valid UTF-8 without NUL bytes; limits: 512 KB per file, 5,000 files and 64 MB of text per folder, 200,000 entries walked. Files are split into passages of about 1,200 bytes (never over 2,400), at blank lines, and at headings in Markdown; line numbers are kept. From 2.2 a passage's heading is the chain of Markdown headings above it (`docs/releases/v0.3.0.md › Forumer 0.3.0 › Not supported`) and labels show it: in testing, a passage from the 0.3.0 notes that only said "use Forumer 0.2.7" led the model to call 0.2.7 the latest. The splitter's version is part of each file's hash (`-s2`), so Refresh re-splits files split by an older version. Refresh compares hashes: changed files re-split, new ones added, missing ones removed (only when the whole folder was read). The home folder and `/` are refused.

**Search** (`locobrain_core/memory.*`): the question's words minus common ones (16 at most), stemmed lightly ("documented" → "document*") and widened with a few related words ("version"/"latest"/"launched" → "release", "tested" → "test"), ORed into an FTS5 query scoped by `project_id`. The candidates are then **re-ranked** (found in Basecamp testing on the Forumer repo, 2026-12-07: plain `bm25` picked passages that repeated one word): how many of the question's words a passage has, each weighted by how rare it is in the project (so the project's own name counts for little); a file whose name matches a word (`metadata.json`, `docs/releases/…`); overview files (README, `metadata.json`, `package.json`, …) and notes slightly first; and for "latest / newest / current" questions, the highest version in a file path (`v0.3.0` over `v0.2.7`). Checked on the Forumer repo with the questions asked in testing: before, `metadata.json` and the newest release notes never came up; after, they come first for the version questions, and the RLN and testnet questions get the docs and release notes that answer them. A turn keeps the best passages within 1,500 tokens, at most 2 per file and 6 in all; with fewer than 2 hits it searches again with the previous question added (follow-ups).

**Meaning search** (2.2, `locobrain_core/ollama.*`, `memory.*`, backend `embedLoop`): AI Gateway has no embeddings method, so LocoBrain asks **Ollama on this computer** directly: `GET /api/tags` to see what's installed, `POST /api/embed` (`truncate: true`, `keep_alive: 10m`). A small blocking HTTP/1.1 client over a socket (Content-Length and chunked replies; timeouts; cancellable every 100 ms) that only ever connects to a loopback address: `OLLAMA_HOST` is honoured only if it names this computer, else `127.0.0.1:11434`. The model is picked from what's installed: `nomic-embed-text` (274 MB, 2K context; preferred), then `mxbai-embed-large`, `bge-m3`, `snowflake-arctic-embed2`, `snowflake-arctic-embed`, `embeddinggemma`, `all-minilm`, with each model's task prefixes (`search_document:` / `search_query:` for nomic).
- A background thread with its own connection embeds passages that have no vector from the current model, 16 at a time, and stores them normalised as float32 (`chunks.embedding`, `embedding_model`). It re-checks Ollama every 30 s while off and every 2 min when done, and at once after an import, a note, or *Check again*. Switching model re-embeds everything; vectors from another model are ignored.
- **A turn starts at once** (`begin_turn` stores the question and the empty answer); if the project has vectors and the question has at least 2 searchable words, the question is embedded on its own thread (up to 30 s, cancellable) while `streamJson` says `stage: "searching"` and the view shows *Searching memory…*; then `prepare_turn` searches memory, builds the prompt, saves the citations, and the answer starts. Found in Basecamp testing (2026-12-07): with a 4 s limit on the backend thread every question timed out, because Ollama unloads the embedding model to load the chat model and needs a few seconds to load it again. Stop, deleting the chat or project, and closing the app all end the searching phase at once. Vector search is brute force over the project's vectors (a few thousand passages take milliseconds), keeping those above a similarity floor (0.45 for nomic). Keyword and meaning results are fused with reciprocal rank fusion (k = 60), then picked as before. Any failure falls back to keyword search, never to an error.
- State for the view: `embedJson` (`checking`, `offline`, `noModel`, `indexing`, `ready`, `error`). Logs: state changes with model names and counts, never text.

### Memory schema (3, from 2.3)
Added by migration 3.

| Table / column | Content |
|---|---|
| `projects.learning` | `off` / `review` (default) / `auto`: what happens to facts learned from chats |
| `sources.file_size`, `sources.mtime` | A file's size and modification time when last read, so a refresh can skip it without reading |
| `facts` | id, project_id, text (≤ 500 chars), status (`candidate` / `active` / `rejected`), origin (`user` / `answer` / `manual`), conversation_id (set null when the chat is deleted), message_id, embedding, embedding_model, created_at, updated_at. Deleting the project deletes its facts. |

**Automatic refresh** (backend `queueAutoRefresh` / `runAutoRefresh`): every imported folder is re-checked every 5 minutes, and a project's folders when it is opened (`projectOpened`, at most once a minute per project). A file whose size, modification time and splitter version haven't changed is skipped without being read, so a quiet check of the Forumer repo reads nothing. Quiet checks run one at a time like any import, never show progress, and only say something (a toast, a log line) when files changed. A manual Import or Refresh stops a quiet check and takes over; stale progress from the stopped one is ignored (`importSeq_`). Folders that no longer exist are skipped, not removed.

**Remembered facts and self-learning** (2.3, `locobrain_core/facts.*`, backend `learnLoop`):
- After each **complete** answer, a background thread asks a chat model in **Ollama directly** (`POST /api/chat`, `stream: false`, temperature 0) for up to 3 facts worth keeping, given the question, the answer, the passages it cited and the facts already known. Not through AI Gateway: its `Gateway` runs one job at a time, so learning would queue behind (or block) the user's next answer. Same loopback-only client as meaning search; the model is the one that wrote the answer if Ollama has it, else the first installed chat model (embedding models skipped).
- The model answers with `USER:` lines (something the user said) and `SOURCES:` lines (something the cited passages say). **Checks before anything is kept** (`vet_learned`): at least 60% of a fact's words must appear in the user's message (USER) or in the cited passages (SOURCES); questions, too short or too long lines, and duplicates of any known fact (also rejected ones) are dropped. So an answer's guess never becomes a fact on its own.
- **Modes per project:** *Off*; *Ask me first* (default: everything waits as a candidate on the project page: Accept, Edit, Reject; rejected facts are never proposed again); *Automatically* (what the user said becomes active at once; facts from sources still wait for review).
- **Remember this** on any answer, and **+ Fact** on the project page, add an active fact written by the user.
- Active facts are embedded like passages and picked per question (shared words, plus meaning when on; 400 tokens, 8 at most); they go into the prompt as "Remembered about this project (confirmed by the user)" ahead of the passages, and show in the answer's sources as ★ chips.
- State for the view: `learnJson` (`learning` / `done` / `error`, with counts); the view shows a toast when something was added. Logs: counts and the model name, never the facts.

**Memory map** (`locobrain_core/map.*`, slot `memoryMap`): a picture of a project's memory, opened from the Memory card (**Map**), from a source row (that note or folder), or from a passage (**Show on map**).
- With meaning search on, each note or file is the mean of its passage vectors; documents are grouped with spherical k-means (k ≈ √(n / 2.5), 1 to 9, fixed seed so the map is the same each time) and each group is named by its most distinctive words (two, not shared with a bigger group; filler, code noise and very long words left out). Each document links to its two closest neighbours above 0.55 similarity; groups link where their documents do. Without vectors, documents are grouped by top folder (notes together) and there are no links.
- Layout in the core: groups placed by a small force simulation (linked ones pulled together, none overlapping), documents on a sunflower ring inside their group around the name, active facts placed in the group they're closest to. At most 600 documents (the rest counted in `hiddenDocs`).
- The view (`MapPage.qml`) draws groups as blobs (`QtQuick.Shapes`), links on one Canvas and documents and facts as items, all in screen space; pan by dragging, zoom with the wheel, a pinch or the buttons. Clicking a group lists its words and documents; a document shows its neighbours and its passages (`sourcePassages`), each opening the passage view; a folder outlines its files. Takes milliseconds for the Forumer repo (157 files).

Rules:
- **Migrations:** numbered, forward-only, run at startup in a transaction; `meta.schema_version` records the current one.
- **Streaming writes:** create the assistant row as `streaming`, append chunks in memory, write the final text once (and periodically, e.g. every 2 s, so a crash loses little). On startup, any row still `streaming` becomes `stopped`.
- **Deletes are real:** deleting a project deletes its conversations and messages (`ON DELETE CASCADE`).
- **WAL mode** on; all DB work off the UI thread.

---

## 5. Backend ↔ view contract

`src/locobrain.rep` (Qt Remote Objects); its comments are the reference. Structured data crosses as JSON text, like Forumer and DhunTwin. Every SLOT returns `{"ok": true, …}` or `{"ok": false, "error": "…"}`, with errors written for the user.

**Properties**
| Property | Content |
|---|---|
| `appVersion`, `ready`, `status`, `dataPath` | Startup state and where the database is |
| `projectsJson` | Every project, most recently active first (with `chatCount`; `sourceCount`, `passageCount` from 2.1; `learning`, `factCount`, `candidateCount` from 2.3) |
| `defaultModel` | LocoBrain's default chat model, `""` = AI Gateway's choice (1.5; saved in the `settings` table) |
| `gatewayJson` | AI Gateway as the backend sees it (1.7): `{state, models, remoteCount, connectorCount, gatewayDefault, diag}`; `""` until the first check |
| `streamJson` | The answer being written, or the last one that ended (1.7): `{messageId, conversationId, content, model, status, error}`; from 2.2 also `stage` (`"searching"` while the question is matched against memory) and `citations` (the answer's memory passages, which startTurn no longer returns) |
| `theme` | `light` (default), `dark` or `system` (1.6; saved in the `settings` table) |
| `embedJson` | Meaning search (2.2): `{state: checking / offline / noModel / indexing / ready / error, model, done, total, address, error}` |
| `importJson` | The folder import running, or the last one that ended (2.1): `{projectId, sourceId, title, state, filesTotal, filesDone, added, updated, unchanged, removed, skipped, passages, error}`; `auto` (2.3) is true for a quiet automatic refresh |
| `learnJson` | The last learning step (2.3): `{projectId, conversationId, messageId, state: learning / done / error, added, remembered, error, seq}` |

**Slots**
| Slot | Does |
|---|---|
| `hello()` | Startup check |
| `chooseDefaultModel(model)` | Sets `defaultModel` (not `setDefaultModel`: that is the PROP's generated setter) |
| `chooseTheme(theme)` | Sets `theme`; anything but light, dark or system is refused |
| `createProject`, `renameProject`, `setProjectInstructions`, `setProjectModel`, `deleteProject` | Projects (1.3) |
| `listConversations(projectId)`, `createConversation(projectId)`, `renameConversation`, `deleteConversation` | Chats (1.4) |
| `listMessages(conversationId)` | A chat and its latest 200 messages |
| `startTurn(conversationId, text, model)` | Stores the question and an empty `streaming` answer, and starts the answer (1.7) |
| `retryTurn(assistantMessageId, model)` | Replaces the chat's last answer with a fresh one, and starts it |
| `stopAnswer()` | Stops the answer being written; what arrived is kept as `stopped` (1.7) |
| `checkGateway()` | Checks AI Gateway now (Check again) (1.7) |
| `listSources(projectId)`, `getSource(id)`, `addNote`, `updateNote`, `deleteSource` | Memory sources (2.1) |
| `importFolder(projectId, path)`, `refreshSource(id)`, `cancelImport()` | Folder import in the background, one at a time; follow it in `importJson` (2.1) |
| `browseFolder(path)` | LocoBrain's folder picker: the folders inside `path` (Basecamp apps can't open the system dialog) (2.1) |
| `searchMemory(projectId, query)` | What a chat turn would find (2.1; keywords + meaning from 2.2) |
| `checkEmbeddings()` | Looks for Ollama and an embedding model now (2.2) |
| `projectOpened(projectId)` | The view opened a project: its folders are re-checked quietly (2.3) |
| `listFacts(projectId)`, `addFact`, `updateFact`, `setFactStatus(id, active/rejected)`, `deleteFact` | Remembered facts (2.3) |
| `setProjectLearning(projectId, off/review/auto)` | Learning from chats for one project (2.3) |
| `memoryMap(projectId)` | The memory map: topics, documents, links, facts and their layout (2.3) |
| `sourcePassages(sourceId)` | A note's or file's passages in order, first 40 (2.3, for the map) |
| `encrypted`, `locked` (properties) | The database file is encrypted; it is, and no passphrase was given yet (2.4; `ready` stays false) |
| `unlock(passphrase)`, `enableEncryption(passphrase)`, `changePassphrase(current, next)`, `lockNow()` | Encryption at rest (2.4). Passphrases are 8 to 256 characters; refused while an answer, import or backup runs |
| `agentJson` (property) | The agent door (3.1): `{state: off\|listening, socket, helper, helperFound, seq}`; `listening` while unlocked and some project is Connectable; `seq` grows whenever an agent did something |
| `setProjectPrivacy(projectId, mode)` | `private` or `connectable` (3.1); a Private project refuses every agent at the next call |
| `createConnection(projectId, label, access, days)`, `listConnections`, `revokeConnection`, `removeConnection` | Per-agent, per-project connections (3.1). `access` is `read` or `read_write`; `days` 0 = never expires. Create returns the token and the paste-ready commands once; only a SHA-256 hash is stored |
| `listAccess(projectId)`, `clearAccessLog(projectId)` | The access log (3.2): newest 200 entries `{label, action, detail, outcome ok\|denied\|error, at}` |
| `backupJson` (property) | Backup state (2.6): `{state: checking\|unavailable\|stopped\|ready, busy, phase: snapshot\|uploading\|publishing\|downloading\|restoring, bytes, total, error, last{cid,at,bytes}, count, auto, encrypted, result{kind: backup\|restore, ok, message, auto, seq}}` |
| `checkBackup()`, `backupNow()`, `restoreBackup(passphrase)`, `restoreBackupFrom(cid, passphrase)`, `setBackupShare(on)`, `setBackupAuto(on)` | Backup to Logos Storage (2.6). Needs encryption on and a running Storage node; one backup or restore at a time |

**How a turn flows**
1. The view calls `startTurn`. The backend (`locobrain_core::start_turn`) stores the question and a placeholder answer and assembles the prompt: system text, project instructions, the project's memory passages for the question (2.1, saved on the answer as its citations), the history that fits.
2. The backend's `Gateway` sends it to AI Gateway with `minPrivacy: "local"` and follows the job; each new piece of text updates `streamJson`, which the view shows.
3. The backend saves the answer at most every 1.5 s while it streams, then once with `complete`, `stopped` or `error`.
4. Closing the app mid-answer stops it (`aboutToUnload`), saved as `stopped`; after a crash, `recover_interrupted()` does the same at the next start.

There are no SIGNALs: QtRO only delivers a signal to replicas connected when it fires, so state is read with PROPs and SLOT answers.

---

## 6. UI

### Approved design (2026-12-06)
Design canvas: [LocoBrain app UI](https://claude.ai/artifact/Ybwkq5ZYk9DHdwy2cjgA6Z): Chat, Project home, First run setup, Settings. Build to match it.

| Token | Value |
|---|---|
| Font | DM Sans (UI), JetBrains Mono (code, model names) |
| Main surface | `#FFFFFF`; message area `#FAFAFA`; sidebar `#F6F6F6` |
| Text | primary `#111111`, body `#2A2A2A`/`#3A3A3A`, secondary `#6B6B6B` |
| Borders | cards `#ECECEC`, controls `#E4E4E4`, dividers `#EFEFEF` |
| Accent | green `#0E8443` (user bubbles, status dot, checks); white text on it |
| Primary button | black `#111111` pill, white text (New chat, Stop/Send, Check again) |
| Secondary button | white pill, 1px `#E4E4E4` border |
| Radii | cards 18px, bubbles 18px with one 4px corner, buttons/inputs pill (999px), nav items 10px |
| Toast | `#1A1A1A` pill, green check, white text |
| Danger | text `#B42318`, border `#F1C9C9` |

Layout: sidebar (projects, chats nested under the open project, gateway status card, Settings) · main (title + meta row, messages, pill composer) · right details panel on Chat (project, instructions, model). Light theme first; dark theme comes from the Settings switch in milestone 1.6.

### Screens
| Screen | Contents |
|---|---|
| **First run / gateway setup** | Shown when AI Gateway is missing or has no provider: what it is, install it from the catalog, configure Ollama, pull a model, *Check again*. |
| **Sidebar** | Projects list, **New project**, Settings at the bottom. |
| **Project** | Conversation list for the project, **New chat**, project settings (name, instructions, model). |
| **Chat** | Message list, composer (Enter to send, Shift+Enter newline), **Stop** while generating, model badge, retry on error. Empty state with a few starter prompts. |
| **Settings** | AI Gateway status and provider, default model, data folder location, about/version. |

Later phases add tabs to a project: **Memory**, **Sources**, **Connections**. Don't show them until they work.

### Rules
- **Markdown in answers, safely (1.6, `src/qml/markdown.js`):** LocoBrain's own converter, not Qt's `MarkdownText` (which passes raw HTML through and loads images from any URL). Every character of the answer is escaped before tags are added; `![alt](url)` becomes "[image: alt]" and no `<img>` is ever produced; only `http(s)` links are kept, and clicking one **copies** it (LocoBrain never opens a link by itself). Supported: paragraphs, line breaks, headings, nested lists, quotes, rules, tables, fenced code (its own block with Copy; an unclosed fence while streaming is shown as code), inline code, bold, italic, strike. Tests: `node tests/markdown.test.js`. The user's own messages stay plain text.
- **Code blocks** with a copy button.
- **Streaming must stay smooth:** append text to the last message only; don't rebuild the list per chunk.
- Keyboard (1.6): ⌘N / Ctrl+N new chat, ⌘⇧N / Ctrl+Shift+N new project, Esc stops an answer. No ⌘K project switcher: ⌘K is Basecamp's own search.
- Light and dark themes (1.6): every colour is a token in `Theme.qml` with a light and a dark value; Settings → Appearance chooses Light (default), Dark or Match system, saved in the database (`theme` PROP).
- Fonts (1.6): DM Sans and JetBrains Mono ship in `src/qml/fonts/` (SIL OFL 1.1, licence files beside them), loaded with `FontLoader`. They are fixed-weight cuts (Regular, Medium, SemiBold, Bold, Italic; mono Regular, Bold) made with fontTools from the upstream variable fonts in google/fonts, renamed to one family each so every platform groups the weights.
- Accessibility (1.6): custom buttons (`PillButton`, sidebar rows, chat cards, menus, the model picker) set `Accessible.role`, a name and `Accessible.onPressAction`, so screen readers and other assistive tools can press them; without the press action they announced a button that did nothing.
- Every error says what happened and what to do ("Ollama isn't running: start it and press Retry").

---

## 7. Repository layout

Since 0.4.0 the repository builds two packages: the app (root flake) and its core module (`core/` flake).

```
locobrain/
├── flake.nix, flake.lock, metadata.json     the app (ui_qml, logos-module-builder 0.4.0, pinned)
├── CMakeLists.txt                           the app's thin backend
├── .github/workflows/ci.yml     tests, both .lgx for macOS + Linux, releases
├── icons/icon.png
├── README.md                    product design
├── docs/
│   ├── DEVELOPMENT.md           this guide
│   ├── HEADLESS.md              running the core without a window (servers, owner key, read grants)
│   └── 0.4.0-plan.md            the 0.4.0 plan and what each step did
├── contracts/
│   └── locobrain_core.lidl      the core's interface, vendored for the app
├── src/                         the app
│   ├── locobrain.rep            backend ↔ view contract (unchanged by 0.4.0)
│   ├── locobrain_backend.{h,cpp}  forwards every SLOT to locobrain_core; copies its properties into PROPs
│   └── qml/                     the view (Main, Store, pages and cards)
├── core/                        the core module locobrain_core (its own flake, metadata.json, CMakeLists.txt)
│   ├── contracts/               ai_gateway_core.lidl, storage_module.lidl (vendored, optional dependencies)
│   ├── src/
│   │   ├── locobrain_core_impl.{h,cpp}  the module's API: one method per SLOT, caller check, Engine thread
│   │   ├── engine.{h,cpp}, engine_props.h   the engine (was the app's backend before 0.4.0)
│   │   ├── gateway.*, logos_gateway_transport.*   AI Gateway client
│   │   ├── backup.*, logos_storage_transport.*    Logos Storage backups
│   │   ├── mcp.*, mcp_server.*  the agent door: tools, owner tools, socket
│   │   ├── data_location.*      data folder + copying an older database in
│   │   └── server_settings.*    server.json and the passphrase file
│   └── lib/locobrain_core/      C++20 + SQLite (SQLCipher); no Qt
│       ├── include/locobrain_core/  db, migrations, store, prompt, turns, text, info, memory, importer, ollama, facts, map, access, crypt
│       ├── src/
│       └── tests/
├── tests/
│   ├── markdown.test.js         node tests/markdown.test.js
│   └── backend/                 gateway, data folder, server settings (scripts/test-backend.sh)
└── scripts/
    ├── test-core.sh             build and run locobrain_core tests
    └── test-backend.sh          build and run tests/backend
```


---

## 8. Phase 1 milestones

Each milestone ends with something runnable. Don't start the next until the current one's checks pass.

| # | Milestone | Done when |
|---|---|---|
| **1.0** ✅ | **Gateway spike** | Section 3 questions answered and written here; a chat call made from `logoscore` returns streamed text from a local Ollama model. |
| **1.1** ✅ | **Module skeleton** | `nix build` succeeds; `nix run` opens an empty LocoBrain view in Basecamp; logs show `[locobrain]` startup. |
| **1.2** ✅ | **Core stores** | `locobrain_core` creates the DB with migrations; project/conversation/message CRUD; prompt assembly with history budget; `scripts/test-core.sh` passes. |
| **1.3** ✅ | **Projects in the UI** | Sidebar lists projects; create, rename, delete and instructions work and survive a restart. |
| **1.4** ✅ | **Chat end to end** | Send a message, see the answer stream, stop it, retry it; history persists; a crash mid-stream leaves the message as `stopped`. |
| **1.5** ✅ | **Gateway states** | Missing gateway, no provider, model missing and provider down each show the right screen or message; *Check again* recovers without restart. |
| **1.6** ✅ | **Polish** | Markdown + code blocks, keyboard shortcuts, dark theme (light is the default), empty states, auto-titled conversations (first user message, trimmed; model-generated titles optional). |
| **1.7** (backend module ✅ in Basecamp 0.4.1; CI ✅; released as `v0.1.3`, 2026-12-07; catalog and clean install to do) | **Package and ship** | `.lgx` builds for macOS arm64 and Linux x86_64; CI green; listed in `bristin-catalog`; installs and runs on a clean Basecamp alongside AI Gateway. |

**Phase 1 is done** when someone who isn't us installs LocoBrain from the catalog, follows the setup screen, and has a saved multi-turn chat with a local model.

---

## 9. Phase 2 and 3: memory and agents

Decided 2026-12-07: LocoBrain 0.1.3 (tag `v0.1.3`) is the Phase 1 release, chat only. Memory starts with **0.2.0** (2.1); each later milestone is a new 0.2.x. The agent features (Phase 3) follow. Each milestone ends with something runnable in Basecamp.

### What the platform gives us (checked 2026-12-07)

| Piece | What we found | Consequence |
|---|---|---|
| **AI Gateway** (core 0.1.10) | Chat only, no embeddings method | Embeddings straight from Ollama's local API (`POST /api/embed`, `nomic-embed-text`), optional: keyword search works without it |
| **Basecamp sandbox** (0.4.1+) | App QML may import only `QtQuick`, `QtQml`, `QtCore`, `Qt.labs.folderlistmodel`, `Qt.labs.qmlmodels`: no `QtQuick.Dialogs`, so no system file dialog | Folders are picked with LocoBrain's own folder browser, listed by the backend |
| **Core modules** (`logos-liblogos`) | Run as ordinary subprocesses, no file sandbox | The backend can read the folder the user picks; macOS may ask once before it reads Desktop, Documents or Downloads |
| **SQLCipher** (nixpkgs) | Built with the same flags as nixpkgs' SQLite, FTS5 included; API-compatible | Encryption at rest without losing keyword search |
| **Logos Storage** (`storage_module` 3.1.0) | `uploadUrl(file)` → CID; `downloadToUrl(cid, file)`; `namePublish(label, cid)` / `nameResolve` (a stable name that points at the latest CID); events for progress and completion; `advertise=false` keeps a dataset off the DHT | Encrypted project backups: upload the encrypted snapshot, keep the CID, publish "latest" under a name |
| **Logos Delivery** (`delivery_module` 0.4.0) | `send` / `subscribe` on content topics; reliable channels (`channelCreate`, `channelSend`, `channelMessageReceived`); depends on `rln_module` | Device sync and sharing: announce new backup CIDs to your other devices or a peer, payload encrypted end to end |

### Milestones

| # | Milestone | Done when |
|---|---|---|
| **2.1** ✅ (Basecamp 0.4.1, 2026-12-07; search re-ranked after testing) | **Sources and keyword memory** | A project has a Memory section: add notes, import a folder or repo (own folder browser; text and code files only; `.gitignore`, `.git`, `node_modules`, build outputs skipped; size limits), refresh and delete. Files are split into passages indexed with SQLite FTS5. Each chat turn searches the project's memory and puts the best passages in the prompt; answers show the sources they used, and a source opens the passage. Search box in the Memory section. Import runs in the background with progress and Cancel. |
| **2.2** ✅ (Basecamp 0.4.1, 2026-12-07) | **Meaning search** | If Ollama has an embedding model (`nomic-embed-text`), passages are embedded in the background and search combines meaning and keywords (reciprocal rank fusion). Without it, keyword search as in 2.1, and Settings says how to turn meaning search on. `embedding_model` stored per passage; switching model re-embeds. |
| **2.3** (built 2026-12-07, testing in Basecamp; 0.2.2) | **Remembered facts, self-learning, automatic refresh, memory map** | After each answer a local model proposes facts, checked against what the user said and the cited passages; per project: off, ask first (review list: accept, edit, reject) or automatic. "Remember this" on any answer. Accepted facts go into prompts ahead of passages and show in sources. Facts keep their source (which chat, which message). Imported folders refresh by themselves (every 5 minutes and when a project opens). The memory map (pulled forward from 2.5): topics found by meaning, documents, links, facts. |
| **2.4** (built 2026-12-07; 0.2.3) | **Encryption at rest** | The database is SQLCipher (AES-256, 4.5.7, built with FTS5). **Passphrase only for now**; the OS keychain is not used. Settings → Security turns it on: the plain database is copied to an encrypted file, checked (integrity, row counts, search index), swapped in, and the plaintext overwritten and deleted. On each start an encrypted database stays locked until the passphrase is typed; Lock now, Change passphrase. No reset: a forgotten passphrase can't be recovered. |
| **2.6** (built 2026-12-07; 0.2.4) | **Backup to Logos Storage** | Settings → Backup. The backup is the already-encrypted database: a consistent copy is made with SQLite's online backup API (same key, no -wal), checked, uploaded with `uploadUrl(advertise=false)` so it is stored on this node only and not announced to peers, then named `locobrain-backup` with `namePublish`. The newest 3 are kept (older ones `remove`d); the list lives in `backups.json` beside the database. Restore downloads the newest, opens it with the passphrase typed (wrong passphrase or a damaged or newer-schema file changes nothing), keeps the current database as `.before-restore`, swaps the backup in and reopens. Refused when encryption is off. Uses Storage only if it is already running (never starts or configures it). Optional daily automatic backup, only when something changed. |
| **3.1** (built 2026-12-08; 0.3.0) | **Local MCP** | Projects are **Private** (default; every agent refused) or **Connectable**. Project page → Agents: make it Connectable (with a warning that what an agent reads goes to its model provider), then Connect an agent: a name, Read only or Read and suggest facts, and an expiry. The token (`lbk_` + 192 random bits) is shown once with a paste-ready `claude mcp add …` command and settings JSON for other clients; only its SHA-256 is stored. While unlocked and some project is Connectable, the backend listens on an owner-only Unix socket (private 0700 folder under the temp folder; no network port). The `locobrain-mcp` helper bridges an agent's stdio to that socket. It is a ~25-line shell script (`sh`, `sed`, `nc -U`) that LocoBrain writes into its own data folder and refreshes when it changes (0.3.1): the first Basecamp build showed the lgx packager ships only libraries, so a compiled helper never arrived. `tools/locobrain-mcp.cpp` stays as a compiled equivalent for development. Tools: `recall` (keyword + meaning search; facts and cited passages), `get_project_context`, `list_memories`, and `remember` (read-write only; lands as a **candidate** fact marked "Suggested by <agent>", never active). Every call re-checks the connection (revoked, expired, project switched to Private, locked → refused and closed). Requests run on one worker thread with its own database connection. |
| **3.2** (built 2026-12-08; 0.3.0) | **Access log** | Every connect, search, read and suggestion is logged per project with agent, action, what was asked (clipped to 200 bytes), outcome (ok, turned down, failed) and time; shown under Agents → Activity; the newest 5,000 are kept; Clear. Revoke or remove a connection from the same card. |
| **2.5** | **Memory browser and graph** | Browse, edit and delete sources and facts; deleting a source removes what came from it. Entities and relations are extracted with the facts and added to the map (2.3 has topics and documents, not entities). |
| **2.6** | **Backup to Logos Storage** | Back up a project: encrypted snapshot (key never leaves the device) uploaded with `advertise=false`; CID and time recorded; "latest" published under a name. Restore from a CID or name on any machine with the key. `storage_module` is optional: without it, the button explains what to install. |
| **2.7** | **Sync over Logos Delivery** | Link another device: after a backup, LocoBrain announces the new CID on the project's private channel; the other device fetches it from Logos Storage and merges. Payloads are encrypted for the linked devices only. Then: share a project read-only with a peer the same way. |

**Phase 3, agents (right after 0.2.0):**

| # | Milestone | Done when |
|---|---|---|
| **3.1** | **Local MCP** | `locobrain-mcp` (stdio, C++) gives an agent `recall`, `remember`, `list_sources` for one project. Projects are **Private** (refuses all agents) or **Connectable**; connecting creates a per-agent, per-project token (read-only by default, expiring, revocable). Copy-paste setup for Claude Code and other MCP clients. Agent writes land as candidate facts. |
| **3.2** | **Access log** | Every agent read and write recorded (which agent, which project, what was asked); shown per project; revoke from there. |

### Decisions for Phase 2

- **One database, project-scoped rows.** Sources, passages and facts carry `project_id`; every query filters by it, so memory never crosses projects.
- **Keyword search first.** FTS5 needs no model, works offline at once and finds exact names ("PR #58"). Meaning search (2.2) is added on top, not instead.
- **Passages, not whole files, go to the model.** Small local models have short contexts (Ollama's default is 4096 tokens): about 1500 tokens of memory per turn, at most two passages per file.
- **Citations are stored with the answer** (`messages.citations`, JSON), so a chat reopened later still shows its sources even if a file changed.
- **Import never follows symlinks** and reads only the folder the user picked. Paths and file contents never appear in logs.
- **Logos Storage and Delivery are optional dependencies**, so LocoBrain still installs and chats without them.

## 10. Engineering rules

**Privacy (non-negotiable)**
- No network access except to AI Gateway (and, later, Logos Storage/Delivery). No analytics, telemetry, crash reporting or update pings.
- **Never log message content, project names or instructions.** Log ids, sizes, timings, states.
- Data folder `0700`, files `0600`.
- Nothing is sent to a remote provider unless the user chose one in AI Gateway; LocoBrain itself never picks a remote provider.

**Code**
- `locobrain_core` has no Qt and no UI dependency; anything testable lives there.
- Only `src/gateway.*` talks to models (through AI Gateway).
- DB and gateway calls never run on the UI thread.
- JSON across module and view boundaries; `{"error": "..."}` for failures.
- Logs prefixed `[locobrain]` on the host's stderr.

**Workflow**
- `master` is PR-only; work on `feat/<milestone>-<topic>` or `fix/<topic>` branches.
- Small commits; check the diff before committing.
- Every milestone PR updates this guide (status, decisions, answers).
- Tag releases `vX.Y.Z`; release notes list user-visible changes.

---

## 11. Build, run, test

Fill in exact commands as milestones land.

```bash
nix build -L                    # build the module
nix run                         # run LocoBrain in a standalone Basecamp window
./scripts/test-core.sh          # locobrain_core unit tests
./scripts/test-backend.sh       # AI Gateway client + data-folder tests (Qt)
node tests/markdown.test.js     # safe Markdown tests
./scripts/dev-instance.sh       # isolated instance (own LOGOS_USER_DIR)
nix build .#lgx-portable        # the app's Basecamp package
nix build ./core#lgx-portable -o result-core   # the core module's package (0.4.0)
```

**Since 0.4.0** there are two packages. In Basecamp install the core first, then the app (from the catalog, installing the app pulls the core). The engine's log lines come from `[locobrain_core]`; the app's from `[locobrain_backend]`. Without a window: [HEADLESS.md](HEADLESS.md).

Local model setup for development:
```bash
# install Ollama, then
ollama pull <8B instruct model>        # chat (pick from Ollama's library)
ollama pull nomic-embed-text           # embeddings (Phase 2)
```
Then install AI Gateway in Basecamp and point it at Ollama.

Never run two instances on the same data folder.

**Testing chat (1.4).** Under `nix run` the chat screen shows "AI Gateway isn't running" and won't send: correct there. To chat, build the package and install it in Basecamp next to AI Gateway:
```bash
nix build .#lgx-portable -L     # → result/*.lgx
```
Then in Basecamp: Package Manager → install from file → the `.lgx`. Ollama must be running with a model pulled (`ollama pull qwen2.5:0.5b`) and connected in AI Gateway → Connectors.

**Moving to builder 0.4.0 (1.7).** After pulling the flake change, update the lock once: `nix flake update logos-module-builder`. Check the package carries the backend module: `tar -tzf result/*.lgx | grep _backend_plugin`. In Basecamp's log, look for `Module loaded: locobrain_backend` and no `DEPRECATED` line for LocoBrain. `nix run` can't test LocoBrain any more (it can't bundle AI Gateway, which LocoBrain depends on); test in Basecamp.

**2.1 memory, checked before hand-off (2026-12-07):** `locobrain_core` tests (1,276 checks: splitting, search terms, FTS query escaping, notes, scoped search, cascade deletes keeping FTS in step, citations on turns and retries, folder import with skip rules, `.gitignore`, symlinks, limits, refresh diffs, cancel, interrupted imports) under g++ with address and undefined-behaviour sanitizers and `-Werror`, and clang; a backend smoke test through the real `LocobrainBackend` (notes, folder picker, background import and refresh on their own thread, refusals while importing, search, a turn whose prompt and saved answer carry the passages, close during an import) with sanitizers; the QML driven offscreen against a fake backend (project memory card, search, picker, import progress and cancel, note dialog, answer with source chips, passage view) plus the earlier chat scenarios.

**Testing 2.1 in Basecamp:** build and install as before (`git add -A`, `nix build .#lgx-portable -L`, install the `.lgx`; it says 0.2.0). Open a project → **Import folder** → walk to a repo (e.g. Forumer) → *Import this folder*; watch the progress, then search the memory box and ask a chat something only the repo knows. The answer shows **From memory** chips; click one to see the passage. In the log: `import done (…): N added, …` and `turn started …, N memory passage(s)`; never file names or text.

**2.2 meaning search, checked before hand-off (2026-12-07):** `locobrain_core` tests (1,355 checks; new: `/api/tags` and `/api/embed` parsing including malformed and truncated replies, the HTTP client against a fake server on a local socket with Content-Length, chunked, short, hanging and refused replies, cancellation within 100 ms, non-loopback addresses refused, `OLLAMA_HOST` handling, vector storage and progress, project-scoped vector search above the floor, other models and dimensions ignored, fusion order, a turn citing a passage that shares no words with the question, follow-up and retry query text) with sanitizers and `-Werror`, and clang; the backend smoke test against a fake Ollama (background indexing to `ready`, a turn whose question is embedded and cites by meaning, "hi" not embedded, model removed → `noModel` and keyword fallback, back again); the QML harness (Settings card in every state, memory card line).

**2.2 after the first Basecamp test (2026-12-07):** indexing worked (977 passages in about a minute) but every question hit the 4 s limit (`question not embedded (timed out waiting for Ollama)`), so chats used keywords only; and "latest version" got the right file but a passage without the version in it. Fixed as above (turn in two steps; heading chains); re-checked with the core tests (1,360), the backend smoke test (searching phase, Stop and closing during it, retry) and the QML harness.

**Testing 2.2 in Basecamp:** `ollama pull nomic-embed-text`, build and install (0.2.1). Settings → **Meaning search** goes *Preparing…* then *On*; the memory card says *Meaning search on*. Press **Refresh** on an imported folder once (re-splits it with heading chains, then re-embeds). Ask something in different words from the files ("how do posts reach other people?"): the answer first shows *Searching memory…*. In the log: `meaning search on: nomic-embed-text:latest, N passage(s)` and `turn started …, N memory passage(s) (keywords + meaning)`. Stop Ollama: the card says keyword search, chat still works.

**2.3 facts, auto-refresh and map, checked before hand-off (2026-12-07):** `locobrain_core` tests (1,465 checks; new: migration 3, fact storage and dedup, picking facts for a question, the learning prompt, parsing model replies (tags, bullets, quotes, `[n]` markers, questions, length), vetting against the user's words and the sources, the chat-model choice, `/api/chat` against the fake server, `\u` escapes; unchanged files not read on refresh while a same-size change still is; the map by meaning and by folder, names, links, fact placement, no overlaps, same layout twice, the cap) with sanitizers and `-Werror`, and clang `-Wall -Wextra`; the backend smoke test against a fake Ollama (learning in review, auto and off; guards; accepted facts in the prompt and the citations; Remember, duplicates, edit, forget; quiet refresh on project open; a manual refresh taking over; the map and a file's passages); the QML harness (project page with facts in every mode, accept/reject, Remember this, the map in light and dark, topic, document and folder selection, Show on map, back).

**2.4 encryption at rest, checked before hand-off (2026-12-07):** core: a new database created encrypted shows no readable text and refuses no key or a wrong key; a plain database is encrypted in place (data, keyword search and writes survive, owner-only file, no plaintext left, `.plain.old`/`.enc.tmp` gone, refuses to run twice); change passphrase (wrong current refused, old one stops working); quotes and non-ASCII bytes in a passphrase (1,504 checks, sanitizers, `-Werror`). Backend smoke test (ASan/UBSan): enable, change, lock, unlock, wrong passphrase, nothing works while locked, a folder import on its worker thread with the key, and a restart that stays locked. QML harness: lock screen, Security card (short and mismatched passphrases, change, Lock now clears the screen), light and dark.

**2.6 backup to Logos Storage, checked before hand-off (2026-12-07):** core: snapshot of a live encrypted database opens with the same passphrase, has no -wal and 0600 permissions, a wrong passphrase, junk and a newer schema are reported (1,518 checks). Backend smoke test with a scripted fake Storage module: ciphertext only reaches Storage, history keeps 3 and removes older, one operation at a time (lock and passphrase change refused meanwhile), restore replaces newer data and keeps `.before-restore`, wrong passphrase changes nothing, stopped / not answering / failing upload, automatic backup (off by default, skips when nothing changed). QML harness: Backup card states, restore form, light and dark. Not yet seen against a real Storage node.

**3.1 / 3.2 agents, checked before hand-off (2026-12-08):** core: SHA-256 against the FIPS reference vectors (including 1,000,000 × "a"), connections (Private refused, token stored only as a hash, expiry, revoke, Private switch shuts the door at once), the log (newest first, clipped on character boundaries, pruned), an agent's fact carries its author (1,583 checks). Backend smoke test (ASan/UBSan) with the REAL helper binary over the REAL socket: socket and folder owner-only, wrong or revoked token refused with a readable reason, initialize/ping/tools/list/tools/call, recall finds a note, read-only `remember` turned down and logged, read-write `remember` lands as a candidate under the agent's name and a duplicate is not added, revoke cuts an open session, switching to Private cuts it and the door closes when no project is Connectable, lock closes the door and unlock reopens it, the token never appears in the database file. QML harness: Agents card (Private, confirm, form, token panel, activity, revoke, light and dark). The 0.3.0 Basecamp build showed the lgx drops a compiled helper (library files only), so 0.3.1 writes a shell-script helper itself; the smoke test also runs that script (initialize, recall, wrong token, missing socket). **Not yet seen**: a real Claude Code connection.

**Build notes (2.4):** `lib/locobrain_core/cmake/FindSQLCipher.cmake` finds SQLCipher; all code includes `locobrain_core/sqlite.h` (which pulls `<sqlcipher/sqlite3.h>` with `SQLITE_HAS_CODEC`). Ubuntu's `libsqlcipher-dev` has no FTS5, so CI builds SQLCipher v4.5.7 from source (cached) and points `CMAKE_PREFIX_PATH` at it. In Nix, `metadata.json` uses `sqlcipher` and `openssl` (nixpkgs builds SQLCipher with FTS5; check on first build). The passphrase is held in the backend's memory while unlocked and overwritten on lock/exit.

**Testing 2.3 in Basecamp:** build and install (0.2.2). Have a chat model and `nomic-embed-text` in Ollama.
1. *Auto-refresh:* open the project (log: nothing, or `auto-refresh done (…): N added, N updated …` if files changed). Edit a file in the imported folder, wait up to 5 minutes or reopen the project: a toast says what changed.
2. *Learning, Ask me first:* ask something and state a fact in the question ("we picked SQLite for local storage, why?"). After the answer, the log shows `learned from answer … with <model>: N proposed, N kept, N to review`; the project page lists it under *to review*. Accept one, reject one.
3. *Automatically:* switch the mode, say something new; it shows as remembered without review. *Off:* nothing is learned.
4. *Remember this* under an answer; *+ Fact* on the project page. Ask a question the fact answers: the answer shows a ★ source.
5. *Map:* **Map** on the Memory card (log: `memory map: meaning, N topic(s) …`). Click a topic, a document, a passage. Click the folder row on the project page (its files outlined); from a chat source, *Show on map*.

**2.3 after the first Basecamp test (2026-12-07):** learning ran but kept nothing (`0 proposed`). qwen2.5:3b copied the user's question as its `USER:` line ("we picked SQLite for local storage, why?", dropped as a question) and wrote `SOURCES:` as a heading over `- **Label**: text` bullets (dropped as untagged). The parser now cuts a short question tail off a statement, lets a bare `USER:` / `SOURCES:` line tag the lines under it, and drops bold labels; the prompt asks for statements and shows the one-line format. That reply now gives three facts, all passing the checks. The map: a click on a document also reached the topic and the map behind it, so the selection was cleared at once (green links and side panel gone); one MouseArea now owns pan and click, and a click is matched in map coordinates (fact, then document, then the round topic blob). The QML harness now clicks with a real mouse.

**CI (1.7, `.github/workflows/ci.yml`).** On every push to `main` and every pull request:
1. **Tests** (Ubuntu, plain apt packages, `LOCOBRAIN_NO_NIX=1`): `tests/markdown.test.js`, `scripts/test-core.sh`, `scripts/test-backend.sh`.
2. **Package** on macOS (Apple silicon, variant `darwin-arm64`) and Linux (x86_64, variant `linux-amd64`): `nix build .#lgx-portable` with Logos' binary cache read-only (`logos-co/setup-nix-cache-action`, no tokens), then checks the `.lgx` holds the backend module and its variant, and uploads `locobrain-<version>-<variant>.lgx` plus a `.sha256` as run artifacts.
3. **Release**, only for a tag `v<version>`: the tag must match `metadata.json`'s version; publishes a GitHub release with both packages.

To ship a version: bump `version` in `metadata.json`, commit, then `git tag v0.1.3 && git push origin main v0.1.3`.

**1.7 backend move, checked in Basecamp 0.4.1 (2026-12-07):** the log shows `Module loaded: locobrain_backend`, `database copied from the pre-1.7 folder`, no `DEPRECATED` line; chat, Stop, Retry work; `Module unloaded: locobrain_backend` on close. Harmless log lines: intents_module can't read `plugins/locobrain/locobrain_backend/metadata.json` (info level; Basecamp looks for a per-module folder the `.lgx` doesn't use), and after Stop AI Gateway logs `QIODevice::read … device not open` (its own HTTP reply being cancelled).

**1.7 backend move, checked before hand-off:** `tests/backend` (Gateway against a scripted fake AI Gateway: double encoding, host notice, refresh, watchdog, stream, stop, errors; data-folder move: consistent copy with an open WAL, 0600, never overwrite, symlinks refused); a backend smoke test wiring `LocobrainBackend` the way the host does (`_logosCoreSetContext_`) with the real `LogosGatewayTransport` over a stub of the generated wrapper (same signatures the generator emits); g++ and clang, `-Werror`, address/UB sanitizers; QML driven offscreen against a fake backend speaking the new contract.

**1.6 verified in Basecamp 0.4.1 (2026-12-06):** formatted answers with code blocks and Copy, dark theme kept after a restart, ⌘N and Esc, bundled fonts.

**1.5 verified in Basecamp 0.4.1 (2026-12-06):** LocoBrain alone reaches AI Gateway (dependency), ready without opening AI Gateway's app; Ollama stopped gives "Couldn't reach the model runtime…" with *Connection refused* under it; chat works again once Ollama is back.

**Verified in Basecamp 0.4.1 (2026-12-06):** chat with `qwen2.5:0.5b` through AI Gateway (Ollama connector), streaming, Stop, Retry, delete, and chats surviving a restart.

**What was checked before hand-off (1.4):** `locobrain_core` tests (g++ with address and undefined-behaviour sanitizers, and clang); the backend compiled against Qt 6.4 + QtRemoteObjects with the real `logos_ui_plugin_context.h` and run through every SLOT in a smoke test (sanitizers on); every QML file through `qmllint`; and the real QML driven offscreen against a fake backend and a fake AI Gateway that streams: send, stream, save, stop, retry, error, blocked, new/empty chats.

**`nix run` is not your Basecamp.** It starts a standalone Logos host with its own session folder (`~/Library/Application Support/Logos/LogosStandalone` on macOS) and only LocoBrain loaded, so **AI Gateway isn't there**: the gateway row shows "Not found", which is correct. Use `nix run` for UI and storage work; to test chat, install the built package into Basecamp itself (`nix build .#lgx-portable`, then install the `.lgx`), where AI Gateway is installed. Its data then lives under `…/Logos/LogosBasecamp/module_data/locobrain/`.

---

## 12. Decisions log

| Date | Decision | Why |
|---|---|---|
| 2026-12-06 | Name: **LocoBrain** | — |
| 2026-12-06 | Product first: private assistant with project memory; layer for other agents later | Useful on day one; doesn't depend on other apps adopting it |
| 2026-12-06 | Models through **AI Gateway** first; Venice later as an optional provider | Basecamp-native, local by default, no account needed |
| 2026-12-06 | **Ollama** as the local runtime behind the gateway for v0 | Chat + embeddings, local-only by default, easy install |
| 2026-12-06 | Private by default; external agents opt-in per project (Phase 3) | Enforceable privacy promise |
| 2026-12-06 | MCP will be local only (stdio default, loopback fallback); nothing hosted | No servers, no open ports |
| 2026-12-06 | Phase 1 = chat + Basecamp UI; memory later | Ship something usable first |
| 2026-12-06 | **C++20 for all backend code** (core library, Basecamp backend, gateway client, MCP helper); replaces V1's Rust proposal | Matches the Logos module toolchain; proven in Forumer and DhunTwin |
| 2026-12-06 | Phase 1 ships as one `ui_qml` module with `locobrain_core` inside (Forumer pattern) | One package; core can become its own module later |
| 2026-12-06 | Prompt history keeps complete and stopped answers, drops failed ones and empty placeholders, and never starts with an answer whose question was cut; budget ≈ 4 bytes/token, 3000 tokens by default | Small local models have short contexts; a stopped answer is what the user saw |
| 2026-12-06 | Retry deletes the failed or stopped answer and asks again | Keeps one answer per question in the history |
| 2026-12-06 | ~~Model client in QML (`GatewayClient.qml`, `logos.callModuleAsync`)~~ superseded in 1.7 | AI Gateway's source isn't published, so no typed C++ wrapper at the time; this is how AI Gateway's own view calls the core |
| 2026-12-06 | Every LocoBrain request sends `minPrivacy: "local"` | The core never routes below the requested tier, so this enforces local-only |
| 2026-12-06 | Embeddings (Phase 2) from Ollama directly | AI Gateway core 0.1.10 has no embedding method |
| 2026-12-07 | Encryption at rest (2.4) uses a passphrase only, SQLCipher, whole database | The keychain adds platform code and a second failure mode; a passphrase works the same everywhere and is what a later multi-device sync can rely on. Cost: the user types it at each start, and there is no recovery |
| 2026-12-07 | Backups (2.6) are this-device only (`advertise=false`) and are the encrypted file | Nothing readable leaves the database, and no peer is told the backup exists. Cost: a lost device means the backup is lost too until multi-device sync (2.7) exists |
| 2026-12-08 | Delivery sync (2.7) postponed; MCP (3.1) and the access log (3.2) first | Sync needs RLN membership, serves few users and risks data loss in merging; MCP is what makes the memory useful outside the app |
| 2026-12-08 | Helper is a shell script LocoBrain writes itself, not a compiled binary | The lgx bundler ships libraries only (seen in the 0.3.0 build); `nc -U` is on macOS and Linux |
| 2026-12-08 | Multi-device by backup ID, no sync (0.3.3): a Backup switch "Let my other devices download my backups" (off by default; on = `advertise=true`), the newest ID is shown with Copy, and "Restore from an ID" fetches a backup by CID through Storage | Gives a second device the data without Delivery or a merge rule; the file is the encrypted database, so the ID alone reveals nothing; the other device must be online and have shared that backup |
| 2026-12-08 | UI refresh (0.3.2, QML and assets only) | New logo as app icon and in-app mark; all icons drawn in code (`Glyph.qml`), no emoji or glyph fonts; Private is a red-outlined pill (`StatusPill.qml`), Connectable green; softer dark theme; hover, press, fade and dialog transitions | The backend was not touched |
| 2026-12-08 | Agent door is an owner-only Unix socket plus a bridge helper; loopback HTTP is not built yet | Matches the "no open port" promise; HTTP stays a documented fallback for clients without stdio |
| 2026-12-08 | The socket exists only while unlocked and some project is Connectable | A Private-only user never has a door at all |
| 2026-12-09 | License: MIT OR Apache-2.0 (`LICENSE`, `LICENSE-MIT`, `LICENSE-APACHE`) | The dual license Logos projects and Shrooms use; asked for first in the Shrooms integration plan (#2, #6) |
| 2026-12-09 | Recall says how well each passage matches (strong / partial) and leaves weak ones out; with nothing left it says so and tells the agent not to answer from memory (0.3.4, #8) | A weak hit only shares a common word: keyword coverage is weighted by how telling each word is (rare words count most), meaning hits by cosine (≥ 0.55 partial, ≥ 0.65 strong) |
| 2026-12-09 | A passage that is a word list (quoted words, or a word or two a line) counts a quarter of its keyword coverage (0.3.4) | Found testing with Claude Code: a word list in the Forumer code has "recipe", "rice" and "chicken", so it matched a question about a recipe |
| 2026-12-09 | Recall never cuts a passage (limit above the splitter's 2400-byte maximum) and gives each a passage number; `read_passage` returns it with up to 3 neighbours from the same file (0.3.4, #9) | An agent can read on instead of guessing what was cut |
| 2026-12-09 | Recall's budget grows with `k` (700 tokens a passage) (0.3.4, #10) | A fixed budget made `k` above 4 mostly ignored |
| 2026-12-09 | YAML front matter is not indexed (0.3.4, #11) | Metadata for site generators, not text: it matched questions it doesn't answer. Needs a "key: value" line, so a rule at the top of a file stays |
| 2026-12-09 | The helper feeds `nc` through a private fifo and exits when the agent closes stdin (after up to 3 s for the last reply) or when LocoBrain closes the connection (0.3.4, #12) | `nc` without `-N` (macOS, OpenBSD) keeps the socket open after its input ends; `-N` isn't on every `nc` |
| 2026-12-09 | The agent's token goes in its environment (`claude mcp add … -e LOCOBRAIN_TOKEN=…`, `env` in the settings JSON), never on a command line; the helper also takes `--token-file` (must be 0600); the panel shows the command with the token masked, Copy copies it whole (0.3.5, #3) | A command line is readable by every local user (`ps`, `/proc`) while the agent runs |
| 2026-12-09 | The helper reaches the socket with `nc -U`, else `socat`, else `python3`, and says which it needs when none is there (0.3.5, #3) | GNU netcat and busybox have no `-U`; minimal containers may have no `nc` at all |
| 2026-12-09 | Needs Basecamp 0.4.1+: README says so, and the start screen says so after 12 s (0.3.4, #7) | Basecamp 0.3.2 never calls `onContextReady()`, so the backend never starts |
| 2026-12-09 | Storage stays a required dependency | `optional_dependencies` doesn't exist in logos-module-builder (checked in the Nix store); every Basecamp with LocoBrain has Storage installed anyway |
| 2026-12-08 | Agent writes are always candidates (no auto-accept) | The user stays the only one who decides what becomes memory; auto-accept can be added per connection later |
| 2026-12-08 | The access log stores what was asked (clipped), inside the encrypted database | The user must be able to see what an agent looked for; it never goes to the app's own log |
| 2026-12-07 | Self-learning (2.3) calls Ollama's `/api/chat` directly, in the background | AI Gateway runs one job at a time: learning through it would hold up the next answer. Still local-only (loopback) |
| 2026-12-07 | Learned facts are kept only if the user's words or the cited passages back them | Small local models invent; a fact must be traceable |
| 2026-12-07 | Memory map built from passage vectors (topics), not entity extraction; entities later (2.5) | Works today with no extra model calls; same picture each time |
| 2026-12-07 | Imported folders refresh by themselves (5 min, project open), skipping files by size and time | Self-learning needs memory that keeps up; checking without reading is cheap |
| 2026-12-06 | UI built from QtQuick primitives (Rectangle/TextInput/TextEdit) plus Popup/ScrollBar from QtQuick.Controls, not styled Controls | Basecamp 0.4.1 limits apps to a set list of Qt modules and the native macOS style rejects customised backgrounds; AI Gateway's view uses the same set |
| 2026-12-06 | QML checked with `qmllint` and rendered offscreen against a fake backend (PySide6) before every hand-off | Catches binding/scope bugs before a Nix build |
| 2026-12-06 | **UI design approved**: light theme, black pill buttons, green accent, details panel (see section 6) | Matches the reference style Bristin chose |
| 2026-12-06 | Turns live in the core (`start_turn`, `retry_turn` in `turns.h`), not the backend | Tested without Qt; the backend only converts to JSON |
| 2026-12-06 | One answer at a time across all chats; other chats show why they can't send | AI Gateway runs one local model; two answers would only queue and confuse |
| 2026-12-06 | A streaming answer is saved every 1.5 s and when it ends | Bounded writes; a crash loses at most 1.5 s, and the answer comes back as `stopped` |
| 2026-12-06 | Chat model: the project's, else AI Gateway's default if it is local, else the first local model | Works with no setup; never picks a remote model |
| 2026-12-06 | A chat made with New chat and left empty and unnamed is deleted when you leave it; other empty chats are kept | No pile of empty "New chat" entries; never deletes something the user named |
| 2026-12-06 | Answers shown as plain text until 1.6 | Qt's `MarkdownText` loads remote images |
| 2026-12-06 | Composer is a plain `TextEdit` in a `Flickable`, not a styled `TextArea` | Same reason as the rest of the UI: Basecamp's macOS style ignores custom backgrounds |
| 2026-12-06 | Gateway status is re-checked automatically (5 s until ready, then 60 s, plus `modelsChanged`) instead of only on Check again | Opening AI Gateway or adding Ollama shows up in LocoBrain without a click |
| 2026-12-06 | **`ai_gateway_core` is a declared dependency**, its contract vendored at `contracts/ai_gateway_core.lidl` (copied unchanged from AI Gateway 0.1.10's package, `assets/lidl/`) and wired in with `dependency_overrides` | Basecamp starts a core module only with an app that depends on it: without this, LocoBrain's calls time out until the user opens AI Gateway's app. Cost: LocoBrain needs AI Gateway installed, and `nix run` (which can't bundle AI Gateway) may not load it. Update the LIDL copy when AI Gateway's core changes its API |
| 2026-12-06 | Own Markdown converter for answers; links are copied, not opened | Qt's `MarkdownText` would render raw HTML and fetch remote images from an answer, which leaks that the user is reading it |
| 2026-12-06 | Bundle the fonts as fixed weights | Variable fonts render unevenly across Qt's font back-ends; ~0.5 MB for both families |
| 2026-12-06 | Light theme stays the default; dark and "match system" are opt-in | Matches the approved design; Basecamp itself is dark, so a user may well want dark |
| 2026-12-06 | **1.7: backend runs as a core module** (`"backend": "module"`, builder 0.4.0, `LogosModuleContext`); the Model client moves into it (`src/gateway.*`) | ui-host backends and QML calls into the core are deprecated and removed in the next breaking release; a module backend also gets a host data folder and an unload hook. The vendored LIDL (1.5) gives the typed C++ wrapper that wasn't possible in 1.4 |
| 2026-12-06 | AI Gateway stays a required `dependency`, not `optional_dependencies` | Required is proven to start AI Gateway's core with LocoBrain in Basecamp 0.4.1; optional ("loaded with this module when installed; never required") would let LocoBrain load without AI Gateway, once a Basecamp is confirmed to honour it |
| 2026-12-06 | Phase 1 stores data unencrypted (0600 file), encryption arrives in Phase 2 | Key-management choice belongs with the memory work; schema and storage sit behind one interface so the switch is contained |
| 2026-12-09 | **0.4.0: the engine moves into its own core module `locobrain_core`**; the app's backend forwards each SLOT and copies properties on `changed(name)` events | Agents keep their door when the window closes, and a server can run LocoBrain with no window (#4). The QML and `.rep` stay as they were |
| 2026-12-09 | The core answers only `locobrain_backend` (`logos::currentCaller()`); its events carry property names, never content | Any module can see events; the memory must not leak through them |
| 2026-12-10 | First start copies the newest database from `module_data/locobrain_backend/<instance>` (plain with VACUUM INTO, encrypted byte for byte with its -wal) plus `backups.json`; the source opens read-write, never created | A read-only connection can't use a database left with a -wal file |
| 2026-12-10 | Closing the window locks the core, unless it was unlocked from the passphrase file | Before 0.4.0 closing the app locked it; with a passphrase file the owner chose to stay open |
| 2026-12-10 | `server.json` (core data folder): `passphraseFile` (ours, not a symlink, 0600/0400), `ollama` (loopback only) | Unattended unlock is a knowing choice; the passphrase never reaches a log |
| 2026-12-10 | AI Gateway and Storage are `optional_dependencies` of the core (the app still depends on them) | The core loads on a server without them; Basecamp still installs them for the app |
| 2026-12-10 | AI Gateway checks back off while it's missing (5 s doubling to 5 min); its events are subscribed once it answers | Each call to a missing module costs seconds and a log warning |
| 2026-12-10 | Owner key: `owner.key` (`lbo_…`, 0600), hash only in the database, on the agent socket; manages, never reads memory | One door to secure; the key is as strong as the passphrase file next to it |
| 2026-12-10 | Read grants (schema 5): one home project per connection, read-only grants to other Connectable projects with their own expiry; reads logged in the project read | #5; each project's owner sees who read it |

---

## 13. Open questions

| Question | Needed by | Status |
|---|---|---|
| AI Gateway method names, streaming, model list, cancel, errors | 1.0 | Answered (section 3) |
| Does AI Gateway expose embeddings? | Phase 2 | No (core 0.1.10); use Ollama directly (2.2) |
| Default chat model for typical laptops | 1.4 | Dev uses `qwen2.5:0.5b`; LocoBrain uses whatever local model the project or AI Gateway picks (decisions log). A recommendation for users goes in the 1.5 setup screen |
| Backup retention: keep 3? | 2.6 | Chosen as enough to survive one bad backup; make it a setting if people ask |
| Is `storage_module` a hard dependency? | 2.6 | Declared as a dependency so Basecamp installs it; check whether `optional_dependencies` exists on 0.4.1 so people who don't want backup needn't install it |
| Encryption key: passphrase, OS keychain or Keycard? | 2.4 | Leaning OS keychain by default, passphrase optional; Keycard later |
| Memory capture: automatic with review vs explicit save | 2.3 | Both: per project off / review / automatic, plus "Remember this" |
| Which small model learns facts best (qwen2.5:3b vs smaller) | 2.3 | Open: try in Basecamp; the checks stop bad facts either way |
| Can a Basecamp module run in the background and open a socket/port? | Phase 3 | Yes: a core module keeps running after its app closes (0.4.0) |
| How do Basecamp modules identify callers? | Phase 3 | `logos::currentCaller()` during a call (0.4.0) |
| logos-module-builder version to pin (Basecamp 0.4.1) | 1.1 | 0.3.2, same as Forumer 0.3.0 (builds for Basecamp 0.4) |
| Does the core verify `caller`, or can any module claim any name? | Phase 3 | The host fills it from the caller's auth token; a refusal of another module is still to be seen in practice |
| Is `ai_gateway_core` running when only LocoBrain is opened (not AI Gateway's app)? | 1.5 | Without a dependency, no (calls answer with Basecamp's own `{"error":"timeout","module":"ai_gateway_core"}`). With the declared dependency (0.1.1), yes: verified in Basecamp 0.4.1 |
| `LogosUiPluginContext` (ui-host backend) is deprecated: move to `"backend": "module"` + `LogosModuleContext`, which gets a host-provided persistence path | Before 1.7 | Done in 1.7 (LocoBrain 0.1.3); to confirm in Basecamp |
| Does Basecamp 0.4.1 start `optional_dependencies`? | After 1.7 | Builder 0.4.0 and `logosctl` honour them (the core loads without AI Gateway); the app keeps AI Gateway required |
| Similarity floor for meaning search (0.45 for nomic-embed-text) | 2.2 | Set from experience with nomic; tune with real projects (too high: misses; too low: unrelated passages in the prompt) |
| Will AI Gateway add embeddings? | Later | If it does, move embeddings to it so all model traffic goes one way; the loopback-only client stays as the fallback |
