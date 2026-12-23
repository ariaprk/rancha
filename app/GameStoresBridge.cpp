#include "GameStoresBridge.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

#include "rancha/data_paths.h"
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

QString normalizeFile(QString path) {
  return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

}  // namespace

GameStoresBridge::GameStoresBridge(QObject* parent) : QObject(parent) {
  network_ = new QNetworkAccessManager(this);
  load();
  detectSteamId();
}

GameStoresBridge::~GameStoresBridge() {
  for (QNetworkReply* reply : activeReplies_) {
    if (reply) reply->abort();
  }
}

QString GameStoresBridge::keyFor(const QString& store, const QString& storeId) {
  return store + QLatin1Char(':') + storeId;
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
  steamApiKey_.clear();
  steamId_.clear();
  epicRefreshToken_.clear();
  epicAccessToken_.clear();
  epicAccountId_.clear();
  epicAccountName_.clear();
  lastRefresh_.clear();
  try {
    const auto path = rancha::dataPaths().gameStores();
    QFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject s = root.value(QStringLiteral("steam")).toObject();
    steamApiKey_ = s.value(QStringLiteral("apiKey")).toString();
    steamId_ = s.value(QStringLiteral("steamId")).toString();
    const QJsonObject e = root.value(QStringLiteral("epic")).toObject();
    epicRefreshToken_ = e.value(QStringLiteral("refreshToken")).toString();
    epicAccessToken_ = e.value(QStringLiteral("accessToken")).toString();
    epicAccountId_ = e.value(QStringLiteral("accountId")).toString();
    epicAccountName_ = e.value(QStringLiteral("displayName")).toString();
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
      game.owned = o.value(QStringLiteral("owned")).toBool();
      game.installed = o.value(QStringLiteral("installed")).toBool();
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
    QJsonObject s;
    s[QStringLiteral("apiKey")] = steamApiKey_;
    s[QStringLiteral("steamId")] = steamId_;
    root[QStringLiteral("steam")] = s;
    QJsonObject e;
    e[QStringLiteral("refreshToken")] = epicRefreshToken_;
    e[QStringLiteral("accessToken")] = epicAccessToken_;
    e[QStringLiteral("accountId")] = epicAccountId_;
    e[QStringLiteral("displayName")] = epicAccountName_;
    root[QStringLiteral("epic")] = e;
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
    if (!game.owned && !game.installed && game.store == QLatin1String("steam")) {
      it = games_.erase(it);
    } else {
      ++it;
    }
  }
}

void GameStoresBridge::scanLocalSteam(const QString& home) {
  QSet<QString> installedIds;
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
      QString prefix = info.value(QStringLiteral("wine_prefix")).toString();
      if (prefix.isEmpty()) prefix = info.value(QStringLiteral("prefix")).toString();
      if (!prefix.isEmpty()) game.prefix = prefix;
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
  if (steamLinked()) fetchSteam();
  else { steamBusy_ = false; }
  if (epicLinked()) fetchEpicAssets();
  else { epicBusy_ = false; }
  bump();
}

void GameStoresBridge::connectSteam(const QString& apiKey, const QString& steamId) {
  const QString key = apiKey.trimmed();
  const QString id = steamId.trimmed();
  if (key.isEmpty()) { steamError_ = tr("Paste your Steam Web API key first."); bump(); return; }
  if (id.isEmpty() || id.toULongLong() == 0) { steamError_ = tr("Enter your 64-bit Steam ID."); bump(); return; }
  steamApiKey_ = key;
  steamId_ = id;
  steamError_.clear();
  save();
  bump();
  fetchSteam();
}

void GameStoresBridge::disconnectSteam() {
  ++steamGen_;
  steamApiKey_.clear();
  steamId_.clear();
  steamError_.clear();
  steamBusy_ = false;
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("steam") && !it->installed) it = games_.erase(it);
    else ++it;
  }
  save();
  emit gamesChanged();
  bump();
}

void GameStoresBridge::fetchSteam() {
  if (!steamLinked()) return;
  ++steamGen_;
  const int generation = steamGen_;
  steamBusy_ = true;
  steamError_.clear();
  bump();
  QUrl url(QStringLiteral("https://api.steampowered.com/IPlayerService/GetOwnedGames/v1/"));
  QUrlQuery query;
  query.addQueryItem(QStringLiteral("key"), steamApiKey_);  // never logged
  query.addQueryItem(QStringLiteral("steamid"), steamId_);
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
  connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
    activeReplies_.removeAll(reply);
    const QByteArray body = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorText = reply->errorString();
    reply->deleteLater();
    if (generation != steamGen_) return;
    if (error != QNetworkReply::NoError) {
      finishSteam({}, tr("Could not reach Steam: %1").arg(errorText));
      return;
    }
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    const QJsonObject response = root.value(QStringLiteral("response")).toObject();
    if (!response.contains(QStringLiteral("games"))) {
      finishSteam({}, tr("Steam did not return any games. Check the API key and Steam ID."));
      return;
    }
    QVector<Game> owned;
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
      owned.append(g);
    }
    finishSteam(owned, {});
  });
}

void GameStoresBridge::finishSteam(const QVector<Game>& owned, const QString& error) {
  steamBusy_ = false;
  if (!error.isEmpty()) steamError_ = error;
  if (error.isEmpty()) {
    QSet<QString> seen;
    for (const Game& incoming : owned) {
      seen.insert(incoming.key);
      Game& game = games_[incoming.key];
      const bool wasInstalled = game.installed;
      const QString localCover = game.localCover;
      const QString coverPath = game.coverPath;
      const QString itemId = game.itemId;
      game = incoming;
      game.installed = wasInstalled;
      game.localCover = localCover;
      game.coverPath = coverPath;
      game.itemId = itemId;
      updateTarget(game);
    }
    for (auto it = games_.begin(); it != games_.end();) {
      if (it->store == QLatin1String("steam") && !seen.contains(it->key)) {
        if (!it->installed) { it = games_.erase(it); continue; }
        it->owned = false;
      }
      ++it;
    }
    lastRefresh_ = QDateTime::currentDateTime().toString(Qt::ISODate);
  }
  for (Game& game : games_) {
    if (game.store == QLatin1String("steam") && game.coverPath.isEmpty() && !game.coverUrl.isEmpty())
      requestCover(game);
  }
  save();
  emit gamesChanged();
  bump();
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
    const QString token = o.value(QStringLiteral("refresh_token")).toString();
    if (token.isEmpty()) {
      epicBusy_ = false;
      epicError_ = tr("Epic did not accept that code. Sign in again and copy a fresh code.");
      bump();
      return;
    }
    epicRefreshToken_ = token;
    epicAccessToken_ = o.value(QStringLiteral("access_token")).toString();
    epicAccountId_ = o.value(QStringLiteral("account_id")).toString();
    epicAccountName_ = o.value(QStringLiteral("displayName")).toString();
    save();
    epicBusy_ = false;
    bump();
    fetchEpicAssets();
  });
}

void GameStoresBridge::disconnectEpic() {
  ++epicGen_;
  epicRefreshToken_.clear();
  epicAccessToken_.clear();
  epicAccountId_.clear();
  epicAccountName_.clear();
  epicError_.clear();
  epicBusy_ = false;
  for (auto it = games_.begin(); it != games_.end();) {
    if (it->store == QLatin1String("epic") && !it->installed) it = games_.erase(it);
    else ++it;
  }
  save();
  emit gamesChanged();
  bump();
}

void GameStoresBridge::openSteamKeyPage() const {
  QDesktopServices::openUrl(QUrl(QString::fromLatin1(kSteamKeyUrl)));
}

void GameStoresBridge::openEpicLoginPage() const {
  QDesktopServices::openUrl(QUrl(QString::fromLatin1(kEpicLoginUrl)));
}

void GameStoresBridge::fetchEpicAssets() {
  const int generation = ++epicGen_;
  epicBusy_ = true;
  epicError_.clear();
  bump();
  auto requestWithToken = [this, generation](const QUrl& url, const QString& token, auto onBody, auto onError) {
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", "Bearer " + token.toLatin1());
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
    QNetworkReply* reply = network_->get(request);
    activeReplies_.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, onBody, onError]() mutable {
      activeReplies_.removeAll(reply);
      const QByteArray body = reply->readAll();
      const QNetworkReply::NetworkError error = reply->error();
      const QString errorText = reply->errorString();
      reply->deleteLater();
      if (generation != epicGen_) return;
      if (error != QNetworkReply::NoError) { onError(errorText); return; }
      onBody(body);
    });
  };
  auto fetchAssets = [this, generation, requestWithToken](const QString& token) {
    requestWithToken(
        QUrl(QString::fromLatin1(kEpicAssetsUrl)), token,
        [this, generation, token](const QByteArray& body) {
          QVector<Game> assets;
          for (const QJsonValue& value : QJsonDocument::fromJson(body).array()) {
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
            g.owned = true;
            assets.append(g);
          }
          if (generation != epicGen_) return;
          fetchEpicCatalogs(assets, token);
        },
        [this, generation](const QString& errorText) {
          if (generation != epicGen_) return;
          epicBusy_ = false;
          epicError_ = tr("Could not reach Epic Games: %1").arg(errorText);
          bump();
        });
  };
  // Refresh the access token first (it is short lived); a stored refresh token is enough.
  QNetworkRequest request{QUrl(QString::fromLatin1(kEpicTokenUrl))};
  request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
  request.setRawHeader("Authorization", "Basic " + QByteArray(QByteArray(kEpicClientId) + ":" + kEpicClientSecret).toBase64());
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
  const QByteArray body = QByteArray("grant_type=refresh_token&token_type=eg1&refresh_token=") +
                          QUrl::toPercentEncoding(epicRefreshToken_);
  QNetworkReply* reply = network_->post(request, body);
  activeReplies_.append(reply);
  connect(reply, &QNetworkReply::finished, this, [this, reply, generation, fetchAssets] {
    activeReplies_.removeAll(reply);
    const QByteArray raw = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorText = reply->errorString();
    reply->deleteLater();
    if (generation != epicGen_) return;
    if (error != QNetworkReply::NoError) {
      epicBusy_ = false;
      epicError_ = tr("Epic session expired or Epic could not be reached: %1").arg(errorText);
      bump();
      return;
    }
    const QJsonObject o = QJsonDocument::fromJson(raw).object();
    const QString token = o.value(QStringLiteral("access_token")).toString();
    if (token.isEmpty()) {
      epicBusy_ = false;
      epicError_ = tr("Epic sign-in expired. Connect Epic Games again.");
      bump();
      return;
    }
    epicAccessToken_ = token;
    const QString refresh = o.value(QStringLiteral("refresh_token")).toString();
    if (!refresh.isEmpty()) epicRefreshToken_ = refresh;
    if (o.contains(QStringLiteral("account_id"))) epicAccountId_ = o.value(QStringLiteral("account_id")).toString();
    if (o.contains(QStringLiteral("displayName"))) epicAccountName_ = o.value(QStringLiteral("displayName")).toString();
    save();
    fetchAssets(token);
  });
}

void GameStoresBridge::fetchEpicCatalogs(const QVector<Game>& assets, const QString& token) {
  const int generation = epicGen_;
  if (assets.isEmpty()) {
    epicBusy_ = false;
    epicError_.clear();
    lastRefresh_ = QDateTime::currentDateTime().toString(Qt::ISODate);
    save();
    emit gamesChanged();
    bump();
    return;
  }
  struct State {
    QVector<Game> results;
    QHash<QString, Game> byKey;
    int next = 0;
    int active = 0;
  };
  auto state = std::make_shared<State>();
  for (const Game& asset : assets) {
    const Game* cached = games_.contains(asset.key) ? &games_[asset.key] : nullptr;
    if (cached && cached->catalogItemId == asset.catalogItemId && !cached->name.isEmpty()) {
      Game g = asset;
      g.name = cached->name;
      g.coverUrl = cached->coverUrl;
      g.coverPath = cached->coverPath;
      g.itemId = cached->itemId;
      g.exePath = cached->exePath;
      g.prefix = cached->prefix;
      g.installed = cached->installed;
      state->results.append(g);
      state->byKey.insert(g.key, g);
    } else {
      state->results.append(asset);  // placeholder until its catalog entry arrives
      state->byKey.insert(asset.key, asset);
    }
  }
  struct Pending {
    QString key;
  };
  QVector<QString> needCatalog;
  for (const Game& asset : assets) {
    const Game* cached = games_.contains(asset.key) ? &games_[asset.key] : nullptr;
    if (!(cached && cached->catalogItemId == asset.catalogItemId && !cached->name.isEmpty())) needCatalog.append(asset.key);
  }
  auto startNext = std::make_shared<std::function<void()>>();
  *startNext = [this, generation, token, state, needCatalog, startNext] {
    if (generation != epicGen_) return;
    while (state->active < 4 && state->next < needCatalog.size()) {
      const QString key = needCatalog.at(state->next++);
      const Game asset = [&] {
        for (const Game& g : state->results)
          if (g.key == key) return g;
        return Game{};
      }();
      ++state->active;
      QUrl url(QString::fromLatin1(kEpicCatalogBase) + asset.namespaceId + QStringLiteral("/bulk/items"));
      QUrlQuery query;
      query.addQueryItem(QStringLiteral("id"), asset.catalogItemId);
      query.addQueryItem(QStringLiteral("includeDLCDetails"), QStringLiteral("true"));
      query.addQueryItem(QStringLiteral("includeMainGameDetails"), QStringLiteral("true"));
      query.addQueryItem(QStringLiteral("country"), QStringLiteral("US"));
      query.addQueryItem(QStringLiteral("locale"), QStringLiteral("en-US"));
      url.setQuery(query);
      QNetworkRequest request(url);
      request.setRawHeader("Authorization", "Bearer " + token.toLatin1());
      request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
      QNetworkReply* reply = network_->get(request);
      activeReplies_.append(reply);
      connect(reply, &QNetworkReply::finished, this, [this, reply, generation, state, key, startNext, needCatalog] {
        activeReplies_.removeAll(reply);
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        reply->deleteLater();
        if (generation != epicGen_) { *startNext = nullptr; return; }
        --state->active;
        for (Game& g : state->results) {
          if (g.key != key) continue;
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
          state->byKey.insert(g.key, g);
          break;
        }
        if (state->next < needCatalog.size() || state->active > 0) {
          (*startNext)();
        } else {
          QVector<Game> finalList;
          for (Game& g : state->results) {
            if (state->byKey.contains(g.key)) g = state->byKey.value(g.key);
            if (g.name.isEmpty()) g.name = g.storeId;
            finalList.append(g);
          }
          state->results = finalList;
          *startNext = nullptr;
          // A new catalog list for this account: merge and save.
          QSet<QString> seen;
          for (const Game& incoming : finalList) {
            seen.insert(incoming.key);
            Game& game = games_[incoming.key];
            const bool installed = game.installed;
            const QString exe = game.exePath;
            const QString prefix = game.prefix;
            const QString localCover = game.localCover;
            const QString itemId = game.itemId;
            const QString coverPath = game.coverPath;
            game = incoming;
            game.installed = installed;
            if (!installed) {
              game.exePath.clear();
              game.owned = true;
            }
            if (exe.isEmpty()) game.exePath = exe;
            if (prefix.isEmpty()) game.prefix = prefix;
            game.localCover = localCover;
            game.itemId = itemId;
            if (game.coverPath.isEmpty() && !coverPath.isEmpty() && QFileInfo::exists(coverPath))
              game.coverPath = coverPath;
            if (game.coverUrl.isEmpty()) game.coverUrl = incoming.coverUrl;
            updateTarget(game);
          }
          for (auto it = games_.begin(); it != games_.end();) {
            if (it->store == QLatin1String("epic") && !seen.contains(it->key)) {
              if (!it->installed) { it = games_.erase(it); continue; }
              it->owned = false;
            }
            ++it;
          }
          epicBusy_ = false;
          epicError_.clear();
          lastRefresh_ = QDateTime::currentDateTime().toString(Qt::ISODate);
          for (Game& game : games_) {
            if (game.store == QLatin1String("epic") && game.coverPath.isEmpty() && !game.coverUrl.isEmpty())
              requestCover(game);
          }
          save();
          emit gamesChanged();
          bump();
        }
      });
    }
  };
  (*startNext)();
}

void GameStoresBridge::downloadCover(const QString& key, const QString& url) {
  if (!games_.contains(key) || url.isEmpty()) return;
  ++coversInFlight_;
  QNetworkRequest request{QUrl(url)};
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
  QNetworkReply* reply = network_->get(request);
  activeReplies_.append(reply);
  connect(reply, &QNetworkReply::finished, this, [this, reply, key, url] {
    activeReplies_.removeAll(reply);
    const QByteArray bytes = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    reply->deleteLater();
    --coversInFlight_;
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
  if (game.coverPath.isEmpty() && !game.coverUrl.isEmpty()) downloadCover(game.key, game.coverUrl);
}

void GameStoresBridge::finishCovers() {}

QString GameStoresBridge::installGame(const QString& target) {
  const Game* game = findByTarget(target);
  if (!game) return tr("This game is not from a connected store.");
  if (game->installed) return {};
  if (game->store == QLatin1String("steam")) {
    const QUrl link(QStringLiteral("steam://install/%1").arg(game->storeId));
    if (!QDesktopServices::openUrl(link))
      return tr("Could not open Steam to install “%1”.").arg(game->name);
    setStatus(tr("Asked Steam to install “%1”. Refresh after it finishes.").arg(game->name));
    return {};
  }
  if (game->store == QLatin1String("epic")) {
    const QString legendary = QStandardPaths::findExecutable(QStringLiteral("legendary"));
    if (!legendary.isEmpty()) {
      if (QProcess::startDetached(legendary, {QStringLiteral("-y"), QStringLiteral("install"), game->storeId})) {
        setStatus(tr("Installing “%1” with Legendary… Refresh when it finishes.").arg(game->name));
        return {};
      }
    }
    // No Legendary on this PC: ask the Epic Games Launcher (or a launcher registered for its links) to install it.
    const QString link = QStringLiteral("com.epicgames.launcher://apps/") + game->namespaceId +
                         QStringLiteral("%3A") + game->storeId + QStringLiteral("%3A") + game->storeId +
                         QStringLiteral("?action=install");
    if (!game->namespaceId.isEmpty() && QDesktopServices::openUrl(QUrl(link))) {
      setStatus(tr("Asked the Epic Games Launcher to install “%1”. Refresh after it finishes.").arg(game->name));
      return {};
    }
    return tr("Epic games install with Legendary or Heroic. Install it there, then press Refresh.");
  }
  return tr("No installer is known for this game.");
}

bool GameStoresBridge::isStoreGame(const QString& target) const { return findByTarget(target) != nullptr; }

bool GameStoresBridge::isNotInstalled(const QString& target) const {
  const Game* game = findByTarget(target);
  return game && !game->installed;
}

bool GameStoresBridge::isInstalled(const QString& target) const {
  const Game* game = findByTarget(target);
  return game && game->installed;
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
  const Game* game = findByTarget(target);
  if (!game) return {};
  return game->store == QLatin1String("steam") ? QStringLiteral("Steam") : QStringLiteral("Epic Games");
}

const GameStoresBridge::Game* GameStoresBridge::findByTarget(const QString& target) const {
  if (target.isEmpty()) return nullptr;
  const QString key = QDir::cleanPath(target);
  for (auto it = games_.begin(); it != games_.end(); ++it) {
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
  for (auto it = games_.begin(); it != games_.end(); ++it) {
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
