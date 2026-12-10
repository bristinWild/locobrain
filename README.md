# LocoBrain

**A private assistant that knows your stuff.**
LocoBrain is a local-first AI memory app for Logos Basecamp. You create projects, feed them your notes, files and conversations, and LocoBrain turns them into a persistent, searchable memory (facts + a knowledge graph) that you can chat with. When you choose to, you can plug a project's memory into an AI agent over a local MCP connection.

Your memory lives on your machine, is encrypted at rest, and never leaves it unless you explicitly choose that.

> Status: **0.4.0.** Two packages: the `locobrain` app and its core module `locobrain_core`, which holds the memory and the agent door and also runs without a window (servers: [docs/HEADLESS.md](docs/HEADLESS.md)). This document is the product design; some parts (graph view, sync, sharing) are later versions. Build plan and history: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md), [docs/0.4.0-plan.md](docs/0.4.0-plan.md). Items marked **(verify)** still need confirming.

---

## 1. Why LocoBrain

AI models have no memory of their own: every conversation starts blank. The "memory" that makes assistants feel personal is a separate system that saves what matters, finds the relevant pieces later, and adds them to the prompt.

Today that memory almost always lives in someone else's cloud. Your history, your projects, your decisions: all on a company's server.

LocoBrain is the Logos answer to that:

- **Local-first:** storage, retrieval and (by default) inference all run on your machine.
- **Private by default:** a project can't be reached by anything outside the app until you open it up.
- **Owned and inspectable:** you can see every memory, where it came from, which agent wrote it and which agent read it. Edit or delete anything.
- **Bring your own agent:** LocoBrain makes the agents you already use smarter instead of competing with them.

**One line:** Venice-style services make AI *conversations* private. LocoBrain makes AI's *knowledge of you* private and owned by you.

---

## 2. Principles

1. **Product first, layer second.** LocoBrain must be useful on its own (chat with your memory) before it is infrastructure for other agents.
2. **Private is the default; cloud is a choice.** Nothing leaves the machine unless the user opts in for that project, with a clear warning.
3. **Enforce what we promise.** We only promise what LocoBrain itself can enforce (see section 7).
4. **Build on the ecosystem, don't patch it.** LocoBrain uses existing Logos pieces (AI Gateway, Logos Storage, Logos Delivery) through their public interfaces. No PRs to other developers' codebases are required for LocoBrain to work.
5. **Provenance on everything.** Every memory records its source, time, and author (user, built-in chat, or a named agent).

---

## 3. Core concepts

| Concept | Meaning |
|---|---|
| **Project** | The unit of memory and permission. "Forumer", "Solizone", "Personal". Memories never leak between projects. |
| **Privacy mode** | Per project: **Private** (built-in chat only) or **Connectable** (external agents allowed via tokens). Default: Private. |
| **Source** | Anything added to a project: a file, a note, a chat conversation, an agent write. |
| **Chunk** | A piece of a source's text plus its embedding (a numeric fingerprint of meaning, used for search). |
| **Memory** | A fact extracted from sources, e.g. "Forumer syncs posts over Logos Delivery". Has status: candidate, active, superseded, deleted. |
| **Entity / Edge** | The knowledge graph: entities (people, projects, repos, decisions) and their relations ("Forumer → depends on → Delivery"). |
| **Connection** | A permission for one external agent to one project: token, read-only or read-write, expiry. |
| **Access log** | A record of every read and write by any agent. |

---

## 4. What the user does

**Needs:** Logos Basecamp **0.4.1 or newer** (older versions never start the backend, and LocoBrain stays on "Starting…"), with the AI Gateway and Storage modules. Install it from the catalog `https://apps.bristinborah.com/logos-repo.json`. Agents connect through a small helper script that needs `sh` and one of `nc` with `-U` (OpenBSD netcat, the default on macOS, Debian and Ubuntu), `socat` or `python3`.

### 4.1 Create a project
Open LocoBrain in Basecamp, click **New project**, name it. It starts **Private**: nothing outside the app can reach it.

### 4.2 Add knowledge
- Write notes inside the project.
- Drop in files (Markdown, PDF, text, code).
- Import exports (chat logs, bookmarks, docs).
- Just chat: useful facts from conversations become **candidate memories**.

Candidates appear in a review list. Accept, edit or reject. (Default: automatic extraction with review.)

### 4.3 Chat with your memory
Ask: *"Why did we drop the private payment feature for Forumer?"*
LocoBrain finds the relevant facts and passages, answers using a local model through AI Gateway, and shows which sources each part of the answer came from.

### 4.4 Browse and control memory
The memory browser shows every fact and entity, a simple graph view, the source of each item, and which agents read it. Edit, merge or delete anything. Deleting a source also removes what was derived from it.

### 4.5 Connect an agent (optional)
1. Switch the project to **Connectable**. LocoBrain warns: *"Anything a cloud-model agent reads from this project may be sent to that agent's model provider."*
2. Click **Connect agent**, choose the agent (Claude Code, Shrooms Agents, other MCP client), set **read-only / read-write** and an **expiry**.
3. Copy the ready-made command and paste it into the agent's setup.
4. Watch the activity log; revoke the connection at any time.
5. Optionally let the connection **read other Connectable projects** too, each with its own expiry (its writes stay in its own project).

### 4.6 Back up and sync
Encrypt and back up a project to Logos Storage. Restore it on another machine from its content ID with your key. Later: live sync between your own devices over Logos Delivery.

---

## 5. Architecture

Everything below runs on the user's machine.

```
┌──────────────────────────────────────────────────────────────┐
│ LocoBrain UI (Basecamp app)                                  │
│ Projects · Chat · Memory browser · Sources · Connections     │
└──────────────────────────────┬───────────────────────────────┘
                               │
┌──────────────────────────────▼───────────────────────────────┐
│ LocoBrain core module                                        │
│                                                              │
│  Chat orchestrator   Ingestion          Retrieval            │
│  Memory store        Access control     Consolidation        │
│  Model client        MCP server         Logos sync           │
└───────┬──────────────────────┬──────────────────────┬────────┘
        │                      │                      │
┌───────▼───────┐    ┌─────────▼────────┐   ┌─────────▼────────┐
│  AI Gateway   │    │  External agents │   │  Logos network   │
│ (local models)│    │ (opt-in, via MCP)│   │ Storage/Delivery │
└───────────────┘    └──────────────────┘   └──────────────────┘
```

### 5.1 Components

**UI (Basecamp app)**
Projects list and privacy mode, chat per project with citations, memory browser and graph view, sources, connections and activity log, settings.

**Chat orchestrator**
Runs one chat turn: takes the user message → asks Retrieval for relevant memory → builds the prompt (instructions + memory + recent turns + question) → calls the model via the Model client → streams the answer with citations → hands the turn to Ingestion so new facts can be learned.

**Ingestion pipeline**
1. Parse the source (file, note, chat turn).
2. Split into chunks; embed each chunk.
3. Ask the model to extract facts and entities/relations.
4. Produce **candidate memories** for review (or auto-accept, per setting).

**Memory store**
One encrypted SQLite database per user (SQLCipher or equivalent), with `sqlite-vec` for vectors and FTS5 for keyword search. See section 6.

**Retrieval engine**
Hybrid search per project:
- vector search (similar meaning)
- keyword search (exact names like "PR #58")
- graph expansion (neighbours of entities mentioned in the question)

Results are ranked, de-duplicated and packed to fit the model's context budget. Small local models have short contexts, so choosing the right 5–8 items matters more than finding many.

**Consolidation**
Background maintenance: merge duplicate facts; when a fact changes, mark the old one *superseded* (history kept) and link the new one; cascade deletes from removed sources.

**Model client**
The only component that talks to a model. Calls **AI Gateway** (OpenAI-compatible) for chat and embeddings. If the gateway has no embeddings endpoint **(verify)**, embeddings come straight from Ollama's local API (e.g. `nomic-embed-text`), or later from a bundled llama.cpp. One choke point for privacy decisions.

**Access control**
- **Private** project → the MCP server refuses all external connections.
- **Connectable** project → per-agent tokens, scoped to one project, read-only or read-write, expiring, revocable. Tokens stored hashed.
- Every external read/write goes to the access log.

**MCP server**
The door for external agents. Local only (see section 8). Every call passes through Access control first.

**Logos sync**
Encrypts a project snapshot locally, uploads to Logos Storage, records the content ID. Later: device-to-device sync and peer-shared projects over Logos Delivery. The network only ever sees ciphertext.

### 5.2 Stack
All backend code is **C++20**, matching the Logos module toolchain (logos-module-builder, Nix, CMake).
- Engine: `locobrain_core`, a plain C++20 library with no Qt or UI dependency (unit-tested), inside the **`locobrain_core` core module** (since 0.4.0), which runs with or without a window.
- Basecamp app: a thin backend that forwards to the core module, and the QML view, with a Qt Remote Objects (`.rep`) contract between them.
- Storage: SQLite with `sqlite-vec` (vectors) and FTS5 (keyword search); encryption at rest via SQLCipher or libsodium (decided in Phase 2).
- JSON: nlohmann/json.
- Models: AI Gateway (module calls, or its local OpenAI-compatible endpoint); Ollama behind it. If an in-process runtime is ever needed, llama.cpp (C++) fits the stack.
- MCP: JSON-RPC 2.0 over stdio in C++, in the `locobrain-mcp` helper binary shipped with the app.

---

## 6. Data model (v0)

| Table | Key fields |
|---|---|
| `projects` | id, name, privacy_mode (`private` / `connectable`), created_at |
| `sources` | id, project_id, kind (`file` / `note` / `chat` / `agent`), title, path_or_ref, author, created_at |
| `chunks` | id, source_id, project_id, text, embedding, embedding_model, position |
| `memories` | id, project_id, text, status (`candidate` / `active` / `superseded` / `deleted`), source_ids, author, superseded_by, created_at, updated_at |
| `entities` | id, project_id, name, type (`person` / `project` / `repo` / `decision` / …) |
| `edges` | id, project_id, from_entity, relation, to_entity, memory_id |
| `chats` / `messages` | conversation history per project |
| `connections` | id, project_id, agent_label, token_hash, access (`read` / `read_write`), expires_at, revoked_at |
| `access_log` | id, connection_id, project_id, action (`recall` / `remember` / …), query_or_item, timestamp |

Notes:
- `embedding_model` is stored with every vector so the user can switch models and re-embed later.
- Superseded memories are kept (with a pointer to their replacement) so history is auditable; user deletes are real deletes.

---

## 7. Privacy model

### What LocoBrain guarantees (and can enforce)
- **Private projects are unreachable from outside the app.** The MCP server refuses every external call for them.
- **Default inference is local** via AI Gateway with local models.
- **Data at rest is encrypted.**
- **No network port is opened** in the default MCP setup (stdio + owner-only Unix socket).
- **Backups leave the machine only as ciphertext.**
- **Every external access is logged** and can be revoked.

### What LocoBrain cannot guarantee
- **What an external agent does with data it reads.** If Claude Code (or any cloud-model agent) calls `recall`, the results go into that agent's prompt and on to its provider. LocoBrain shows this warning when a project is made Connectable.
- **Which model a connecting client uses.** MCP is an open protocol; a client can claim any name. "Local agents only" cannot be verified for external clients, so it is not offered as a guarantee. The enforceable boundary is **Private vs Connectable**.

---

## 8. MCP interface

One local MCP server ships with LocoBrain. Projects are scopes inside it; "connecting" a project creates a token, not a new server.

### 8.1 Transport
**Default: stdio (no network port).**
The agent launches the bundled helper, which talks to the running LocoBrain core over a Unix socket readable only by the user. The token goes in the agent's environment, never on its command line:

```bash
claude mcp add locobrain-forumer -e LOCOBRAIN_TOKEN=<TOKEN> -- <data folder>/locobrain-mcp --socket <socket> --project Forumer
```

LocoBrain shows this command, filled in, when you connect an agent.

**Fallback: HTTP on loopback only** (designed, not built; for agents that only support HTTP MCP):
- binds to `127.0.0.1`, never `0.0.0.0`
- requires the bearer token on every request
- validates the `Origin` header (blocks browser pages / DNS-rebinding attacks on localhost)

```bash
claude mcp add --transport http forumer-memory http://127.0.0.1:7421/mcp/forumer \
  --header "Authorization: Bearer <TOKEN>"
```

| Exposure | Who can reach it | LocoBrain |
|---|---|---|
| Open port (`0.0.0.0`) | Anyone on the network | Never |
| Loopback (`127.0.0.1`) | Any program on this machine (token + origin check required) | Fallback |
| No port (stdio + Unix socket) | Only the launched helper, only this user | Default |

### 8.2 Tools
| Tool | Access | Description |
|---|---|---|
| `recall(query, k?, projects?)` | read | Hybrid search over the project (and any other projects it may read); returns facts and passages with source references and a passage number. |
| `read_passage(passage, around?)` | read | A passage in full, with the passages around it. |
| `get_project_context(project?)` | read | The project's instructions, remembered facts and sources, and which other projects this connection may read. |
| `list_memories(filter?, limit?, project?)` | read | Browse stored facts. |
| `remember(text)` | write | Propose a new memory in the home project. Lands as a **candidate** attributed to the agent; the user accepts it. |

### 8.3 Read grants (0.4.0)
A connection has one home project and may also **read** other Connectable projects, each grant with its own expiry, revocable at any time. Every call checks the grant and the project again; reads are logged in the project that was read, as "agent (from home project)", and that project lists who may read it.

### 8.4 Owner key (0.4.0)
`owner.key` (mode 0600, in the core's data folder; only its hash is stored) lets a program on this computer manage LocoBrain through the same socket: create projects, make them Connectable, create, list and revoke connections and read grants, read the access log. It can't read memory. See [docs/HEADLESS.md](docs/HEADLESS.md).

### 8.5 Remote agents (later)
Agents on the user's *other* machines (e.g. via Shrooms Agents) can't reach a local socket. Later versions can carry MCP over Shrooms or Logos Delivery: still peer-to-peer, still no hosting.

---

## 9. Model layer

- **v0: AI Gateway only.** LocoBrain's Model client calls AI Gateway's OpenAI-compatible API for chat, extraction and (if available) embeddings. Default to local models.
- **Embeddings fallback:** bundled small embedding model if the gateway doesn't serve embeddings **(verify)**.
- **Model sizing:** pick defaults that run acceptably on a typical laptop; graph extraction is the most model-sensitive step.
- **Future: private remote providers (e.g. Venice).** An optional per-project "enhanced" mode may route heavier work (graph extraction, long answers) to a privacy-focused remote provider, either through AI Gateway (if it can route to OpenAI-compatible endpoints **(verify)**) or via a custom endpoint in LocoBrain's Model client. Private projects stay local-only regardless. Only the chunks needed for a request are ever sent, never the whole memory.

---

## 10. Logos integration

| Logos piece | How LocoBrain uses it |
|---|---|
| **AI Gateway** | Model access (chat, extraction, embeddings) through its existing API. |
| **Logos Storage** | Encrypted project snapshots; restore by content ID. |
| **Logos Delivery** | (Later) sync between the user's own devices; sharing a project with a peer, encrypted to the recipient. |
| **Keycard** | (Option) derive or unlock the encryption key with a hardware card. |

LocoBrain only consumes these through their public interfaces.

---

## 11. Threat model (initial)

| Threat | Mitigation |
|---|---|
| Another program on the machine reads memory via localhost | stdio default; loopback HTTP requires token; Origin check |
| Malicious web page calls the local HTTP endpoint | Origin validation; token never exposed to the browser |
| A token leaks | Per-agent, per-project, expiring, revocable; read-only by default |
| **Memory poisoning**: an agent writes a false "fact" another agent later acts on | Agent writes land as candidates; provenance on every memory; projects isolated |
| Stolen disk / backup | Encryption at rest; backups encrypted before upload |
| Cloud agent leaks recalled data to its provider | Explicit Connectable opt-in with warning; Private mode refuses all external access |
| Caller impersonation between Basecamp modules | Confirm how Basecamp identifies calling modules **(verify)** before exposing an in-Basecamp API |

---

## 12. Roadmap

**v0: useful on one machine**
- Projects (Private by default), notes, file import
- Chunking + local embeddings, hybrid retrieval
- Chat with citations through AI Gateway
- Candidate memories with review; memory browser (list view)
- Encrypted local store

**v1: connect and back up**
- Connectable mode, tokens, access log, revocation
- Local MCP server (stdio + loopback HTTP fallback)
- Encrypted backup/restore via Logos Storage
- Simple entity graph + graph view

**v2: sync and share**
- Device-to-device sync over Logos Delivery
- Share a project with a peer (encrypted to recipient)
- Richer Cognee-style graph extraction; consolidation improvements

**0.4.0 (done): core module and headless**
- Engine in its own core module; the app is a thin view
- Runs without a window (`logosctl`), unlocks from a passphrase file, owner key on the agent socket
- Read grants: an agent reads other projects, each with its own expiry

**v3: platform**
- Public in-Basecamp `recall` API for other apps (opt-in)
- MCP over Shrooms / Delivery for remote agents
- Optional private remote providers (e.g. Venice) for enhanced mode

---

## 13. Open decisions

1. **Encryption key:** passphrase, OS keychain, or Keycard-derived? (Keycard is most Logos-native; recovery is harder.)
2. **Memory capture:** automatic with review (current default) vs explicit save only.
3. **Default models:** which local chat + embedding models give acceptable quality on a normal laptop.
4. **Graph depth for v1:** simple entities/relations vs a fuller ontology.
5. **Agent writes:** always candidates, or allow trusted connections to auto-accept?

## 14. To verify in Basecamp

Answered in 0.4.0:
- A core module keeps running after its app's window closes and can hold a Unix socket: the agent door lives in `locobrain_core`.
- The encrypted database and the `locobrain-mcp` helper live in the core's data folder (`module_data/locobrain_core/<instance>/` in Basecamp, `data/locobrain_core/<instance>/` under `logosctl`).
- AI Gateway has no embeddings (core 0.1.10): LocoBrain calls Ollama directly, on this computer only.
- A module learns who called it during the call (`logos::currentCaller()`): the core answers only LocoBrain's own app.

Still open: whether AI Gateway can route to remote OpenAI-compatible endpoints.

## 15. Non-goals (for now)

- Reading other Basecamp modules' data without a public read API.
- Hosting anything: no servers, no accounts, no LocoBrain cloud.
- Competing with agents: LocoBrain provides memory, not a general coding/automation agent.
- Changing other developers' codebases to make LocoBrain work.

---

## License

Licensed under either of [Apache License, Version 2.0](LICENSE-APACHE) or [MIT License](LICENSE-MIT), at your option. Contributions are dual licensed the same way, unless you say otherwise.
