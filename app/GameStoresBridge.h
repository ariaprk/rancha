#pragma once
// Connected game stores (Steam and Epic Games): accounts, the games they own and the games installed on this PC.
// Original code written for Rancha. The store endpoints and the way their accounts work were checked against the
// Irori launcher's public source (GPL-3.0-or-later); no Irori code was copied.
//
// Several accounts can be connected per store. Their libraries are merged into one Games list: a game owned by
// more than one account appears once and remembers all the accounts that own it (like Irori's game owners).
// Installed games normal, owned games that are not installed faded. Epic games are installed directly by
// EpicInstaller without the Epic Launcher. Tokens are kept in game-stores.json (owner-only permissions) and are
// never logged.
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;
class QNetworkReply;
class EpicInstaller;

class GameStoresBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool started READ started NOTIFY changed)
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(bool steamLinked READ steamLinked NOTIFY changed)
  Q_PROPERTY(bool epicLinked READ epicLinked NOTIFY changed)
  Q_PROPERTY(QString steamId READ steamId NOTIFY changed)
  Q_PROPERTY(QString suggestedSteamId READ suggestedSteamId NOTIFY changed)
  Q_PROPERTY(QString epicAccountName READ epicAccountName NOTIFY changed)
  Q_PROPERTY(QString steamError READ steamError NOTIFY changed)
  Q_PROPERTY(QString epicError READ epicError NOTIFY changed)
  Q_PROPERTY(QString lastRefresh READ lastRefresh NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(int gameCount READ gameCount NOTIFY gamesChanged)
  Q_PROPERTY(int installedCount READ installedCount NOTIFY gamesChanged)
  Q_PROPERTY(int revision READ revision NOTIFY changed)
  // [{id, steamId, label, games, error}] and [{id, accountId, displayName, games, error}]
  Q_PROPERTY(QVariantList steamAccounts READ steamAccounts NOTIFY changed)
  Q_PROPERTY(QVariantList epicAccounts READ epicAccounts NOTIFY changed)
  // Where direct Epic installs are put (default: ~/Games/Rancha).
  Q_PROPERTY(QString installFolder READ installFolder WRITE setInstallFolder NOTIFY changed)
  // Direct Epic install progress shown on the game screen / settings.
  Q_PROPERTY(bool installBusy READ installBusy NOTIFY installChanged)
  Q_PROPERTY(QString installName READ installName NOTIFY installChanged)
  Q_PROPERTY(QString installTarget READ installTarget NOTIFY installChanged)
  Q_PROPERTY(int installProgress READ installProgress NOTIFY installChanged)
  Q_PROPERTY(QString installStage READ installStage NOTIFY installChanged)
  Q_PROPERTY(QString installError READ installError NOTIFY installChanged)

 public:
  explicit GameStoresBridge(QObject* parent = nullptr);
  ~GameStoresBridge() override;

  bool started() const { return started_; }
  bool busy() const { return steamBusy_ || epicBusy_ || installBusy_; }
  bool steamLinked() const { return !steamAccounts_.isEmpty(); }
  bool epicLinked() const { return !epicAccounts_.isEmpty(); }
  QString steamId() const { return steamAccounts_.isEmpty() ? QString() : steamAccounts_.first().steamId; }
  QString suggestedSteamId() const { return suggestedSteamId_; }
  QString epicAccountName() const { return epicAccounts_.isEmpty() ? QString() : epicAccounts_.first().displayName; }
  QString steamError() const { return steamError_; }
  QString epicError() const { return epicError_; }
  QString status() const { return status_; }
  QString lastRefresh() const { return lastRefresh_; }
  int gameCount() const { return static_cast<int>(games_.size()); }
  int installedCount() const;
  int revision() const { return revision_; }
  QVariantList steamAccounts() const;
  QVariantList epicAccounts() const;
  QString installFolder() const;
  void setInstallFolder(const QString& folder);
  bool installBusy() const { return installBusy_; }
  QString installName() const { return installName_; }
  QString installTarget() const { return installTarget_; }
  int installProgress() const { return installProgress_; }
  QString installStage() const { return installStage_; }
  QString installError() const { return installError_; }

  // Called once when the main window is ready: scans local Steam/Epic installs, then refreshes the connected
  // accounts once if the network answers. Games already cached are available immediately, even offline.
  Q_INVOKABLE void start();
  Q_INVOKABLE void refreshNow();
  Q_INVOKABLE void connectSteam(const QString& apiKey, const QString& steamId);
  Q_INVOKABLE void disconnectSteam();
  Q_INVOKABLE void removeSteamAccount(const QString& id);
  Q_INVOKABLE void connectEpic(const QString& pasted);
  Q_INVOKABLE void disconnectEpic();
  Q_INVOKABLE void removeEpicAccount(const QString& id);
  Q_INVOKABLE void openSteamKeyPage() const;
  Q_INVOKABLE void openEpicLoginPage() const;
  Q_INVOKABLE QString installGame(const QString& target);
  Q_INVOKABLE QString cancelInstall();
  Q_INVOKABLE bool isStoreGame(const QString& target) const;
  Q_INVOKABLE bool isNotInstalled(const QString& target) const;
  Q_INVOKABLE bool isInstalled(const QString& target) const;
  Q_INVOKABLE bool isInstalling(const QString& target) const;
  Q_INVOKABLE QString coverForTarget(const QString& target) const;
  // One attempt for every store cover that is still missing; called when entering the Games page.
  Q_INVOKABLE void retryMissingCovers();
  Q_INVOKABLE QString storeName(const QString& target) const;

  // [{key, name, target, prefix, installed, store, storeId, itemId, cover}] for LibraryModel::syncStoreGames().
  Q_INVOKABLE QVariantList gamesForLibrary() const;
  // LibraryModel reports which library item belongs to each recognized game (key -> item id).
  Q_INVOKABLE void setItemIds(const QVariantMap& itemIds);

 signals:
  void changed();
  void gamesChanged();   // the list/states of recognized games changed: add/update them in Games
  void coversChanged();  // a cover file was downloaded: repaint
  void installChanged();

 private:
  struct SteamAccount {
    QString id;         // the 64-bit Steam ID (unique)
    QString steamId;
    QString apiKey;
    QString displayName;
    QString error;
  };
  struct EpicAccount {
    QString id;         // Epic account id (or a local fallback slot)
    QString accountId;
    QString displayName;
    QString refreshToken;
    QString accessToken;
    QString error;
  };
  struct Game {
    QString key;         // "steam:<appid>" or "epic:<appName>"
    QString store;       // "steam" | "epic"
    QString storeId;     // Steam app id, or Epic appName
    QString namespaceId; // Epic namespace
    QString name;
    QString target;
    QString exePath;
    QString prefix;
    QString coverUrl;
    QString coverPath;
    QString localCover;
    QString catalogItemId;
    QString itemId;
    QString buildVersion;
    QString assetId;
    QString labelName;
    QString installPath;
    QString launchArgs;
    QStringList owners;  // "steam:<steamId>" / "epic:<accountId>"
    bool owned = false;
    bool installed = false;
  };

  void load();
  void save() const;
  void bump();
  void setStatus(const QString& text);
  void updateTarget(Game& game);
  void scanLocal();
  void scanLocalSteam(const QString& home);
  void scanLocalEpic(const QString& home);
  void detectSteamId();
  void refreshRemote();
  void fetchSteamAll();
  void fetchEpicAll();
  void requestCover(Game& game);
  void downloadCover(const QString& key, const QString& url);
  void finishCovers();
  QString startEpicInstall(const QString& target, const Game& game);
  void onInstallProgress(int percent, const QString& stage);
  void onInstallFinished(bool ok, const QString& error, const QString& installPath, const QString& exePath,
                         const QString& launchArgs, const QString& buildVersion);
  void onSessionRefreshed(const QString& accountId, const QString& accessToken, const QString& refreshToken);
  Game* findByTarget(const QString& target);
  const Game* findByTarget(const QString& target) const;
  int steamAccountIndex(const QString& id) const;
  int epicAccountIndex(const QString& id) const;
  static QString keyFor(const QString& store, const QString& storeId);
  static QString ownerToken(const QString& store, const QString& accountId);
  static bool hasOwner(const Game& game, const QString& store, const QString& accountId);

  QNetworkAccessManager* network_ = nullptr;
  QHash<QString, Game> games_;
  QSet<QString> installedSteamIds_;  // Steam app ids found in the local Steam libraries by the last scan
  QVector<SteamAccount> steamAccounts_;
  QVector<EpicAccount> epicAccounts_;
  QString suggestedSteamId_;
  QString steamError_;
  QString epicError_;
  QString status_;
  QString lastRefresh_;
  QString installFolder_;
  QString installKey_;
  QString installAccountKey_;
  QString installTarget_;
  QString installName_;
  QString installStage_;
  QString installError_;
  int installProgress_ = 0;
  bool started_ = false;
  bool steamBusy_ = false;
  bool epicBusy_ = false;
  bool installBusy_ = false;
  int steamGen_ = 0;
  int epicGen_ = 0;
  int revision_ = 0;
  int coversInFlight_ = 0;
  QSet<QString> coverInFlightKeys_;
  EpicInstaller* installer_ = nullptr;
  QVector<QNetworkReply*> activeReplies_;
};
