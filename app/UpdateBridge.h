#pragma once
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;
class QNetworkReply;

// Checks GitHub for a newer Rancha release: on start (unless the user turned automatic checks off) and every
// 24 hours while the app stays open. A newer version raises updateFound() (the big popup in Main.qml); a
// failed check leaves status "failed" (shown in red in Settings > About > Updates).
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
  // Opens the latest release page in the browser.
  Q_INVOKABLE void openReleasePage() const;

 signals:
  void changed();
  void updateFound();

 private:
  void fetch();
  void handleReply(QNetworkReply* reply);
  void setStatus(const QString& status);
  void saveLastCheck(qint64 ms);
  bool autoCheckEnabled() const;
  qint64 lastCheckTime() const;

  QNetworkAccessManager* network_ = nullptr;
  QPointer<QNetworkReply> reply_;
  QTimer periodic_;
  bool checking_ = false;
  bool updateAvailable_ = false;
  QString latestVersion_;
  QString latestTag_;
  QString latestName_;
  QString releaseNotes_;
  QString releaseUrl_;
  QString status_ = QStringLiteral("idle");
};
