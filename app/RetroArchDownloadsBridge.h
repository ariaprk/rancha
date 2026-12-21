#pragma once
// LINUX GAMING (R10f): RetroArch and its libretro cores from the libretro buildbot, the way Irori gets them
// (the idea only; the code is Rancha's own). RetroArch comes from the newest stable folder, cores from the nightly
// "latest" folder of this computer, each core checked against the CRC-32 the buildbot lists. One download at a time.
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <vector>

#include "rancha/retroarch_downloads.h"

class QNetworkReply;
class QThread;

class RetroArchDownloadsBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool loading READ loading NOTIFY changed)          // asking the buildbot
  Q_PROPERTY(bool fetched READ fetched NOTIFY changed)          // it answered at least once
  Q_PROPERTY(QString listError READ listError NOTIFY changed)   // "" = fine
  Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)        // "" = not known yet
  Q_PROPERTY(QString installedVersion READ installedVersion NOTIFY changed)  // "" = none downloaded
  Q_PROPERTY(QString program READ program NOTIFY changed)       // the downloaded RetroArch, "" = none
  Q_PROPERTY(QString coresFolder READ coresFolder NOTIFY changed)  // where cores go, "" = download RetroArch first
  Q_PROPERTY(bool biosScanning READ biosScanning NOTIFY biosScanningChanged)  // a folder is being scanned for BIOS files
  Q_PROPERTY(QVariantList cores READ cores NOTIFY changed)      // [{id, date, installed}]
  Q_PROPERTY(QVariantList systems READ systems NOTIFY changed)  // [{id, name, maker, core, installed}]: consoles, not cores
  Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)        // {} or {kind, name, stage, received, total, error}

 public:
  explicit RetroArchDownloadsBridge(QObject* parent = nullptr);
  ~RetroArchDownloadsBridge() override;

  bool loading() const { return pending_ > 0; }
  bool fetched() const { return fetched_; }
  QString listError() const { return listError_; }
  QString latestVersion() const { return latest_; }
  QString installedVersion() const { return installedVersion_; }
  QString program() const { return program_; }
  QString coresFolder() const { return coresFolder_; }
  QVariantList cores() const;
  QVariantList systems() const;
  QVariantMap job() const;

  Q_INVOKABLE void refresh();                         // asks the buildbot (again)
  Q_INVOKABLE QString installRetroArch();             // the newest stable version; "" = started
  Q_INVOKABLE QString installCore(const QString& id); // "" = started
  Q_INVOKABLE QString installSystem(const QString& id);  // downloads the core that plays this console; "" = started
  Q_INVOKABLE QString removeCore(const QString& id);
  Q_INVOKABLE QString removeRetroArch();              // its cores go with it
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void dismiss();                         // forgets a finished download
  Q_INVOKABLE void rescan();
  Q_INVOKABLE void openFolder() const;

  // BIOS files: the user brings them (never downloaded). Rancha keeps them in one folder per console and copies them
  // into each emulator's own BIOS folder when a game starts (R10h, see BiosFolders.h).
  Q_INVOKABLE QString biosFolder() const;                      // where RetroArch looks for them
  Q_INVOKABLE QVariantMap biosOf(const QString& system) const;  // {state, rule, files: [{name, region, found}]}
  Q_INVOKABLE QString firmwareGuide(const QString& system) const;  // "" = none; legal guidance for 3DS/Switch/PS3/Vita
  Q_INVOKABLE QString addBios(const QString& system, const QList<QUrl>& files);  // "" = copied
  Q_INVOKABLE void openBiosFolder(const QString& system) const;  // Rancha's folder for this console (R10h)
  /// Looks through a folder the user picked (and its subfolders) for the BIOS files of every console, and copies
  /// the ones it finds to the BIOS folder. Nothing is downloaded. False when a scan is already running.
  /// biosScanned() tells how it went.
  Q_INVOKABLE bool scanBios(const QUrl& folder);
  bool biosScanning() const { return biosScanning_; }
  /// Opens an emulator on its own, without a game, so the user can change its settings (RetroArch: its menu).
  Q_INVOKABLE QString openEmulator(const QString& program = {});  // "" = started; no program = Rancha's RetroArch

 signals:
  void changed();
  void jobChanged();
  /// A RetroArch download finished: fill in or add the RetroArch emulator.
  void retroArchReady(const QString& program);
  void biosScanningChanged();
  /// {error, copied: [{name, system, checked}], kept, looked}: kept = found but already there, looked = files seen.
  void biosScanned(const QVariantMap& result);

 private:
  bool biosScanning_ = false;
  enum class Stage { None, Downloading, Checking, Unpacking, Done, Failed, Cancelled };
  struct Job {
    QString kind;  // "retroarch" / "core"
    QString id;    // the core id, or the RetroArch version
    QString name;  // shown to the user
    Stage stage = Stage::None;
    qint64 received = 0;
    qint64 total = 0;
    QString error;
    std::uint32_t crc = 0;
    QString part;  // the file being downloaded
  };
  struct Work;

  static const char* stageId(Stage stage);
  bool busy() const;
  QNetworkReply* get(const QUrl& url, qint64 from = 0);  // from > 0: the rest only
  void fetchText(const QUrl& url, qint64 maxBytes, std::function<void(const QByteArray&, const QString&)> done);
  QString startDownload(Job job, const QUrl& url, qint64 maxBytes);
  void startWork();
  void endJob(Stage stage, const QString& error = {}, bool keepPart = false);

  QNetworkAccessManager network_;
  rancha::EmuHost host_;
  QString folder_;
  int pending_ = 0;
  bool fetched_ = false;
  QString listError_;
  QString latest_;
  std::vector<rancha::LibretroCore> index_;
  QString installedVersion_;
  QString installFolder_;  // its folder's name inside folder_
  QString program_;
  QString coresFolder_;
  std::set<QString> installedCores_;
  QString pendingSystem_;  // console whose core is downloaded once RetroArch is in
  Job job_;
  bool cancelRequested_ = false;
  QPointer<QNetworkReply> reply_;
  std::unique_ptr<QFile> file_;
  QThread* worker_ = nullptr;
  std::shared_ptr<Work> work_;
  QTimer tick_;
  QElapsedTimer lastEmit_;
};
