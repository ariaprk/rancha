#include "GameStoresBridge.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <exception>
#include <functional>
#include <memory>

#include "EpicInstaller.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/wine.h"
#include "rancha/steam_library.h"

namespace steam = rancha::steam;

namespace {

const char* kEpicClientId = "34a02cf8f4414e29b15921876da36f9a";
const char* kEpicClientSecret = "daafbccc737745039dffe53d94fc76cf";
const char* kEpicLoginUrl =
    "https://www.epicgames.com/id/login?redirectUrl=https%3A%2F%2Fwww.epicgames.com%2Fid%2Fapi%2Fredirect"
    "%3FclientId%3D34a02cf8f4414e29b15921876da36f9a%26responseType%3Dcode";
const char* kSteamKeyUrl = "https://steamcommunity.com/dev/apikey";
const char* kEpicTokenUrl = "https://account-public-service-prod03.ol.epicgames.com/account/api/oauth/token";
const char* kEpicAssetsUrl = "https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/public/assets/Windows?label=Live";
const char* kEpicCatalogBase = "https://catalog-public-service-prod06.ol.epicgames.com/catalog/api/shared/namespace/";

QString steamCoverUrl(const QString& appId) {
  return QStringLiteral("https://shared.steamstatic.com/store_item_assets/steam/apps/%1/library_600x900.jpg").arg(appId);
}

QString epicArt(const QJsonObject& item) {
  const QJsonArray images = item.value(QStringLiteral("keyImages")).toArray();
  const QStringList wanted = {QStringLiteral("DieselGameBoxTall"), QStringLiteral("OfferImageTall"),
                              QStringLiteral("DieselStoreFrontTall"), QStringLiteral("DieselGameBox"),
                              QStringLiteral("OfferImageWide"), QStringLiteral("Thumbnail")};
  for (const QString& type : wanted) {
    for (const QJsonValue& value : images) {
      const QJsonObject image = value.toObject();
      if (image.value(QStringLiteral("type")).toString() == type) {
        const QString url = image.value(QStringLiteral("url")).toString();
        if (!url.isEmpty()) return url;
      }
    }
  }
  return {};
}

QString normalizeFile(QString path) { return QDir::cleanPath(QFileInfo(path).absoluteFilePath()); }

QString defaultInstallFolder() {
  const std::filesystem::path folder = rancha::ranchaFolder();
  if (folder.empty()) return {};
  return QString::fromStdString(rancha::utf8Of(folder / "Games"));
}

QString steamToken(const QString& accountId) { return QStringLiteral("steam:") + accountId; }
QString epicToken(const QString& accountId) { return QStringLiteral("epic:") + accountId; }

void addOwner(QStringList& owners, const QString& token) {
  if (!owners.contains(token)) owners.append(token);
}

QString steamLinkAppId(const QString& target) {
  const auto id = rancha::steam::appIdOfLink(target.toStdString());
  return id ? QString::fromStdString(*id) : QString();
}

QString epicLinkAppName(const QString& target) {
  const QString trimmed = target.trimmed();
  if (!trimmed.startsWith(QStringLiteral("epic://"), Qt::CaseInsensitive)) return {};
  QString app = trimmed.mid(7);
  const int slash = app.indexOf(QLatin1Char('/'));
  if (slash >= 0) app = app.left(slash);
  while (app.endsWith(QLatin1Char('/'))) app.chop(1);
  return app;
}

}  // namespace

GameStoresBridge::GameStoresBridge(QObject* parent) : QObject(parent) {
  network_ = new QNetworkAccessManager(this);
  load();
  detectSteamId();
}

GameStoresBridge::~GameStoresBridge() {
  if (installer_) {
    installer_->cancel();
    delete installer_;
    installer_ = nullptr;
  }
  for (QNetworkReply* reply : activeReplies_) {
    if (reply) reply->abort();
  }
}

QString GameStoresBridge::keyFor(const QString& store, const QString& storeId) { return store + QLatin1Char(':') + storeId; }

QString GameStoresBridge::ownerToken(const QString& store, const QString& accountId) {
  return store + QLatin1Char(':') + accountId;
}

bool GameStoresBridge::hasOwner(const Game& game, const QString& store, const QString& accountId) {
  return game.owners.contains(ownerToken(store, accountId));
}

int GameStoresBridge::steamAccountIndex(const QString& id) const {
  for (int i = 0; i < steamAccounts_.size(); ++i)
    if (steamAccounts_[i].id == id) return i;
  return -1;
}

int GameStoresBridge::epicAccountIndex(const QString& id) const {
  for (int i = 0; i < epicAccounts_.size(); ++i)
    if (epicAccounts_[i].id == id || epicAccounts_[i].accountId == id) return i;
  return -1;
}

QVariantList GameStoresBridge::steamAccounts() const {
  QVariantList out;
  for (const SteamAccount& account : steamAccounts_) {
    int games = 0;
    for (auto it = games_.constBegin(); it != games_.constEnd(); ++it)
      if (it->store == QLatin1String("steam") && hasOwner(it.value(), QStringLiteral("steam"), account.id)) ++games;
    out.append(QVariantMap{{QStringLiteral("id"), account.id},
                           {QStringLiteral("steamId"), account.steamId},
                           {QStringLiteral("label"), account.displayName.isEmpty() ? account.steamId : account.displayName},
                           {QStringLiteral("games"), games},
                           {QStringLiteral("error"), account.error}});
  }
  return out;
}

QVariantList GameStoresBridge::epicAccounts() const {
  QVariantList out;
  for (const EpicAccount& account : epicAccounts_) {
    int games = 0;
    for (auto it = games_.constBegin(); it != games_.constEnd(); ++it)
      if (it->store == QLatin1String("epic") && hasOwner(it.value(), QStringLiteral("epic"), account.id)) ++games;
    const QString label = !account.displayName.isEmpty()
                              ? account.displayName
                              : (!account.accountId.isEmpty() ? account.accountId : account.id);
    out.append(QVariantMap{{QStringLiteral("id"), account.id},
                           {QStringLiteral("accountId"), account.accountId},
                           {QStringLiteral("displayName"), account.displayName},
                           {QStringLiteral("label"), label},
                           {QStringLiteral("games"), games},
                           {QStringLiteral("error"), account.error}});
  }
  return out;
}

QString GameStoresBridge::installFolder() const { return installFolder_.isEmpty() ? defaultInstallFolder() : installFolder_; }

void GameStoresBridge::setInstallFolder(const QString& folder) {
  const QString cleaned = folder.trimmed();
  if (installFolder_ == cleaned) return;
  installFolder_ = cleaned;
  save();
  emit changed();
}

int GameStoresBridge::installedCount() const {
  int n = 0;
  for (const Game& game : games_)
    if (game.installed) ++n;
  return n;
}

void GameStoresBridge::bump() {
  ++revision_;
  emit changed();
}

void GameStoresBridge::setStatus(const QString& text) {
  if (status_ == text) return;
  status_ = text;
  emit changed();
}

void GameStoresBridge::load() {
  games_.clear();
  steamAccounts_.clear();
  epicAccounts_.clear();
  lastRefresh_.clear();
  installFolder_.clear();
  try {
    const auto path = rancha::dataPaths().gameStores();
    QFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    installFolder_ = root.value(QStringLiteral("installFolder")).toString().trimmed();
    if (root.value(QStringLiteral("steamAccounts")).isArray()) {
      for (const QJsonValue& value : root.value(QStringLiteral("steamAccounts")).toArray()) {
        const QJsonObject o = value.toObject();
        SteamAccount account;
        account.apiKey = o.value(QStringLiteral("apiKey")).toString();
        account.steamId = o.value(QStringLiteral("steamId")).toString();
        account.id = account.steamId;
        account.displayName = o.value(QStringLiteral("displayName")).toString();
        if (account.apiKey.isEmpty() || account.steamId.isEmpty()) continue;
        if (steamAccountIndex(account.id) >= 0) continue;
        steamAccounts_.append(account);
      }
    } else {
      // Old single-account file: move its Steam login into the account list.
      const QJsonObject s = root.value(QStringLiteral("steam")).toObject();
      const QString apiKey = s.value(QStringLiteral("apiKey")).toString();
      const QString steamId = s.value(QStringLiteral("steamId")).toString();
      if (!apiKey.isEmpty() && !steamId.isEmpty()) {
        steamAccounts_.append(SteamAccount{steamId, steamId, apiKey, {}, {}});
      }
    }
    if (root.value(QStringLiteral("epicAccounts")).isArray()) {
      for (const QJsonValue& value : root.value(QStringLiteral("epicAccounts")).toArray()) {
        const QJsonObject o = value.toObject();
        EpicAccount account;
        account.accountId = o.value(QStringLiteral("accountId")).toString();
        account.id = o.value(QStringLiteral("id")).toString();
        if (account.id.isEmpty()) account.id = account.accountId;
        account.displayName = o.value(QStringLiteral("displayName")).toString();
        account.refreshToken = o.value(QStringLiteral("refreshToken")).toString();
        account.accessToken = o.value(QStringLiteral("accessToken")).toString();
        if (account.refreshToken.isEmpty()) continue;
        if (account.id.isEmpty()) account.id = QStringLiteral("epic-%1").arg(epicAccounts_.size() + 1);
        if (epicAccountIndex(account.id) >= 0) continue;
        epicAccounts_.append(account);
      }
    } else {
      const QJsonObject e = root.value(QStringLiteral("epic")).toObject();
      const QString refreshToken = e.value(QStringLiteral("refreshToken")).toString();
      if (!refreshToken.isEmpty()) {
        EpicAccount account;
        account.accountId = e.value(QStringLiteral("accountId")).toString();
        account.id = account.accountId.isEmpty() ? QStringLiteral("epic-main") : account.accountId;
        account.displayName = e.value(QStringLiteral("displayName")).toString();
        account.refreshToken = refreshToken;
        account.accessToken = e.value(QStringLiteral("accessToken")).toString();
        epicAccounts_.append(account);
      }
    }
    lastRefresh_ = root.value(QStringLiteral("lastRefresh")).toString();
    for (const QJsonValue& value : root.value(QStringLiteral("games")).toArray()) {
      const QJsonObject o = value.toObject();
      Game game;
      game.store = o.value(QStringLiteral("store")).toString();
      game.storeId = o.value(QStringLiteral("storeId")).toString();
      if (game.store.isEmpty() || game.storeId.isEmpty()) continue;
      game.key = keyFor(game.store, game.storeId);
      game.namespaceId = o.value(QStringLiteral("namespace")).toString();
      game.name = o.value(QStringLiteral("name")).toString();
      game.target = o.value(QStringLiteral("target")).toString();
      game.exePath = o.value(QStringLiteral("exePath")).toString();
      game.prefix = o.value(QStringLiteral("prefix")).toString();
      game.coverUrl = o.value(QStringLiteral("coverUrl")).toString();
      game.coverPath = o.value(QStringLiteral("coverPath")).toString();
      game.localCover = o.value(QStringLiteral("localCover")).toString();
      game.catalogItemId = o.value(QStringLiteral("catalogItemId")).toString();
      game.itemId = o.value(QStringLiteral("itemId")).toString();
      game.buildVersion = o.value(QStringLiteral("buildVersion")).toString();
      game.assetId = o.value(QStringLiteral("assetId")).toString();
      game.labelName = o.value(QStringLiteral("labelName")).toString();
      game.installPath = o.value(QStringLiteral("installPath")).toString();
      game.launchArgs = o.value(QStringLiteral("launchArgs")).toString();
      for (const QJsonValue& owner : o.value(QStringLiteral("owners")).toArray())
        addOwner(game.owners, owner.toString());
      game.owned = o.value(QStringLiteral("owned")).toBool();
      game.installed = o.value(QStringLiteral("installed")).toBool();
      if (game.owned && game.owners.isEmpty()) {
        // Old file without owners: attribute owned games to the first connected account of that store.
        if (game.store == QLatin1String("steam") && !steamAccounts_.isEmpty())
          game.owners.append(steamToken(steamAccounts_.first().id));
        else if (game.store == QLatin1String("epic") && !epicAccounts_.isEmpty())
          game.owners.append(epicToken(epicAccounts_.first().id));
      }
      QStringList validOwners;
      for (const QString& token : game.owners) {
        if (token.startsWith(QStringLiteral("steam:")) && game.store == QLatin1String("steam") &&
            steamAccountIndex(token.mid(6)) >= 0)
          addOwner(validOwners, token);
        else if (token.startsWith(QStringLiteral("epic:")) && game.store == QLatin1String("epic") &&
                 epicAccountIndex(token.mid(5)) >= 0)
          addOwner(validOwners, token);
      }
      game.owners = validOwners;
      game.owned = !game.owners.isEmpty();
      if (!game.owned && !game.installed) continue;
      updateTarget(game);
      games_.insert(game.key, game);
    }
  } catch (const std::exception&) {
    // no data folder: stores simply stay empty
  }
}

void GameStoresBridge::save() const {
  try {
    const auto paths = rancha::dataPaths();
    QDir().mkpath(QString::fromStdString(paths.root.string()));
    QJsonObject root;
    root[QStringLiteral("version")] = 2;
    if (!installFolder_.isEmpty()) root[QStringLiteral("installFolder")] = installFolder_;
    QJsonArray steamList;
    for (const SteamAccount& account : steamAccounts_) {
      QJsonObject o;
      o[QStringLiteral("apiKey")] = account.apiKey;
      o[QStringLiteral("steamId")] = account.steamId;
      o[QStringLiteral("displayName")] = account.displayName;
      steamList.append(o);
    }
    root[QStringLiteral("steamAccounts")] = steamList;
    QJsonArray epicList;
    for (const EpicAccount& account : epicAccounts_) {
      QJsonObject o;
      o[QStringLiteral("id")] = account.id;
      o[QStringLiteral("accountId")] = account.accountId;
      o[QStringLiteral("displayName")] = account.displayName;
      o[QStringLiteral("refreshToken")] = account.refreshToken;
      o[QStringLiteral("accessToken")] = account.accessToken;
      epicList.append(o);
    }
    root[QStringLiteral("epicAccounts")] = epicList;
    root[QStringLiteral("lastRefresh")] = lastRefresh_;
    QJsonArray list;
    for (const Game& game : games_) {
      QJsonObject o;
      o[QStringLiteral("store")] = game.store;
      o[QStringLiteral("storeId")] = game.storeId;
      o[QStringLiteral("namespace")] = game.namespaceId;
      o[QStringLiteral("name")] = game.name;
      o[QStringLiteral("target")] = game.target;
      o[QStringLiteral("exePath")] = game.exePath;
      o[QStringLiteral("prefix")] = game.prefix;
      o[QStringLiteral("coverUrl")] = game.coverUrl;
      o[QStringLiteral("coverPath")] = game.coverPath;
      o[QStringLiteral("localCover")] = game.localCover;
      o[QStringLiteral("catalogItemId")] = game.catalogItemId;
      o[QStringLiteral("itemId")] = game.itemId;
      o[QStringLiteral("buildVersion")] = game.buildVersion;
      o[QStringLiteral("assetId")] = game.assetId;
      o[QStringLiteral("labelName")] = game.labelName;
      o[QStringLiteral("installPath")] = game.installPath;
      o[QStringLiteral("launchArgs")] = game.launchArgs;
      QJsonArray owners;
      for (const QString& owner : game.owners) owners.append(owner);
      o[QStringLiteral("owners")] = owners;
      o[QStringLiteral("owned")] = game.owned;
      o[QStringLiteral("installed")] = game.installed;
      list.append(o);
    }
    root[QStringLiteral("games")] = list;
    const QString path = QString::fromStdString(paths.gameStores().string());
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!out.commit()) return;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  } catch (const std::exception&) {
    // saving is best effort; nothing is logged because the file holds tokens
  }
}

void GameStoresBridge::updateTarget(Game& game) {
  if (game.store == QLatin1String("steam")) {
    game.target = QStringLiteral("steam://rungameid/%1").arg(game.storeId);
  } else if (game.installed && !game.exePath.isEmpty()) {
    game.target = normalizeFile(game.exePath);
  } else {
    game.target = QStringLiteral("epic://%1").arg(game.storeId);
  }
}

void GameStoresBridge::detectSteamId() {
  try {
#ifdef _WIN32
    std::vector<std::string> candidates;
    const auto read = [&candidates](const QString& key, const QString& name) {
      const QSettings settings(key, QSettings::NativeFormat);
      const QString value = settings.value(name).toString().trimmed();
      if (!value.isEmpty()) candidates.push_back(value.toStdString());
    };
    read(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QStringLiteral("SteamPath"));
    read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QStringLiteral("InstallPath"));
    read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam"), QStringLiteral("InstallPath"));
    candidates = steam::windowsSteamCandidates(candidates, qEnvironmentVariable("ProgramFiles(x86)").toStdString(),
                                               qEnvironmentVariable("ProgramFiles").toStdString());
#else
    const auto candidates = rancha::linuxSteamDirs(QDir::homePath().toStdString());
#endif
    const steam::SteamFs fs = steam::realSteamFs();
    for (const std::string& install : steam::steamInstalls(candidates, fs)) {
      const auto text = fs.readText(install + "/config/loginusers.vdf");
      if (!text) continue;
      const steam::Vdf doc = steam::parseVdf(*text);
      const steam::Vdf* users = doc.get("users");
      if (!users || !users->isObject) continue;
      QString fallback;
      for (const auto& [id, info] : users->children) {
        if (!info.isObject) continue;
        const QString sid = QString::fromStdString(id);
        if (sid.size() < 17 || sid.size() > 20 || sid.toULongLong() == 0) continue;
        if (fallback.isEmpty()) fallback = sid;
        const std::string* recent = info.value("MostRecent");
        if (recent && *recent == "1") {
          suggestedSteamId_ = sid;
          return;
        }
      }
      if (!fallback.isEmpty()) suggestedSteamId_ = fallback;
    }
  } catch (const std::exception&) {
  }
}

void GameStoresBridge::start() {
  if (started_) return;
  started_ = true;
  scanLocal();
  save();
  emit gamesChanged();
  bump();
  refreshRemote();
}

void GameStoresBridge::refreshNow() {
  if (!started_) started_ = true;
  scanLocal();
  save();
  emit gamesChanged();
  bump();
  refreshRemote();
}

void GameStoresBridge::scanLocal() {
  const QString home = QDir::homePath();
  scanLocalSteam(home);
  scanLocalEpic(home);
  for (auto it = games_.begin(); it != games_.end();) {
    Game& game = it.value();
    updateTarget(game);
    if (!game.owned && !game.installed) {
      it = games_.erase(it);
    } else {
      ++it;
    }
  }
}

void GameStoresBridge::scanLocalSteam(const QString& home) {
  QSet<QString> installedIds;
  installedSteamIds_.clear();
  try {
#ifdef _WIN32
    std::vector<std::string> registry;
    const auto read = [&registry](const QString& key, const QString& name) {
      const QSettings settings(key, QSettings::NativeFormat);
      const QString value = settings.value(name).toString().trimmed();
      if (!value.isEmpty()) registry.push_back(value.toStdString());
    };
    read(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QStringLiteral("SteamPath"));
    read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QStringLiteral("InstallPath"));
    read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam"), QStringLiteral("InstallPath"));
    const auto candidates = steam::windowsSteamCandidates(registry, qEnvironmentVariable("ProgramFiles(x86)").toStdString(),
                                                          qEnvironmentVariable("ProgramFiles").toStdString());
#else
    const auto candidates = rancha::linuxSteamDirs(home.toStdString());
#endif
    const steam::SteamFs fs = steam::realSteamFs();
    const auto installs = steam::steamInstalls(candidates, fs);
    const auto libraries = steam::steamLibraries(installs, fs);
    for (const steam::SteamGame& found : steam::installedGames(libraries, fs)) {
      const QString appId = QString::fromStdString(found.appId);
      installedIds.insert(appId);
      installedSteamIds_.insert(appId);
      const QString key = keyFor(QStringLiteral("steam"), appId);
      Game& game = games_[key];
      game.key = key;
      game.store = QStringLiteral("steam");
      game.storeId = appId;
      if (game.name.isEmpty()) game.name = QString::fromStdString(found.name);
      game.installed = true;
      if (game.coverUrl.isEmpty()) game.coverUrl = steamCoverUrl(appId);
      if (const auto cover = steam::cachedCover(installs, found.appId, fs))
        game.localCover = QString::fromStdString(*cover);
      updateTarget(game);
    }
  } catch (const std::exception&) {
  }
  for (const QString& appId : installedIds) installedSteamIds_.insert(appId);
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("steam")) {
      if (!installedIds.contains(it->storeId)) {
        it->installed = false;
        it->localCover.clear();
        if (!it->owned) { it = games_.erase(it); continue; }
      }
    }
    ++it;
  }
}

void GameStoresBridge::scanLocalEpic(const QString& home) {
  QSet<QString> installedApps;
  const QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
  QStringList folders;
  folders << (configHome.isEmpty() ? home + QStringLiteral("/.config") : configHome) + QStringLiteral("/heroic")
          << home + QStringLiteral("/.config/heroic")
          << home + QStringLiteral("/.var/app/com.heroicgameslauncher.hgl/config/heroic");
  QStringList checked;
  for (const QString& folder : folders) {
    const QString canonical = QFileInfo(folder).canonicalFilePath();
    if (canonical.isEmpty() || !QFileInfo(canonical).isDir() || checked.contains(canonical)) continue;
    checked << canonical;
    const QString installedPath = canonical + QStringLiteral("/legendaryConfig/legendary/installed.json");
    QFile file(installedPath);
    if (!file.open(QIODevice::ReadOnly)) continue;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
      const QJsonObject info = it.value().toObject();
      const QString appName = it.key();
      QString exe = info.value(QStringLiteral("executable")).toString();
      const QString installPath = info.value(QStringLiteral("install_path")).toString();
      if (exe.isEmpty()) continue;
      if (!QDir::isAbsolutePath(exe) && !installPath.isEmpty()) exe = QDir(installPath).filePath(exe);
      if (installPath.isEmpty() && exe.isEmpty()) continue;
      QString name = info.value(QStringLiteral("title")).toString();
      if (name.isEmpty()) name = appName;
      installedApps.insert(appName);
      const QString key = keyFor(QStringLiteral("epic"), appName);
      Game& game = games_[key];
      game.key = key;
      game.store = QStringLiteral("epic");
      game.storeId = appName;
      if (game.name.isEmpty()) game.name = name;
      game.installed = true;
      game.exePath = normalizeFile(exe);
      if (!installPath.isEmpty()) game.installPath = normalizeFile(installPath);
      QString prefix = info.value(QStringLiteral("wine_prefix")).toString();
      if (prefix.isEmpty()) prefix = info.value(QStringLiteral("prefix")).toString();
      if (!prefix.isEmpty()) game.prefix = prefix;
      updateTarget(game);
    }
  }
  // Rancha's own direct Epic installs (marker + remembered install path / executable).
  for (auto it = games_.begin(); it != games_.end(); ++it) {
    Game& game = it.value();
    if (game.store != QLatin1String("epic")) continue;
    if (game.installPath.isEmpty() || game.exePath.isEmpty()) continue;
    if (QFileInfo::exists(game.exePath) && QDir(game.installPath).exists()) {
      game.installed = true;
      installedApps.insert(game.storeId);
      updateTarget(game);
    }
  }
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("epic")) {
      if (!installedApps.contains(it->storeId)) {
        it->installed = false;
        it->exePath.clear();
        if (!it->owned) { it = games_.erase(it); continue; }
        updateTarget(it.value());
      }
    }
    ++it;
  }
}

void GameStoresBridge::refreshRemote() {
  if (steamLinked()) fetchSteamAll();
  else { ++steamGen_; steamBusy_ = false; }
  if (epicLinked()) fetchEpicAll();
  else { ++epicGen_; epicBusy_ = false; }
  bump();
}

void GameStoresBridge::connectSteam(const QString& apiKey, const QString& steamId) {
  const QString key = apiKey.trimmed();
  const QString id = steamId.trimmed();
  if (key.isEmpty()) { steamError_ = tr("Paste your Steam Web API key first."); bump(); return; }
  if (id.isEmpty() || id.toULongLong() == 0) { steamError_ = tr("Enter your 64-bit Steam ID."); bump(); return; }
  steamError_.clear();
  int index = steamAccountIndex(id);
  if (index >= 0) {
    steamAccounts_[index].apiKey = key;
    steamAccounts_[index].steamId = id;
    steamAccounts_[index].error.clear();
  } else {
    steamAccounts_.append(SteamAccount{id, id, key, {}, {}});
  }
  save();
  bump();
  fetchSteamAll();
}

void GameStoresBridge::disconnectSteam() {
  ++steamGen_;
  steamAccounts_.clear();
  steamError_.clear();
  steamBusy_ = false;
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("steam")) {
      it->owners.clear();
      it->owned = false;
      if (!it->installed) { it = games_.erase(it); continue; }
    }
    ++it;
  }
  save();
  emit gamesChanged();
  bump();
}

void GameStoresBridge::removeSteamAccount(const QString& id) {
  const int index = steamAccountIndex(id);
  if (index < 0) return;
  const QString token = steamToken(steamAccounts_[index].id);
  steamAccounts_.removeAt(index);
  steamError_.clear();
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("steam")) {
      it->owners.removeAll(token);
      it->owned = !it->owners.isEmpty();
      if (!it->owned && !it->installed) { it = games_.erase(it); continue; }
    }
    ++it;
  }
  save();
  emit gamesChanged();
  bump();
  if (steamLinked()) fetchSteamAll();
  else { ++steamGen_; steamBusy_ = false; bump(); }
}

void GameStoresBridge::fetchSteamAll() {
  const int generation = ++steamGen_;
  steamBusy_ = true;
  steamError_.clear();
  bump();
  if (steamAccounts_.isEmpty()) {
    steamBusy_ = false;
    bump();
    return;
  }
  struct SteamResult {
    bool ok = false;
    QString error;
    QVector<Game> games;
  };
  auto results = std::make_shared<QHash<QString, SteamResult>>();
  auto pending = std::make_shared<int>(steamAccounts_.size());
  auto finishAll = std::make_shared<std::function<void()>>();
  *finishAll = [this, generation, results] {
    if (generation != steamGen_) return;
    steamBusy_ = false;
    bool anyOk = false;
    for (SteamAccount& account : steamAccounts_) {
      const auto it = results->constFind(account.id);
      if (it == results->constEnd()) continue;
      if (it->ok) {
        account.error.clear();
        anyOk = true;
      } else if (!it->error.isEmpty()) {
        account.error = it->error;
      }
    }
    // Owners preserved for accounts whose fetch failed (or that are no longer present are dropped).
    QHash<QString, QStringList> ownersByKey;
    for (const Game& old : games_) {
      if (old.store != QLatin1String("steam")) continue;
      for (const QString& token : old.owners) {
        if (!token.startsWith(QStringLiteral("steam:"))) continue;
        const QString accountId = token.mid(6);
        const int idx = steamAccountIndex(accountId);
        if (idx < 0) continue;
        const auto r = results->constFind(accountId);
        if (r == results->constEnd() || !r->ok) ownersByKey[old.key].append(token);
      }
    }
    QHash<QString, Game> incomingByKey;
    for (const SteamAccount& account : steamAccounts_) {
      const auto r = results->constFind(account.id);
      if (r == results->constEnd() || !r->ok) continue;
      const QString token = steamToken(account.id);
      for (const Game& game : r->games) {
        QStringList& owners = ownersByKey[game.key];
        addOwner(owners, token);
        if (!incomingByKey.contains(game.key)) {
          incomingByKey.insert(game.key, game);
        } else {
          Game& dst = incomingByKey[game.key];
          if (dst.name.isEmpty()) dst.name = game.name;
          if (dst.coverUrl.isEmpty()) dst.coverUrl = game.coverUrl;
        }
      }
    }
    QHash<QString, Game> next;
    for (auto it = games_.constBegin(); it != games_.constEnd(); ++it) {
      const Game& old = it.value();
      if (old.store != QLatin1String("steam")) {
        next.insert(old.key, old);
        continue;
      }
      const QStringList owners = ownersByKey.value(old.key);
      const bool hasIncoming = incomingByKey.contains(old.key);
      if (hasIncoming) {
        Game game = incomingByKey.value(old.key);
        game.installed = old.installed;
        game.exePath = old.exePath;
        game.prefix = old.prefix;
        game.localCover = old.localCover;
        game.coverPath = old.coverPath;
        game.itemId = old.itemId;
        game.coverUrl = game.coverUrl.isEmpty() ? old.coverUrl : game.coverUrl;
        game.name = game.name.isEmpty() ? old.name : game.name;
        game.owners = owners;
        game.owned = !owners.isEmpty();
        updateTarget(game);
        next.insert(game.key, game);
      } else {
        Game game = old;
        game.owners = owners;
        game.owned = !owners.isEmpty();
        if (!game.owned && !game.installed) continue;
        updateTarget(game);
        next.insert(game.key, game);
      }
    }
    for (auto it = incomingByKey.constBegin(); it != incomingByKey.constEnd(); ++it) {
      if (next.contains(it.key())) continue;
      const QStringList owners = ownersByKey.value(it.key());
      if (owners.isEmpty()) continue;
      Game game = it.value();
      game.owners = owners;
      game.owned = true;
      updateTarget(game);
      next.insert(game.key, game);
    }
    games_ = next;
    if (anyOk) lastRefresh_ = QDateTime::currentDateTime().toString(Qt::ISODate);
    for (Game& game : games_) {
      if (game.store == QLatin1String("steam") && game.coverPath.isEmpty() && !game.coverUrl.isEmpty())
        requestCover(game);
    }
    save();
    emit gamesChanged();
    bump();
  };
  for (const SteamAccount& accountRef : steamAccounts_) {
    const QString accountId = accountRef.id;
    const QString apiKey = accountRef.apiKey;
    const QString steamId = accountRef.steamId;
    QUrl url(QStringLiteral("https://api.steampowered.com/IPlayerService/GetOwnedGames/v1/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("key"), apiKey);  // never logged
    query.addQueryItem(QStringLiteral("steamid"), steamId);
    query.addQueryItem(QStringLiteral("include_appinfo"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("include_played_free_games"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("include_extended_appinfo"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("skip_unvetted_apps"), QStringLiteral("0"));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
    QNetworkReply* reply = network_->get(request);
    activeReplies_.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, accountId, results, pending, finishAll] {
      activeReplies_.removeAll(reply);
      const QByteArray body = reply->readAll();
      const QNetworkReply::NetworkError error = reply->error();
      const QString errorText = reply->errorString();
      reply->deleteLater();
      if (generation != steamGen_) return;
      SteamResult result;
      if (error != QNetworkReply::NoError) {
        result.error = tr("Could not reach Steam: %1").arg(errorText);
      } else {
        const QJsonObject root = QJsonDocument::fromJson(body).object();
        const QJsonObject response = root.value(QStringLiteral("response")).toObject();
        if (!response.contains(QStringLiteral("games"))) {
          result.error = tr("Steam did not return any games. Check the API key and Steam ID.");
        } else {
          result.ok = true;
          for (const QJsonValue& value : response.value(QStringLiteral("games")).toArray()) {
            const QJsonObject o = value.toObject();
            const QString appId = QString::number(o.value(QStringLiteral("appid")).toVariant().toLongLong());
            if (appId.isEmpty() || appId == QLatin1String("0")) continue;
            QString name = o.value(QStringLiteral("name")).toString().trimmed();
            if (name.isEmpty()) continue;
            Game g;
            g.store = QStringLiteral("steam");
            g.storeId = appId;
            g.key = keyFor(g.store, appId);
            g.name = name;
            g.owned = true;
            g.coverUrl = steamCoverUrl(appId);
            updateTarget(g);
            result.games.append(g);
          }
        }
      }
      results->insert(accountId, result);
      if (--*pending == 0) (*finishAll)();
    });
  }
}

void GameStoresBridge::connectEpic(const QString& pasted) {
  const QString text = pasted.trimmed();
  if (text.isEmpty()) { epicError_ = tr("Paste the sign-in result (the authorization code or the copied JSON)."); bump(); return; }
  QString code;
  QRegularExpressionMatch match =
      QRegularExpression(QStringLiteral(R"((?i)(?:"authorizationCode"\s*:\s*"|[?&]code=)([0-9a-f]{32}))")).match(text);
  if (match.hasMatch()) code = match.captured(1);
  if (code.isEmpty() && QRegularExpression(QStringLiteral("^[0-9a-fA-F]{32}$")).match(text).hasMatch()) code = text;
  if (code.isEmpty()) {
    epicError_ = tr("That does not look like an Epic authorization code. Copy the code (32 hex characters) from the page.");
    bump();
    return;
  }
  epicError_.clear();
  epicBusy_ = true;
  const int generation = ++epicGen_;
  bump();
  QNetworkRequest request{QUrl(QString::fromLatin1(kEpicTokenUrl))};
  request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
  request.setRawHeader("Authorization", "Basic " + QByteArray(QByteArray(kEpicClientId) + ":" + kEpicClientSecret).toBase64());
  request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
  const QByteArray body = QByteArray("grant_type=authorization_code&token_type=eg1&code=") + QUrl::toPercentEncoding(code);
  QNetworkReply* reply = network_->post(request, body);
  activeReplies_.append(reply);
  connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
    activeReplies_.removeAll(reply);
    const QByteArray raw = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorText = reply->errorString();
    reply->deleteLater();
    if (generation != epicGen_) return;
    if (error != QNetworkReply::NoError) {
      epicBusy_ = false;
      epicError_ = tr("Epic sign-in failed: %1").arg(errorText);
      bump();
      return;
    }
    const QJsonObject o = QJsonDocument::fromJson(raw).object();
    const QString refresh = o.value(QStringLiteral("refresh_token")).toString();
    if (refresh.isEmpty()) {
      epicBusy_ = false;
      epicError_ = tr("Epic did not accept that code. Sign in again and copy a fresh code.");
      bump();
      return;
    }
    EpicAccount account;
    account.accountId = o.value(QStringLiteral("account_id")).toString();
    account.id = account.accountId.isEmpty() ? QStringLiteral("epic-%1").arg(epicAccounts_.size() + 1) : account.accountId;
    account.displayName = o.value(QStringLiteral("displayName")).toString();
    account.refreshToken = refresh;
    account.accessToken = o.value(QStringLiteral("access_token")).toString();
    const int existing = epicAccountIndex(account.id);
    if (existing >= 0) {
      EpicAccount& old = epicAccounts_[existing];
      old.refreshToken = account.refreshToken;
      if (!account.accessToken.isEmpty()) old.accessToken = account.accessToken;
      if (!account.displayName.isEmpty()) old.displayName = account.displayName;
      if (!account.accountId.isEmpty()) old.accountId = account.accountId;
      old.error.clear();
    } else {
      epicAccounts_.append(account);
    }
    save();
    epicBusy_ = false;
    bump();
    fetchEpicAll();
  });
}

void GameStoresBridge::disconnectEpic() {
  ++epicGen_;
  epicAccounts_.clear();
  epicError_.clear();
  epicBusy_ = false;
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("epic")) {
      it->owners.clear();
      it->owned = false;
      if (!it->installed) { it = games_.erase(it); continue; }
    }
    ++it;
  }
  save();
  emit gamesChanged();
  bump();
}

void GameStoresBridge::removeEpicAccount(const QString& id) {
  const int index = epicAccountIndex(id);
  if (index < 0) return;
  const QString token = epicToken(epicAccounts_[index].id);
  epicAccounts_.removeAt(index);
  epicError_.clear();
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("epic")) {
      it->owners.removeAll(token);
      it->owned = !it->owners.isEmpty();
      if (!it->owned && !it->installed) { it = games_.erase(it); continue; }
    }
    ++it;
  }
  save();
  emit gamesChanged();
  bump();
  if (epicLinked()) fetchEpicAll();
  else { ++epicGen_; epicBusy_ = false; bump(); }
}

void GameStoresBridge::openSteamKeyPage() const { QDesktopServices::openUrl(QUrl(QString::fromLatin1(kSteamKeyUrl))); }

void GameStoresBridge::openEpicLoginPage() const { QDesktopServices::openUrl(QUrl(QString::fromLatin1(kEpicLoginUrl))); }

void GameStoresBridge::fetchEpicAll() {
  const int generation = ++epicGen_;
  epicBusy_ = true;
  epicError_.clear();
  bump();
  if (epicAccounts_.isEmpty()) {
    epicBusy_ = false;
    bump();
    return;
  }
  struct EpicResult {
    bool ok = false;
    QString error;
    QVector<Game> games;
  };
  auto results = std::make_shared<QHash<QString, EpicResult>>();
  auto pending = std::make_shared<int>(epicAccounts_.size());
  auto finishAll = std::make_shared<std::function<void()>>();
  *finishAll = [this, generation, results] {
    if (generation != epicGen_) return;
    epicBusy_ = false;
    bool anyOk = false;
    for (EpicAccount& account : epicAccounts_) {
      const auto it = results->constFind(account.id);
      if (it == results->constEnd()) continue;
      if (it->ok) {
        account.error.clear();
        anyOk = true;
      } else if (!it->error.isEmpty()) {
        account.error = it->error;
      }
    }
    QHash<QString, QStringList> ownersByKey;
    for (const Game& old : games_) {
      if (old.store != QLatin1String("epic")) continue;
      for (const QString& token : old.owners) {
        if (!token.startsWith(QStringLiteral("epic:"))) continue;
        const QString accountId = token.mid(5);
        const int idx = epicAccountIndex(accountId);
        if (idx < 0) continue;
        const auto r = results->constFind(epicAccounts_[idx].id);
        if (r == results->constEnd() || !r->ok) ownersByKey[old.key].append(token);
      }
    }
    QHash<QString, Game> incomingByKey;
    for (const EpicAccount& account : epicAccounts_) {
      const auto r = results->constFind(account.id);
      if (r == results->constEnd() || !r->ok) continue;
      const QString token = epicToken(account.id);
      for (const Game& game : r->games) {
        QStringList& owners = ownersByKey[game.key];
        addOwner(owners, token);
        if (!incomingByKey.contains(game.key)) {
          incomingByKey.insert(game.key, game);
        } else {
          Game& dst = incomingByKey[game.key];
          if (dst.name.isEmpty()) dst.name = game.name;
          if (dst.namespaceId.isEmpty()) dst.namespaceId = game.namespaceId;
          if (dst.catalogItemId.isEmpty()) dst.catalogItemId = game.catalogItemId;
          if (dst.buildVersion.isEmpty()) dst.buildVersion = game.buildVersion;
          if (dst.assetId.isEmpty()) dst.assetId = game.assetId;
          if (dst.labelName.isEmpty()) dst.labelName = game.labelName;
          if (dst.coverUrl.isEmpty()) dst.coverUrl = game.coverUrl;
        }
      }
    }
    QHash<QString, Game> next;
    for (auto it = games_.constBegin(); it != games_.constEnd(); ++it) {
      const Game& old = it.value();
      if (old.store != QLatin1String("epic")) {
        next.insert(old.key, old);
        continue;
      }
      const QStringList owners = ownersByKey.value(old.key);
      const bool hasIncoming = incomingByKey.contains(old.key);
      if (hasIncoming) {
        Game game = incomingByKey.value(old.key);
        game.installed = old.installed;
        game.exePath = old.exePath;
        game.prefix = old.prefix;
        game.localCover = old.localCover;
        game.coverPath = old.coverPath;
        game.itemId = old.itemId;
        game.installPath = old.installPath;
        game.launchArgs = old.launchArgs;
        game.coverUrl = game.coverUrl.isEmpty() ? old.coverUrl : game.coverUrl;
        game.name = game.name.isEmpty() ? old.name : game.name;
        game.owners = owners;
        game.owned = !owners.isEmpty();
        updateTarget(game);
        next.insert(game.key, game);
      } else {
        Game game = old;
        game.owners = owners;
        game.owned = !owners.isEmpty();
        if (!game.owned && !game.installed) continue;
        updateTarget(game);
        next.insert(game.key, game);
      }
    }
    for (auto it = incomingByKey.constBegin(); it != incomingByKey.constEnd(); ++it) {
      if (next.contains(it.key())) continue;
      const QStringList owners = ownersByKey.value(it.key());
      if (owners.isEmpty()) continue;
      Game game = it.value();
      game.owners = owners;
      game.owned = true;
      updateTarget(game);
      next.insert(game.key, game);
    }
    games_ = next;
    if (anyOk) lastRefresh_ = QDateTime::currentDateTime().toString(Qt::ISODate);
    for (Game& game : games_) {
      if (game.store == QLatin1String("epic") && game.coverPath.isEmpty() && !game.coverUrl.isEmpty())
        requestCover(game);
    }
    save();
    emit gamesChanged();
    bump();
  };

  for (const EpicAccount& accountRef : epicAccounts_) {
    const QString accountId = accountRef.id;
    const QString refreshToken = accountRef.refreshToken;
    const QString storedAccountId = accountRef.accountId;
    auto complete = [this, generation, results, pending, finishAll](const QString& id, bool ok, const QString& error,
                                                                   QVector<Game> games) {
      if (generation != epicGen_) return;
      EpicResult r;
      r.ok = ok;
      r.error = error;
      r.games = std::move(games);
      results->insert(id, r);
      if (--*pending == 0) (*finishAll)();
    };
    // Refresh the short-lived access token first (the stored refresh token is enough, even offline until expiry).
    QNetworkRequest tokenRequest{QUrl(QString::fromLatin1(kEpicTokenUrl))};
    tokenRequest.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    tokenRequest.setRawHeader("Authorization", "Basic " + QByteArray(QByteArray(kEpicClientId) + ":" + kEpicClientSecret).toBase64());
    tokenRequest.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    tokenRequest.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
    const QByteArray tokenBody = QByteArray("grant_type=refresh_token&token_type=eg1&refresh_token=") +
                                 QUrl::toPercentEncoding(refreshToken);
    QNetworkReply* tokenReply = network_->post(tokenRequest, tokenBody);
    activeReplies_.append(tokenReply);
    connect(tokenReply, &QNetworkReply::finished, this,
            [this, tokenReply, generation, accountId, storedAccountId, complete]() mutable {
              activeReplies_.removeAll(tokenReply);
              const QByteArray raw = tokenReply->readAll();
              const QNetworkReply::NetworkError error = tokenReply->error();
              const QString errorText = tokenReply->errorString();
              tokenReply->deleteLater();
              if (generation != epicGen_) return;
              if (error != QNetworkReply::NoError) {
                complete(accountId, false, tr("Epic session expired or Epic could not be reached: %1").arg(errorText), {});
                return;
              }
              const QJsonObject o = QJsonDocument::fromJson(raw).object();
              const QString accessToken = o.value(QStringLiteral("access_token")).toString();
              if (accessToken.isEmpty()) {
                complete(accountId, false, tr("Epic sign-in expired. Connect the Epic account again."), {});
                return;
              }
              const int idx = epicAccountIndex(accountId);
              QString effectiveAccountId = storedAccountId;
              if (o.contains(QStringLiteral("account_id"))) effectiveAccountId = o.value(QStringLiteral("account_id")).toString();
              if (idx >= 0) {
                EpicAccount& account = epicAccounts_[idx];
                account.accessToken = accessToken;
                const QString refresh = o.value(QStringLiteral("refresh_token")).toString();
                if (!refresh.isEmpty()) account.refreshToken = refresh;
                if (!effectiveAccountId.isEmpty()) account.accountId = effectiveAccountId;
                if (o.contains(QStringLiteral("displayName")) && !o.value(QStringLiteral("displayName")).toString().isEmpty())
                  account.displayName = o.value(QStringLiteral("displayName")).toString();
                save();
              }
              // Fetch the account's downloadable builds.
              QNetworkRequest assetsRequest{QUrl(QString::fromLatin1(kEpicAssetsUrl))};
              assetsRequest.setRawHeader("Authorization", "Bearer " + accessToken.toLatin1());
              assetsRequest.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
              assetsRequest.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
              QNetworkReply* assetsReply = network_->get(assetsRequest);
              activeReplies_.append(assetsReply);
              connect(assetsReply, &QNetworkReply::finished, this,
                      [this, assetsReply, generation, accountId, accessToken, complete]() mutable {
                        activeReplies_.removeAll(assetsReply);
                        const QByteArray assetsBody = assetsReply->readAll();
                        const QNetworkReply::NetworkError assetsError = assetsReply->error();
                        const QString assetsErrorText = assetsReply->errorString();
                        assetsReply->deleteLater();
                        if (generation != epicGen_) return;
                        if (assetsError != QNetworkReply::NoError) {
                          complete(accountId, false, tr("Could not reach Epic Games: %1").arg(assetsErrorText), {});
                          return;
                        }
                        QVector<Game> assets;
                        for (const QJsonValue& value : QJsonDocument::fromJson(assetsBody).array()) {
                          const QJsonObject o = value.toObject();
                          const QString appName = o.value(QStringLiteral("appName")).toString();
                          const QString namespaceId = o.value(QStringLiteral("namespace")).toString();
                          const QString catalogItemId = o.value(QStringLiteral("catalogItemId")).toString();
                          if (appName.isEmpty() || namespaceId == QLatin1String("ue")) continue;
                          const QString key = keyFor(QStringLiteral("epic"), appName);
                          if (std::any_of(assets.begin(), assets.end(), [&](const Game& g) { return g.key == key; })) continue;
                          Game g;
                          g.key = key;
                          g.store = QStringLiteral("epic");
                          g.storeId = appName;
                          g.namespaceId = namespaceId;
                          g.catalogItemId = catalogItemId;
                          g.buildVersion = o.value(QStringLiteral("buildVersion")).toString();
                          g.assetId = o.value(QStringLiteral("assetId")).toString();
                          g.labelName = o.value(QStringLiteral("labelName")).toString();
                          g.owned = true;
                          const Game* cached = games_.contains(key) ? &games_[key] : nullptr;
                          if (cached && cached->catalogItemId == catalogItemId && !cached->name.isEmpty() && cached->name != cached->storeId) {
                            g.name = cached->name;
                            g.coverUrl = cached->coverUrl;
                            g.coverPath = cached->coverPath;
                          }
                          assets.append(g);
                        }
                        QVector<int> needCatalog;
                        for (int i = 0; i < assets.size(); ++i) {
                          const Game& g = assets[i];
                          const Game* cached = games_.contains(g.key) ? &games_[g.key] : nullptr;
                          if (!(cached && cached->catalogItemId == g.catalogItemId && !cached->name.isEmpty() && cached->name != cached->storeId))
                            needCatalog.append(i);
                        }
                        struct CatalogState {
                          QVector<Game> results;
                          QVector<int> need;
                          QVector<int> tries;
                          int next = 0;
                          int active = 0;
                          bool done = false;
                          std::function<void()> startNext;
                        };
                        auto state = std::make_shared<CatalogState>();
                        state->results = assets;
                        state->need = needCatalog;
                        state->tries = QVector<int>(assets.size(), 0);
                        CatalogState* raw = state.get();
                        auto finishState = [this, generation, accountId, state, complete]() {
                          if (state->done || generation != epicGen_) return;
                          state->done = true;
                          for (Game& item : state->results)
                            if (item.name.isEmpty()) item.name = item.storeId;
                          complete(accountId, true, {}, state->results);
                        };
                        state->startNext = [this, generation, accountId, accessToken, raw, finishState] {
                          if (generation != epicGen_ || raw->done) return;
                          while (raw->active < 4 && raw->next < raw->need.size()) {
                            const int index = raw->need.at(raw->next++);
                            const Game asset = raw->results.at(index);
                            if (asset.catalogItemId.isEmpty()) continue;
                            ++raw->active;
                            QUrl url(QString::fromLatin1(kEpicCatalogBase) + asset.namespaceId + QStringLiteral("/bulk/items"));
                            QUrlQuery query;
                            query.addQueryItem(QStringLiteral("id"), asset.catalogItemId);
                            query.addQueryItem(QStringLiteral("includeDLCDetails"), QStringLiteral("true"));
                            query.addQueryItem(QStringLiteral("includeMainGameDetails"), QStringLiteral("true"));
                            query.addQueryItem(QStringLiteral("country"), QStringLiteral("US"));
                            query.addQueryItem(QStringLiteral("locale"), QStringLiteral("en-US"));
                            url.setQuery(query);
                            QNetworkRequest request(url);
                            request.setRawHeader("Authorization", "Bearer " + accessToken.toLatin1());
                            request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
                            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
                            QNetworkReply* reply = network_->get(request);
                            activeReplies_.append(reply);
                            connect(reply, &QNetworkReply::finished, this,
                                    [this, reply, generation, raw, finishState, index]() mutable {
                                      activeReplies_.removeAll(reply);
                                      const QByteArray body = reply->readAll();
                                      const QNetworkReply::NetworkError error = reply->error();
                                      reply->deleteLater();
                                      if (generation != epicGen_) return;
                                      --raw->active;
                                      if (error != QNetworkReply::NoError && raw->tries[index] < 2) {
                                        ++raw->tries[index];
                                        raw->need.append(index);
                                        raw->startNext();
                                        return;
                                      }
                                      Game& g = raw->results[index];
                                      if (error == QNetworkReply::NoError) {
                                        const QJsonObject root = QJsonDocument::fromJson(body).object();
                                        const QJsonObject item = root.value(g.catalogItemId).toObject();
                                        if (item.isEmpty()) {
                                          const auto first = root.begin();
                                          if (first != root.end() && first.value().isObject()) {
                                            const QJsonObject candidate = first.value().toObject();
                                            const QString title = candidate.value(QStringLiteral("title")).toString();
                                            if (!title.isEmpty()) {
                                              g.name = title;
                                              g.coverUrl = epicArt(candidate);
                                            }
                                          }
                                        } else {
                                          const QString title = item.value(QStringLiteral("title")).toString();
                                          if (!title.isEmpty()) g.name = title;
                                          const QString art = epicArt(item);
                                          if (!art.isEmpty()) g.coverUrl = art;
                                        }
                                      }
                                      if (g.name.isEmpty()) g.name = g.storeId;
                                      if (raw->next < raw->need.size() || raw->active > 0) {
                                        raw->startNext();
                                      } else {
                                        finishState();
                                      }
                                    });
                          }
                          if ((raw->need.empty() || (raw->active == 0 && raw->next >= raw->need.size())) && !raw->done)
                            finishState();
                        };
                        state->startNext();
                      });
            });
  }
}

void GameStoresBridge::downloadCover(const QString& key, const QString& url) {
  if (!games_.contains(key) || url.isEmpty() || coverInFlightKeys_.contains(key)) return;
  ++coversInFlight_;
  coverInFlightKeys_.insert(key);
  QNetworkRequest request{QUrl(url)};
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
  request.setTransferTimeout(30000);
  QNetworkReply* reply = network_->get(request);
  activeReplies_.append(reply);
  connect(reply, &QNetworkReply::finished, this, [this, reply, key, url] {
    activeReplies_.removeAll(reply);
    const QByteArray bytes = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    reply->deleteLater();
    --coversInFlight_;
    coverInFlightKeys_.remove(key);
    if (error == QNetworkReply::NoError && !bytes.isEmpty() && games_.contains(key)) {
      Game& game = games_[key];
      const QString ext = QUrl(url).path().endsWith(QLatin1String(".png"), Qt::CaseInsensitive) ? QStringLiteral(".png")
                                                                                               : QStringLiteral(".jpg");
      QString folder;
      try {
        folder = QString::fromStdString(rancha::dataPaths().storeCovers().string());
      } catch (const std::exception&) {
      }
      if (!folder.isEmpty() && QDir().mkpath(folder)) {
        const QString safe = QString(key).replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
        const QString file = folder + QLatin1Char('/') + safe + ext;
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) {
          game.coverPath = file;
          game.coverUrl = url;
          save();
          emit coversChanged();
        }
      }
    }
    finishCovers();
  });
}

void GameStoresBridge::requestCover(Game& game) {
  const bool haveCover = !game.coverPath.isEmpty() && QFileInfo::exists(game.coverPath);
  if (!haveCover && !game.coverUrl.isEmpty()) downloadCover(game.key, game.coverUrl);
}

void GameStoresBridge::retryMissingCovers() {
  bool cleared = false;
  for (auto it = games_.begin(); it != games_.end(); ++it) {
    Game& game = it.value();
    if (!game.coverPath.isEmpty() && !QFileInfo::exists(game.coverPath)) {
      game.coverPath.clear();
      cleared = true;
    }
    if (!game.coverPath.isEmpty() || game.coverUrl.isEmpty()) continue;
    if (!game.installed && game.localCover.isEmpty() && game.owners.isEmpty()) continue;
    if (coverInFlightKeys_.contains(game.key)) continue;
    downloadCover(game.key, game.coverUrl);
  }
  if (cleared) save();
}

void GameStoresBridge::finishCovers() {}

QString GameStoresBridge::startEpicInstall(const QString& target, const Game& game) {
  if (installBusy_) {
    setStatus(tr("Another Epic install is already running."));
    return tr("Another Epic install is already running.");
  }
  const EpicAccount* chosen = nullptr;
  for (const EpicAccount& account : epicAccounts_) {
    if (hasOwner(game, QStringLiteral("epic"), account.id) && !account.refreshToken.isEmpty()) {
      chosen = &account;
      break;
    }
  }
  if (!chosen && game.owners.isEmpty()) {
    for (const EpicAccount& account : epicAccounts_) {
      if (!account.refreshToken.isEmpty()) {
        chosen = &account;
        break;
      }
    }
  }
  if (!chosen) {
    const QString message = tr("Connect an Epic account that owns “%1” before installing it.").arg(game.name);
    setStatus(message);
    return message;
  }
  EpicInstaller::Request request;
  request.appName = game.storeId;
  request.namespaceId = game.namespaceId;
  request.catalogItemId = game.catalogItemId;
  request.buildVersion = game.buildVersion;
  request.assetId = game.assetId;
  request.labelName = game.labelName;
  request.accountId = chosen->accountId.isEmpty() ? chosen->id : chosen->accountId;
  request.accessToken = chosen->accessToken;
  request.refreshToken = chosen->refreshToken;
  request.installBase = installFolder();
  request.title = game.name;
  installKey_ = game.key;
  installAccountKey_ = chosen->id;
  installTarget_ = target;
  installName_ = game.name;
  installStage_ = tr("Starting…");
  installProgress_ = 0;
  installError_.clear();
  installBusy_ = true;
  installer_ = new EpicInstaller(this);
  connect(installer_, &EpicInstaller::progress, this, &GameStoresBridge::onInstallProgress);
  connect(installer_, &EpicInstaller::sessionRefreshed, this, &GameStoresBridge::onSessionRefreshed);
  connect(installer_, &EpicInstaller::finished, this, &GameStoresBridge::onInstallFinished);
  emit installChanged();
  bump();
  installer_->start(request);
  return {};
}

void GameStoresBridge::onInstallProgress(int percent, const QString& stage) {
  if (!installBusy_) return;
  installProgress_ = std::clamp(percent, 0, 100);
  installStage_ = stage;
  emit installChanged();
}

void GameStoresBridge::onSessionRefreshed(const QString& accountId, const QString& accessToken, const QString& refreshToken) {
  int index = epicAccountIndex(accountId);
  if (index < 0 && !installAccountKey_.isEmpty()) {
    // The refreshed response may use the real account id while the stored slot was a local fallback.
    const int byInstall = epicAccountIndex(installAccountKey_);
    if (byInstall >= 0) index = byInstall;
  }
  if (index < 0 && epicAccounts_.size() == 1) index = 0;
  if (index < 0) return;
  EpicAccount& account = epicAccounts_[index];
  if (account.accountId.isEmpty() && !accountId.isEmpty()) account.accountId = accountId;
  if (!accessToken.isEmpty()) account.accessToken = accessToken;
  if (!refreshToken.isEmpty()) account.refreshToken = refreshToken;
  save();
}

void GameStoresBridge::onInstallFinished(bool ok, const QString& error, const QString& installPath, const QString& exePath,
                                         const QString& launchArgs, const QString& buildVersion) {
  installBusy_ = false;
  if (installer_) {
    installer_->deleteLater();
    installer_ = nullptr;
  }
  if (ok) {
    // A game installed from an epic:// link that was only in the library (not in the cached owned list yet)
    // still gets a store entry, so the library item switches to the installed executable after this.
    if (!installKey_.isEmpty() && !games_.contains(installKey_)) {
      Game created;
      created.key = installKey_;
      created.store = QStringLiteral("epic");
      const int colon = installKey_.indexOf(QLatin1Char(':'));
      created.storeId = colon >= 0 ? installKey_.mid(colon + 1) : installKey_;
      created.name = installName_.isEmpty() ? created.storeId : installName_;
      games_.insert(created.key, created);
    }
    Game* game = games_.contains(installKey_) ? &games_[installKey_] : nullptr;
    if (game) {
      game->installed = true;
      game->installPath = normalizeFile(installPath);
      game->exePath = normalizeFile(exePath);
      if (!launchArgs.isEmpty()) game->launchArgs = launchArgs;
      if (!buildVersion.isEmpty()) game->buildVersion = buildVersion;
      updateTarget(*game);
      setStatus(tr("Installed “%1”.").arg(game->name));
      requestCover(*game);
      save();
      emit gamesChanged();
    }
    installProgress_ = 100;
    installStage_ = tr("Installed");
    installError_.clear();
  } else {
    installProgress_ = 0;
    installStage_.clear();
    installError_ = error;
    if (!error.isEmpty()) setStatus(error);
  }
  emit installChanged();
  bump();
}

QString GameStoresBridge::installGame(const QString& target) {
  const Game* game = findByTarget(target);
  if (!game) {
    // A library entry that points straight at a Steam or Epic link (older imported games, or a game that was
    // not in the cached owned list) can still be installed through the store.
    const QString steamId = steamLinkAppId(target);
    if (!steamId.isEmpty()) {
      const QUrl link(QStringLiteral("steam://install/%1").arg(steamId));
      if (!QDesktopServices::openUrl(link)) return tr("Could not open Steam to install this game.");
      setStatus(tr("Asked Steam to install app %1. Refresh after it finishes.").arg(steamId));
      return {};
    }
    const QString epicApp = epicLinkAppName(target);
    if (!epicApp.isEmpty()) {
      if (installBusy_) return tr("Another Epic install is already running.");
      Game fallback;
      fallback.key = keyFor(QStringLiteral("epic"), epicApp);
      fallback.store = QStringLiteral("epic");
      fallback.storeId = epicApp;
      fallback.name = epicApp;
      fallback.target = target;
      return startEpicInstall(target, fallback);
    }
    return tr("This game is not from a connected store.");
  }
  if (game->installed) return {};
  if (game->store == QLatin1String("steam")) {
    const QUrl link(QStringLiteral("steam://install/%1").arg(game->storeId));
    if (!QDesktopServices::openUrl(link)) return tr("Could not open Steam to install “%1”.").arg(game->name);
    setStatus(tr("Asked Steam to install “%1”. Refresh after it finishes.").arg(game->name));
    return {};
  }
  if (game->store == QLatin1String("epic")) {
    if (installBusy_) return tr("Another Epic install is already running.");
    const Game copy = *game;
    return startEpicInstall(target, copy);
  }
  return tr("No installer is known for this game.");
}

QString GameStoresBridge::cancelInstall() {
  if (installer_ && installBusy_) {
    installer_->cancel();
    installStage_ = tr("Cancelling…");
    emit installChanged();
  }
  return {};
}

bool GameStoresBridge::isStoreGame(const QString& target) const {
  return findByTarget(target) != nullptr || !steamLinkAppId(target).isEmpty() || !epicLinkAppName(target).isEmpty();
}

bool GameStoresBridge::isNotInstalled(const QString& target) const {
  if (const Game* game = findByTarget(target)) return !game->installed;
  const QString steamId = steamLinkAppId(target);
  if (!steamId.isEmpty()) return !installedSteamIds_.contains(steamId);
  if (!epicLinkAppName(target).isEmpty()) return true;
  return false;
}

bool GameStoresBridge::isInstalled(const QString& target) const {
  if (const Game* game = findByTarget(target)) return game->installed;
  const QString steamId = steamLinkAppId(target);
  return !steamId.isEmpty() && installedSteamIds_.contains(steamId);
}

bool GameStoresBridge::isInstalling(const QString& target) const {
  return installBusy_ && !installTarget_.isEmpty() && installTarget_ == target;
}

QString GameStoresBridge::coverForTarget(const QString& target) const {
  const Game* game = findByTarget(target);
  if (!game) return {};
  if (!game->coverPath.isEmpty() && QFileInfo::exists(game->coverPath))
    return QUrl::fromLocalFile(game->coverPath).toString();
  if (!game->localCover.isEmpty() && QFileInfo::exists(game->localCover))
    return QUrl::fromLocalFile(game->localCover).toString();
  return {};
}

QString GameStoresBridge::storeName(const QString& target) const {
  if (const Game* game = findByTarget(target))
    return game->store == QLatin1String("steam") ? QStringLiteral("Steam") : QStringLiteral("Epic Games");
  if (!steamLinkAppId(target).isEmpty()) return QStringLiteral("Steam");
  if (!epicLinkAppName(target).isEmpty()) return QStringLiteral("Epic Games");
  return {};
}

const GameStoresBridge::Game* GameStoresBridge::findByTarget(const QString& target) const {
  if (target.isEmpty()) return nullptr;
  const QString key = QDir::cleanPath(target);
  for (auto it = games_.constBegin(); it != games_.constEnd(); ++it) {
    if (it->target == target) return &it.value();
    if (it->installed && !it->exePath.isEmpty() && normalizeFile(it->exePath) == key) return &it.value();
  }
  return nullptr;
}

GameStoresBridge::Game* GameStoresBridge::findByTarget(const QString& target) {
  const Game* found = static_cast<const GameStoresBridge*>(this)->findByTarget(target);
  return found ? &games_[found->key] : nullptr;
}

QVariantList GameStoresBridge::gamesForLibrary() const {
  QVector<const Game*> list;
  for (auto it = games_.constBegin(); it != games_.constEnd(); ++it) {
    if (it->name.isEmpty()) continue;
    list.append(&it.value());
  }
  std::sort(list.begin(), list.end(), [](const Game* a, const Game* b) {
    const int c = QString::compare(a->name, b->name, Qt::CaseInsensitive);
    return c != 0 ? c < 0 : a->key < b->key;
  });
  QVariantList out;
  for (const Game* game : list) {
    QString cover;
    if (!game->coverPath.isEmpty() && QFileInfo::exists(game->coverPath))
      cover = QUrl::fromLocalFile(game->coverPath).toString();
    else if (!game->localCover.isEmpty() && QFileInfo::exists(game->localCover))
      cover = QUrl::fromLocalFile(game->localCover).toString();
    out.append(QVariantMap{{QStringLiteral("key"), game->key},
                           {QStringLiteral("name"), game->name},
                           {QStringLiteral("target"), game->target},
                           {QStringLiteral("prefix"), game->prefix},
                           {QStringLiteral("installed"), game->installed},
                           {QStringLiteral("store"), game->store},
                           {QStringLiteral("storeId"), game->storeId},
                           {QStringLiteral("itemId"), game->itemId},
                           {QStringLiteral("launchArgs"), game->launchArgs},
                           {QStringLiteral("cover"), cover}});
  }
  return out;
}

void GameStoresBridge::setItemIds(const QVariantMap& itemIds) {
  bool changed = false;
  for (auto it = itemIds.begin(); it != itemIds.end(); ++it) {
    if (!games_.contains(it.key())) continue;
    Game& game = games_[it.key()];
    if (game.itemId == it.value().toString()) continue;
    game.itemId = it.value().toString();
    changed = true;
  }
  if (changed) save();
}
