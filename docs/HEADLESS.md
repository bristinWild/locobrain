# Running LocoBrain without a window

Since 0.4.0 LocoBrain is two packages:

| Package | What it is |
|---|---|
| `locobrain_core` | The memory: database, chats, import, meaning search, remembered facts, encryption, backups and the agent door (MCP). Runs with or without a window. |
| `locobrain` | The Basecamp app: the window. It holds no data; it asks the core. |

In Basecamp, installing the app installs the core with it, and closing the
window leaves the core running. On a server, `logosctl` (from
[logos-logoscore-cli](https://github.com/logos-co/logos-logoscore-cli)) can load the
core alone: no Basecamp, no AI Gateway, no Storage.

What works without AI Gateway: everything agents use (`recall`, `read_passage`,
`get_project_context`, `list_memories`, `remember`) and meaning search, which
calls Ollama directly. Chatting in the window needs AI Gateway; backups need
Logos Storage. Both are optional dependencies: loaded when installed, never
required.

## 1. Load the core

```bash
nix build 'github:logos-co/logos-logoscore-cli#ctl-bundle-dir' --out-link ./logos
./logos/bin/logosctl --config-dir ./session daemon start --detach
./logos/bin/logosctl --config-dir ./session install locobrain_core-<version>-<variant>.lgx -y
./logos/bin/logosctl --config-dir ./session module load locobrain_core
```

Its data folder is `<config-dir>/data/locobrain_core/<instance>/` (in
Basecamp: `…/LogosBasecamp/module_data/locobrain_core/<instance>/`). The log
(`<config-dir>/logs/daemon.log`) shows `database open`, then `agent door open`.

Run only one core per user: both would use the same agent socket.

## 2. `server.json`

An optional file in the core's data folder, read when the core starts:

```json
{
  "passphraseFile": "/home/svc/.locobrain-passphrase",
  "ollama": "127.0.0.1:11434"
}
```

| Key | Meaning |
|---|---|
| `passphraseFile` | Absolute path of a file holding the database passphrase. The core unlocks itself at start. |
| `ollama` | Ollama's address for embeddings. Only this computer (loopback) is accepted; anything else is ignored. |

When the file exists, the agent door opens even if no project is Connectable
yet, so the owner can set everything up through it (section 4).

`server.json` is ignored if other users can change it.

## 3. The passphrase file

Anyone who can read this file can read the memory. It is used only when it is:

- a regular file, not a symlink,
- owned by the user the core runs as,
- readable by nobody else (`chmod 600` or `400`),
- not empty (one trailing newline is ignored).

Neither its path nor its content is logged. Create it without the passphrase
reaching your shell history:

```bash
umask 077
read -rs "p?Passphrase: "      # bash: read -rsp "Passphrase: " p
printf '%s' "$p" > ~/.locobrain-passphrase
unset p
```

Opened this way, LocoBrain stays open when its window closes (in Basecamp
too); Settings says so. **Lock now** still locks, and then only a typed
passphrase opens it again.

A database without encryption needs no passphrase file. Encryption is turned
on in the app (Settings → Security).

## 4. The owner key

At first start the core writes `owner.key` (`lbo_…`, mode 0600) into its data
folder; only a hash is kept in the database. The key manages LocoBrain through
the same agent door, so a script or an MCP client can do what the window does:

| Tool | Does |
|---|---|
| `list_projects` | Every project: name, id, Private or Connectable, connections |
| `create_project` | New project (Private) |
| `set_project_access` | `private` or `connectable` |
| `create_connection` | One agent, one home project, `read` or `read_write`, `days` to expiry (0 = never); returns the token once, with its setup |
| `list_connections` | A project's connections and their read grants |
| `revoke_connection` | Ends a connection at once |
| `grant_read` / `revoke_grant` | Let a connection also read another Connectable project (section 5) |
| `access_log` | What agents did in a project |

The owner key cannot read memory: connect an agent for that. Every owner
action goes in the project's Activity as `owner`.

Use it with the helper next to it (any MCP client works):

```bash
D=<the core's data folder>
SOCK=$(ls -d "${TMPDIR:-/tmp}"/locobrain-$(id -u)/mcp.sock)
claude mcp add locobrain-owner -- "$D/locobrain-mcp" --socket "$SOCK" --token-file "$D/owner.key"
```

To replace the key: **Replace owner key** in Settings, or delete `owner.key`
and restart the core. The old key, and every session opened with it, stops
working.

## 5. Read grants

A connection has one **home** project: where its agent searches by default and
where `remember` suggests facts. It may also **read** other Connectable
projects, each grant with its own expiry:

- in the app: under the connection, **Let … read another project**;
- as the owner: `grant_read {connection, project, days}`.

The agent sees them in `get_project_context` and searches them with
`recall {query, projects: ["Other"]}`. `read_passage`, `get_project_context`
and `list_memories` take a `project` too. Every call checks again: a grant
that expired or was stopped, or a project made Private, is refused at once
(listed under "Not searched").

Reads are logged in the project that was read, as `label (from home)`, and
that project's Agents card lists who may read it, with a Stop button.

## 6. Agents

The agent door is a Unix socket only your user can open, under your temporary
folder (`locobrain-<uid>/mcp.sock`). No network port is used. An agent starts
the `locobrain-mcp` helper with its token in its environment (never on its
command line):

```bash
claude mcp add locobrain-notes -e LOCOBRAIN_TOKEN=lbk_… -- "$D/locobrain-mcp" --socket "$SOCK" --project notes
```

Agents on other machines can't reach the socket; that is a later version
(MCP over Shrooms or Logos Delivery).

## 7. Upgrading from 0.3.x

- The first start of the core copies the app's database (and `backups.json`)
  from `module_data/locobrain_backend/<instance>/` into its own folder. The old
  file is left where it was.
- The database moves to schema 5 (read grants). **0.3.x can't open a schema 5
  database or a backup made from one.**
- Connections and tokens carry over. Agent setups that point at the old
  helper (`…/locobrain_backend/<instance>/locobrain-mcp`) keep working while
  that folder exists; new connections show the core's helper.
