#pragma once
// Connected game stores (Steam and Epic Games): accounts, the games they own and the games installed on this PC.
// Original code written for Rancha. The store endpoints and the way their accounts work were checked against the
// Irori launcher's public source (GPL-3.0-or-later); no Irori code was copied.
//
// The recognized games are handed to LibraryModel (inside the Games section): installed games normal, owned games
// that are not installed faded. Tokens are kept in game-stores.json (owner-only file permissions) and are never logged.
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;
class QNetworkReply;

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

 public:
  explicit GameStoresBridge(QObject* parent = nullptr);
  ~GameStoresBridge() override;

  bool started() const { return started_; }
  bool busy() const { return steamBusy_ || epicBusy_; }
  bool steamLinked() const { return !steamApiKey_.isEmpty() && !steamId_.isEmpty(); }
  bool epicLinked() const { return !epicRefreshToken_.isEmpty(); }
  QString steamId() const { return steamId_; }
  QString suggestedSteamId() const { return suggestedSteamId_; }
  QString epicAccountName() const { return epicAccountName_; }
  QString steamError() const { return steamError_; }
  QString epicError() const { return epicError_; }
  QString status() const { return status_; }
  QString lastRefresh() const { return lastRefresh_; }
  int gameCount() const { return static_cast<int>(games_.size()); }
  int installedCount() const;
  int revision() const { return revision_; }

  // Called once when the main window is ready: scans local Steam/Epic installs, then refreshes the connected
  // accounts once if the network answers. Games already cached are available immediately, even offline.
  Q_INVOKABLE void start();
  Q_INVOKABLE void refreshNow();
  Q_INVOKABLE void connectSteam(const QString& apiKey, const QString& steamId);
  Q_INVOKABLE void disconnectSteam();
  Q_INVOKABLE void connectEpic(const QString& pasted);
  Q_INVOKABLE void disconnectEpic();
  Q_INVOKABLE void openSteamKeyPage() const;
  Q_INVOKABLE void openEpicLoginPage() const;
  Q_INVOKABLE QString installGame(const QString& target);
  Q_INVOKABLE bool isStoreGame(const QString& target) const;
  Q_INVOKABLE bool isNotInstalled(const QString& target) const;
  Q_INVOKABLE bool isInstalled(const QString& target) const;
  Q_INVOKABLE QString coverForTarget(const QString& target) const;
  Q_INVOKABLE QString storeName(const QString& target) const;

  // [{key, name, target, prefix, installed, store, storeId}] for LibraryModel::syncStoreGames().
  Q_INVOKABLE QVariantList gamesForLibrary() const;
  // LibraryModel reports which library item belongs to each recognized game (key -> item id).
  Q_INVOKABLE void setItemIds(const QVariantMap& itemIds);

 signals:
  void changed();
  void gamesChanged();   // the list/states of recognized games changed: add/update them in Games
  void coversChanged();  // a cover file was downloaded: repaint

 private:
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
  void fetchSteam();
  void mergeSteam(const QVector<Game>& owned);
  void finishSteam(const QVector<Game>& owned, const QString& error);
  void fetchEpicAssets();
  void fetchEpicCatalogs(const QVector<Game>& assets, const QString& token);
  void mergeEpic(const QVector<Game>& assets, const QString& error);
  void requestCover(Game& game);
  void downloadCover(const QString& key, const QString& url);
  void finishCovers();
  Game* findByTarget(const QString& target);
  const Game* findByTarget(const QString& target) const;
  static QString keyFor(const QString& store, const QString& storeId);

  QNetworkAccessManager* network_ = nullptr;
  QHash<QString, Game> games_;
  QString steamApiKey_;
  QString steamId_;
  QString suggestedSteamId_;
  QString steamError_;
  QString epicRefreshToken_;
  QString epicAccessToken_;
  QString epicAccountId_;
  QString epicAccountName_;
  QString epicError_;
  QString status_;
  QString lastRefresh_;
  bool started_ = false;
  bool steamBusy_ = false;
  bool epicBusy_ = false;
  int steamGen_ = 0;
  int epicGen_ = 0;
  int revision_ = 0;
  int coversInFlight_ = 0;
  QVector<QNetworkReply*> activeReplies_;
};
