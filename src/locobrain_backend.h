#pragma once

#include <QString>

#include "logos_ui_plugin_context.h"
#include "rep_locobrain_source.h"

/*
 * LocobrainBackend: LocoBrain's C++ side in Basecamp.
 *
 * Runs in its own ui-host process and is the Qt Remote Objects source for
 * the contract in src/locobrain.rep; the QML view holds a replica.
 *
 * Owns (from 1.2 on): the SQLite store, projects, chats, messages and prompt
 * assembly, all through locobrain_core. It never talks to a model: the QML
 * Model client (src/qml/GatewayClient.qml) does that (docs/DEVELOPMENT.md §3).
 *
 * Logs go to std::cerr prefixed "[locobrain]". Never log user content.
 */
class LocobrainBackend : public LocobrainSimpleSource, public LogosUiPluginContext {
public:
  LocobrainBackend();
  ~LocobrainBackend() override;

  // ── .rep SLOTs ─────────────────────────────────────────────────────────────
  QString hello() override;

protected:
  // Fired once the plugin context is wired. 1.2 opens the database here.
  void onContextReady() override;
};
