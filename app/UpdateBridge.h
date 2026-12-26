#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "rancha/app_update.h"

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QThread;
struct UpdateInstallOutcome;

// Checks GitHub for a newer Rancha release and tells the user. It downloads/installs the matching
// Linux AppImage or Windows zip only when the user clicks Download update (keeping one backup of
// the previous version). When ready, the user is asked to restart now or later; while waiting,
// update checks stay off. Linux can replace the running AppImage at once; Windows extracts the new
// folder and a tiny helper swaps it after the app exits.
class UpdateBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
  Q_PROPERTY(bool backupCopy READ backupCopy CONSTANT)
  Q_PROPERTY(bool updatesSupported READ updatesSupported CONSTANT)
  Q_PROPERTY(bool checking READ checking NOTIFY changed)
  Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
  Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)  // e.g. "2.1.0"
  Q_PROPERTY(QString latestTag READ latestTag NOTIFY changed)          // e.g. "v2.1.0"
  Q_PROPERTY(QString latestName READ latestName NOTIFY changed)
  Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY changed)
  Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY changed)
  // idle | checking | upToDate | available | downloading | installing | ready | failed
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
  Q_PROPERTY(bool installing READ installing NOTIFY changed)
  Q_PROPERTY(bool updateReady READ isUpdateReady NOTIFY changed)
  Q_PROPERTY(double downloadProgress READ downloadProgress NOTIFY changed)
  Q_PROPERTY(qint64 updateSize READ updateSize NOTIFY changed)  // total size of the release asset, 0 when unknown
  Q_PROPERTY(qint64 receivedBytes READ receivedBytes NOTIFY changed)
  Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY changed)
  Q_PROPERTY(qint64 bytesPerSecond READ bytesPerSecond NOTIFY changed)  // average speed of this download
  Q_PROPERTY(qint64 etaSeconds READ etaSeconds NOTIFY changed)          // -1 when not known yet
  Q_PROPERTY(bool retrying READ retrying NOTIFY changed)                // waiting to reconnect
  Q_PROPERTY(int retryCount READ retryCount NOTIFY changed)             // retry currently waiting / used
  Q_PROPERTY(int retryLimit READ retryLimit CONSTANT)
  Q_PROPERTY(int retrySecondsLeft READ retrySecondsLeft NOTIFY changed)
  Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
  Q_PROPERTY(QString backupPath READ backupPath NOTIFY changed)
  Q_PROPERTY(QString installPath READ installPath NOTIFY changed)

 public:
  explicit UpdateBridge(QObject* parent = nullptr);
  ~UpdateBridge() override;

  QString currentVersion() const;
  bool backupCopy() const { return backupCopy_; }
  bool updatesSupported() const { return supportsUpdates_; }
  bool checking() const { return checking_; }
  bool updateAvailable() const { return updateAvailable_; }
  QString latestVersion() const { return latestVersion_; }
  QString latestTag() const { return latestTag_; }
  QString latestName() const { return latestName_; }
  QString releaseNotes() const { return releaseNotes_; }
  QString releaseUrl() const { return releaseUrl_; }
  QString status() const { return status_; }
  bool downloading() const { return downloading_; }
  bool installing() const { return installing_; }
  bool isUpdateReady() const { return updateReady_; }
  double downloadProgress() const { return downloadProgress_; }
  qint64 updateSize() const { return asset_.size > 0 ? static_cast<qint64>(asset_.size) : totalBytes_; }
  qint64 receivedBytes() const { return receivedBytes_; }
  qint64 totalBytes() const { return totalBytes_; }
  qint64 bytesPerSecond() const { return bytesPerSecond_; }
  qint64 etaSeconds() const { return etaSeconds_; }
  bool retrying() const { return retrying_; }
  int retryCount() const { return retryCount_; }
  int retryLimit() const { return kRetryLimit; }
  int retrySecondsLeft() const { return retrySecondsLeft_; }
  QString errorMessage() const { return errorMessage_; }
  QString backupPath() const { return backupPath_; }
  QString installPath() const { return installPath_; }

  // Starts the launch-time check (decides whether a check is due). Called once when the startup splash
  // appears; the timer in the constructor is a fallback for paths that never reach QML. Safe to call twice.
  Q_INVOKABLE void checkOnLaunch();
  // Manual check (Settings > About > Updates > Check now); works even when automatic checks are off.
  Q_INVOKABLE void checkNow();
  // Opens the update popup for a release we already know about (e.g. from a Store theme that needs a newer version).
  Q_INVOKABLE void showUpdateDialog();
  // Starts downloading the newest release asset for this OS (About > Download update).
  Q_INVOKABLE void downloadUpdate();
  Q_INVOKABLE void cancelDownload();
  // Restarts into the downloaded version now (Linux launches the replaced file; Windows starts the helper).
  Q_INVOKABLE void restartNow();
  // Opens the releases page in the browser.
  Q_INVOKABLE void openReleasesPage() const;

 signals:
  void changed();
  void updateFound();
  void updateDialogRequested();
  void checkFailed();
  void downloadFailed();
  void updateReady();

 private:
  struct PendingUpdate {
    bool valid = false;
    QString version;
    QString state;  // "installed" (Linux target already replaced) | "staged" (Windows payload ready to swap)
    QString targetFile;
    QString targetDir;
    QString backup;
    QString staging;
    QString exe;
    QString helper;
    QString report;
  };

  void startCheck();
  void fetch();
  void handleReply(QNetworkReply* reply);
  void clearLatest();
  void saveCheckResult(qint64 ms, const QString& installed);
  bool hasKnownUpdate() const;
  void saveAvailable();
  bool loadAvailable();
  void clearAvailable();
  bool autoCheckEnabled() const;
  qint64 lastCheckTime() const;
  QString lastCheckVersion() const;
  bool canAutoInstall() const;

  static constexpr int kRetryLimit = 5;
  static constexpr int kRetryDelayMs = 10000;
  static constexpr int kStartTimeoutMs = 15000;

  void startDownload();
  void startAttempt();
  void syncAvailableDownloadState();
  void setupDownloadResponse(QNetworkReply* reply);
  void handleDownloadProgress(qint64 received, qint64 total);
  void handleDownloadFinished(QNetworkReply* reply);
  void scheduleDownloadRetry(const QString& reason, bool discardPartial);
  void updateTransferStats();
  void closeDownloadFile();
  void pruneUpdateWorkspace(const QString& keepVersion, const QString& keepFile);
  bool verifyDownloadedFile(QString* error) const;
  void beginInstall();
  void finishInstall(std::shared_ptr<UpdateInstallOutcome> outcome);
  void failDownload(const QString& message, bool emitFailure, bool discardPartial = false);
  void resetDownloadState();

  void recoverState();
  void removeStateAndUpdates();
  void writeState();
  void clearPending();
  QString defaultBackupPath() const;
  bool spawnHelper(bool launch, QString* error);
  void quitAppForUpdate();

  QNetworkAccessManager* network_ = nullptr;
  QPointer<QNetworkReply> reply_;
  QPointer<QNetworkReply> downloadReply_;
  QPointer<QThread> installThread_;
  QFile* downloadFile_ = nullptr;
  QTimer periodic_;
  QTimer retryTimer_;
  QTimer startTimeout_;
  QElapsedTimer progressEmitTimer_;
  QElapsedTimer attemptTimer_;
  qint64 activeElapsedMs_ = 0;
  qint64 speedBaseBytes_ = 0;
  qint64 baseOffset_ = 0;
  qint64 attemptWritten_ = 0;
  int retryCount_ = 0;
  int retrySecondsLeft_ = 0;
  bool retrying_ = false;
  bool responseReady_ = false;
  bool attemptTimedOut_ = false;
  qint64 lastAttemptMs_ = 0;
  bool backupCopy_ = false;
  bool supportsUpdates_ = false;
  bool checking_ = false;
  bool updateAvailable_ = false;
  bool downloading_ = false;
  bool installing_ = false;
  bool updateReady_ = false;
  bool haveAsset_ = false;
  bool cancelRequested_ = false;
  bool helperSpawned_ = false;
  bool launchCheckStarted_ = false;  // the once-per-launch check decision has been made
  bool notified_ = false;  // updateFound was already shown for the known available update this session
  rancha::UpdateAsset asset_;
  QString latestVersion_;
  QString latestTag_;
  QString latestName_;
  QString releaseNotes_;
  QString releaseUrl_;
  QString status_ = QStringLiteral("idle");
  QString errorMessage_;
  QString downloadVersion_;
  QString downloadPath_;
  QString downloadError_;
  QString backupPath_;
  QString installPath_;
  qint64 receivedBytes_ = 0;
  qint64 totalBytes_ = 0;
  qint64 bytesPerSecond_ = 0;
  qint64 etaSeconds_ = -1;
  double downloadProgress_ = 0.0;
  PendingUpdate pending_;
};
