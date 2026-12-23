#pragma once
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;
class QNetworkReply;

// Checks GitHub for a newer Rancha release: on start when automatic checks are on or when a previously found
// update is still remembered, and every 24 hours while the app stays open. A newer version raises updateFound()
// (the popup in Main.qml); a failed check clears the stale release info, leaves status "failed" and raises
// checkFailed() (the small red snackbar at the bottom of the window).
class UpdateBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
  Q_PROPERTY(bool checking READ checking NOTIFY changed)
  Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
  Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)  // e.g. "2.0.0" (tag without the leading v)
  Q_PROPERTY(QString latestTag READ latestTag NOTIFY changed)          // e.g. "v2.0.0"
  Q_PROPERTY(QString latestName READ latestName NOTIFY changed)
  Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY changed)
  Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)  // idle | checking | upToDate | available | failed

 public:
  explicit UpdateBridge(QObject* parent = nullptr);

  QString currentVersion() const;
  bool checking() const { return checking_; }
  bool updateAvailable() const { return updateAvailable_; }
  QString latestVersion() const { return latestVersion_; }
  QString latestTag() const { return latestTag_; }
  QString latestName() const { return latestName_; }
  QString releaseNotes() const { return releaseNotes_; }
  QString releaseUrl() const { return releaseUrl_; }
  QString status() const { return status_; }

  // Manual check (Settings > About > Updates > Check now); works even when automatic checks are off.
  Q_INVOKABLE void checkNow();
  // Opens the Rancha GitHub page (download links for the newest release are in its README).
  Q_INVOKABLE void openDownloadPage() const;
  // Opens the releases page in the browser.
  Q_INVOKABLE void openReleasesPage() const;

 signals:
  void changed();
  void updateFound();
  void checkFailed();

 private:
  void checkOnLaunch();
  void fetch();
  void handleReply(QNetworkReply* reply);
  void clearLatest();
  void savePendingVersion(const QString& version);
  void saveCheckResult(qint64 ms, const QString& installed, const QString& pending);
  bool autoCheckEnabled() const;
  qint64 lastCheckTime() const;
  QString lastCheckVersion() const;
  QString pendingVersion() const;

  QNetworkAccessManager* network_ = nullptr;
  QPointer<QNetworkReply> reply_;
  QTimer periodic_;
  qint64 lastAttemptMs_ = 0;  // in-memory throttle so a failed periodic check is not retried every 15 minutes
  bool checking_ = false;
  bool updateAvailable_ = false;
  QString latestVersion_;
  QString latestTag_;
  QString latestName_;
  QString releaseNotes_;
  QString releaseUrl_;
  QString status_ = QStringLiteral("idle");
};
