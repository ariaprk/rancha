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

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rancha/emulator_downloads.h"
#include "rancha/wine_downloads.h"  // DigestKind

class QNetworkReply;
class QThread;

// Settings > Emulators > Download an emulator (R10f), on Linux and Windows: lists an emulator's builds published on
// its own GitHub releases (rancha/emulator_downloads.h says which projects and which files), downloads one, checks it
// against its published checksum when there is one, unpacks it safely (rancha/tool_unpack.h; an AppImage is only made
// runnable) into a staging folder and only then moves it into <data>/rancha/tools/emulators/<id>-<tag>. Then
// programReady() tells the page, which adds the emulator with that program. One download at a time; nothing resumes.
// Requests carry a generic User-Agent and nothing about the user; redirects are followed to GitHub's hosts only.
class EmulatorDownloadsBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(QVariantList emulators READ emulators CONSTANT)  // [{id, name, preset, license, repo}] for this system
  Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)  // releases() / installed changed
  Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)  // {} or {id, name, tag, stage, received, total, error}
  Q_PROPERTY(QVariantList installed READ installed NOTIFY revisionChanged)  // [{id, name, preset, folder, tag, program}]
  Q_PROPERTY(QString folder READ folder CONSTANT)

 public:
  explicit EmulatorDownloadsBridge(QObject* parent = nullptr);
  ~EmulatorDownloadsBridge() override;

  QVariantList emulators() const;
  int revision() const { return revision_; }
  QVariantMap job() const;
  QVariantList installed() const { return installed_; }
  QString folder() const { return folder_; }

  /// {fetched, loading, error, list: [{tag, fileName, size, date, notes, prerelease, checked, installed}]}
  Q_INVOKABLE QVariantMap releases(const QString& id) const;
  Q_INVOKABLE void refresh(const QString& id);  // asks GitHub (again)
  /// "" = started, else why not.
  Q_INVOKABLE QString install(const QString& id, const QString& tag);
  Q_INVOKABLE double unfinished(const QString& id, const QString& tag) const;  // bytes an earlier try of it left, 0 = none
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void dismiss();  // forgets a finished download
  Q_INVOKABLE QString remove(const QString& folder);
  Q_INVOKABLE void rescanInstalled();
  Q_INVOKABLE void openFolder() const;

 signals:
  void revisionChanged();
  void jobChanged();
  /// A download was installed: `program` is the full path of the emulator program to add. `replaces` is the program
  /// of the version that was current before (at its old place), or empty: the entry that ran it moves to `program`.
  void programReady(const QString& id, const QString& name, const QString& preset, const QString& program,
                    const QString& replaces);

 private:
  enum class Stage { None, Downloading, Checking, Unpacking, Done, Failed, Cancelled };
  struct Job {
    QString id;
    const rancha::EmulatorDownload* emu = nullptr;
    rancha::EmulatorRelease release;
    Stage stage = Stage::None;
    qint64 received = 0;
    qint64 total = 0;
    QString error;
    bool cancelRequested = false;
  };
  struct Listing {
    bool fetched = false;
    bool loading = false;
    QString error;
    std::vector<rancha::EmulatorRelease> releases;
  };
  struct Work;  // the checksum + unpacking thread's shared state

  static const char* stageId(Stage stage);
  bool busy() const;
  /// The newest downloaded version of `emu`, "" = none downloaded.
  std::string currentVersion(const rancha::EmulatorDownload& emu) const;
  /// Whether `version` (or a newer one) is downloaded.
  bool isInstalled(const rancha::EmulatorDownload& emu, const std::string& version) const;
  QString partPath() const;  // of the job
  QString partPathOf(const rancha::EmulatorRelease& release) const;
  QNetworkReply* get(const QUrl& url, std::shared_ptr<bool> blocked, qint64 from = 0);  // from > 0: the rest only
  void bump();
  void startDownload();
  void fetchChecksum();
  void startWork(std::optional<std::pair<rancha::DigestKind, std::string>> digest);
  void endJob(Stage stage, const QString& error = {}, bool keepPart = false);

  QNetworkAccessManager network_;
  rancha::EmuHost host_;
  QString folder_;
  std::map<QString, Listing> listings_;
  Job job_;
  QPointer<QNetworkReply> reply_;
  std::unique_ptr<QFile> file_;
  QThread* worker_ = nullptr;
  std::shared_ptr<Work> work_;
  QTimer tick_;
  QElapsedTimer lastEmit_;
  QVariantList installed_;
  int revision_ = 0;
};
