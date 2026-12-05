#pragma once

#include <memory>

#include <QString>

#include "logos_ui_plugin_context.h"
#include "rep_locobrain_source.h"

namespace locobrain_core {
class Store;
}

/*
 * LocobrainBackend: LocoBrain's C++ side in Basecamp.
 *
 * Runs in its own ui-host process and is the Qt Remote Objects source for
 * the contract in src/locobrain.rep; the QML view holds a replica.
 *
 * Owns the SQLite store (projects, chats, messages, settings) through
 * locobrain_core, and assembles prompts. It never talks to a model: the QML
 * Model client (src/qml/GatewayClient.qml) does that (docs/DEVELOPMENT.md §3).
 *
 * Data: $LOGOS_USER_DIR/module_data/locobrain/locobrain.sqlite3 (folder 0700,
 * file 0600). Logs go to std::cerr prefixed "[locobrain]". Never log user
 * content: ids, counts, sizes and states only.
 */
class LocobrainBackend : public LocobrainSimpleSource, public LogosUiPluginContext {
public:
  LocobrainBackend();
  ~LocobrainBackend() override;

  // ── .rep SLOTs ─────────────────────────────────────────────────────────────
  QString hello() override;

protected:
  // Fired once the plugin context is wired: opens and migrates the database.
  void onContextReady() override;

private:
  // The folder LocoBrain keeps its data in (created if missing).
  static QString dataDir();
  void openStore();

  std::unique_ptr<locobrain_core::Store> store_;
  QString dataPath_;
};
