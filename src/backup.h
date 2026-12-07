#pragma once

// Backup to Logos Storage (2.6): the part that talks to Storage's core.
//
// It knows Storage only through StorageTransport, so it is tested with a fake
// (no Logos SDK needed); the backend supplies the real one
// (logos_storage_transport.cpp, built on modules().storage_module).
//
// What it does (the backend makes the snapshot and does the restore swap):
//   - check(): is a Storage node running? (peerId() answers only on a started node)
//   - upload(file): uploadUrl(file, advertise=false) -> session; the CID arrives
//     in the storageUploadDone event; then namePublish("locobrain-backup", cid)
//     so the latest backup can be found by name; the CID joins backups.json.
//   - download(cid, file): downloadToUrl(..., advertise=false) -> storageDownloadDone.
//   - prune(): keeps the newest few backups and removes the rest from Storage.
// advertise=false everywhere: nothing is announced to the network or served to
// peers (the file is encrypted anyway).

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <functional>

class StorageTransport {
public:
  using Done = std::function<void(bool ok, const QString& value, const QString& error)>;
  using EventFn = std::function<void(const QString& name, const QJsonObject& payload)>;
  virtual ~StorageTransport() = default;
  // method: "peerId" | "uploadUrl" | "downloadToUrl" | "namePublish" | "remove".
  // Must answer exactly once, on the backend's thread: ok + the text result, or
  // !ok + an error ("timeout" when the module doesn't answer).
  virtual void call(const QString& method, const QVariantList& args, Done done) = 0;
  // Storage's events, parsed from their JSON payload, on the backend's thread:
  // storageUploadProgress / storageUploadDone / storageDownloadProgress /
  // storageDownloadDone / storageNamePublishDone.
  void setEventHandler(EventFn f) { events_ = std::move(f); }

protected:
  void emitEvent(const QString& name, const QJsonObject& payload) {
    if (events_) events_(name, payload);
  }

private:
  EventFn events_;
};

class Backup : public QObject {
  Q_OBJECT
public:
  using UploadDone = std::function<void(bool ok, const QString& cid, const QString& error)>;
  using DownloadDone = std::function<void(bool ok, const QString& error)>;

  explicit Backup(StorageTransport* transport, QObject* parent = nullptr);

  static constexpr const char* kLabel = "locobrain-backup";
  static constexpr int kKeep = 3;   // backups kept in Storage

  // Where backups.json (the list of backups: CID, time, size) lives; loads it.
  void setFolder(const QString& dir);
  void check();
  bool busy() const { return !phase_.isEmpty(); }
  // {state: "checking" | "unavailable" | "stopped" | "ready", busy, phase
  //  ("" | "uploading" | "publishing" | "downloading"), bytes, total, error,
  //  last: {cid, at, bytes} | null, count}
  QJsonObject status() const;
  QJsonArray history() const { return history_; }

  // advertise=false (default): nothing is announced; the backup is restorable on this device's node.
  // advertise=true: the (encrypted) file can be fetched by its ID from the Storage network,
  // which is how a second device restores it.
  void upload(const QString& file, qint64 bytes, UploadDone done, bool advertise = false);
  void download(const QString& cid, const QString& file, DownloadDone done);
  // Aborts a running step (closing).
  void cancel();

  // Tests shorten these.
  int uploadTimeoutMs = 15 * 60 * 1000;
  int publishTimeoutMs = 20 * 1000;
  int downloadTimeoutMs = 15 * 60 * 1000;

signals:
  void statusChanged(const QJsonObject& status);

private:
  void onEvent(const QString& name, const QJsonObject& p);
  void handleUploadDone(const QJsonObject& p);
  void finishUpload(bool ok, const QString& cid, const QString& error);
  void finishDownload(bool ok, const QString& error);
  void startWatchdog(int ms);
  void publish();
  void record(const QString& cid, qint64 bytes);
  void save() const;
  void prune();

  StorageTransport* transport_;
  QString state_ = QStringLiteral("checking");
  QString phase_;
  QString error_;
  QString folder_;
  QJsonArray history_;            // newest first: {cid, at, bytes}
  qint64 bytes_ = 0, total_ = 0;
  QString session_;               // the upload's session id once known
  QString cid_;                   // the upload's CID / the download's CID
  QHash<QString, QJsonObject> early_;   // upload-done events that beat the call's answer
  UploadDone uploadDone_;
  DownloadDone downloadDone_;
  QTimer watchdog_;
  quint64 op_ = 0;                // a step's replies are ignored once it has ended
};
