#pragma once
// Direct Epic Games installer (R10): downloads a game's manifest and chunks straight from Epic's CDN without the
// Epic Launcher, Legendary or Heroic, then writes the files into the chosen folder. The work runs on a background
// thread; the bridge receives progress and the final executable. Tokens stay in memory and are never logged.
#include <QObject>
#include <QString>

#include <atomic>

class QThread;

class EpicInstaller : public QObject {
  Q_OBJECT

 public:
  struct Request {
    QString appName;
    QString namespaceId;
    QString catalogItemId;
    QString buildVersion;
    QString assetId;
    QString labelName;
    QString accountId;
    QString accessToken;
    QString refreshToken;
    QString installBase;
    QString title;
  };

  explicit EpicInstaller(QObject* parent = nullptr);
  ~EpicInstaller() override;

  void start(const Request& request);
  void cancel();

 signals:
  void progress(int percent, const QString& stage);
  void sessionRefreshed(const QString& accountId, const QString& accessToken, const QString& refreshToken);
  void finished(bool ok, const QString& error, const QString& installPath, const QString& exePath,
                const QString& launchArgs, const QString& buildVersion);

 private:
  void run(Request request);
  void emitProgress(int percent, const QString& stage);
  void emitFinished(bool ok, const QString& error, const QString& installPath, const QString& exePath,
                    const QString& launchArgs, const QString& buildVersion);
  void emitSession(const QString& accountId, const QString& accessToken, const QString& refreshToken);

  QThread* thread_ = nullptr;
  std::atomic<bool> cancel_{false};
};
