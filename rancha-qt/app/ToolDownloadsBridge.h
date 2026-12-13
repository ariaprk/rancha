#pragma once
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rancha/wine.h"
#include "rancha/wine_downloads.h"

class QNetworkReply;
class QThread;

// Settings > Linux gaming > Downloads (R10b): lists the Wine / Proton builds published on GitHub (rancha/wine_downloads.h
// says which projects and which files), downloads one at a time from a queue into a part file that a later try
// continues, checks it against its published checksum, unpacks it safely (rancha/tool_unpack.h) into a staging folder
// and only then moves it into Rancha's tools folder, where the version list finds it. Also removes what it installed.
// Requests carry a generic User-Agent and nothing about the user; redirects are followed to GitHub's hosts only.
class ToolDownloadsBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)  // Linux only, like GamingBridge
  Q_PROPERTY(QVariantList sources READ sources CONSTANT)  // [{id, name, kind}]
  // Bumped when a list of releases, the queue or the installed builds change (not for progress), for releases().
  Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
  // [{key, name, stage ("queued" | "downloading" | "checking" | "unpacking" | "done" | "failed" | "cancelled"),
  //   received, total, error}]
  Q_PROPERTY(QVariantList jobs READ jobs NOTIFY jobsChanged)
  Q_PROPERTY(QVariantList installed READ installed NOTIFY revisionChanged)  // [{kind, folder, path, works}]
  Q_PROPERTY(QString toolsFolder READ toolsFolder CONSTANT)

 public:
  explicit ToolDownloadsBridge(QObject* parent = nullptr);
  ~ToolDownloadsBridge() override;

  bool available() const;
  QVariantList sources() const;
  int revision() const { return revision_; }
  QVariantList jobs() const;
  QVariantList installed() const { return installed_; }
  QString toolsFolder() const;

  // {fetched, loading, error, releases: [{key, tag, folder, size, date, notes, prerelease, checksum, installed, busy}]}
  Q_INVOKABLE QVariantMap releases(const QString& sourceId) const;
  Q_INVOKABLE void refresh(const QString& sourceId);  // asks GitHub (again)
  // Each returns "" or the problem to show.
  Q_INVOKABLE QString install(const QString& sourceId, const QString& tag);
  Q_INVOKABLE QString remove(const QString& kind, const QString& folder);
  Q_INVOKABLE void cancel(const QString& key);
  Q_INVOKABLE void dismiss(const QString& key);  // forgets a finished job
  Q_INVOKABLE void rescanInstalled();
  Q_INVOKABLE void openToolsFolder() const;

 signals:
  void revisionChanged();
  void jobsChanged();
  void toolsChanged();  // a build was installed or removed: the version list should look again

 private:
  enum class Stage { Queued, Downloading, Checking, Unpacking, Done, Failed, Cancelled };
  struct Job {
    QString key;
    QString sourceId;
    rancha::ToolRelease release;
    Stage stage = Stage::Queued;
    qint64 received = 0;
    qint64 total = 0;
    QString error;
    bool cancelRequested = false;
  };
  struct Listing {
    bool fetched = false;
    bool loading = false;
    QString error;
    std::vector<rancha::ToolRelease> releases;
  };
  struct Work;  // the checksum + unpacking thread's shared state

  static const char* stageId(Stage stage);
  static bool finished(Stage stage) { return stage == Stage::Done || stage == Stage::Failed || stage == Stage::Cancelled; }
  Job* find(const QString& key);
  const Job* findBusy(const QString& key) const;
  bool isInstalled(const rancha::ToolRelease& release) const;
  QString partPath(const rancha::ToolRelease& release) const;
  QNetworkReply* get(const QUrl& url, const QByteArray& range, std::shared_ptr<bool> blocked);
  void bump();
  void progressTick();
  void startNext();
  void startDownload(const QString& key);
  void fetchChecksum(const QString& key);
  void startWork(const QString& key, std::optional<std::pair<rancha::DigestKind, std::string>> digest);
  void endJob(const QString& key, Stage stage, const QString& error = {});

  QNetworkAccessManager network_;
  rancha::WineHost host_;
  std::map<QString, Listing> listings_;
  std::list<Job> jobs_;
  QString activeKey_;
  QPointer<QNetworkReply> reply_;  // the active download or checksum request
  std::unique_ptr<QFile> file_;    // the active part file
  QThread* worker_ = nullptr;
  std::shared_ptr<Work> work_;
  QTimer tick_;  // while the worker runs: its progress
  QElapsedTimer lastEmit_;
  QVariantList installed_;
  int revision_ = 0;
};
