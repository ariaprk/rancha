#include "EpicInstaller.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <vector>

#include "rancha/data_paths.h"
#include "rancha/epic_manifest.h"
#include "rancha/file_kinds.h"
#include "rancha/sha1.h"
#include "rancha/wine.h"

namespace {

const char* kEpicClientId = "34a02cf8f4414e29b15921876da36f9a";
const char* kEpicClientSecret = "daafbccc737745039dffe53d94fc76cf";
const char* kEpicUserAgent = "UELauncher/11.0.1-14907503+++Portal+Release-Live Windows/10.0.19041.1.256.64bit";
const char* kEpicTokenUrl = "https://account-public-service-prod03.ol.epicgames.com/account/api/oauth/token";
const char* kEpicAssetsUrl =
    "https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/public/assets/Windows?label=Live";
const char* kEpicManifestInfoBase =
    "https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/public/assets/v2/platform/";
const char* kEpicTicketUrl = "https://launcher-public-service-prod.ak.epicgames.com/launcher/api/public/assets/v2/ticket";
const char* kEpicDownloadUrlsBase =
    "https://artifact-delivery-service-public-prod.ol.epicgames.com/artifact-delivery/api/public/v1/delivery/account/";

struct HttpResult {
  bool ok = false;
  bool cancelled = false;
  int status = 0;
  QByteArray body;
  QString error;
};

HttpResult httpRequest(QNetworkAccessManager& nam, const QByteArray& method, const QString& url,
                       const QList<QPair<QByteArray, QByteArray>>& headers, const QByteArray& body,
                       const std::atomic<bool>& cancel, int timeoutMs = 45000) {
  HttpResult result;
  if (cancel.load()) {
    result.cancelled = true;
    result.error = QStringLiteral("Install cancelled.");
    return result;
  }
  QNetworkRequest request{QUrl(url)};
  request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kEpicUserAgent));
  request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  for (const auto& header : headers) request.setRawHeader(header.first, header.second);
  QNetworkReply* reply = method == "POST" ? nam.post(request, body) : nam.get(request);
  QEventLoop loop;
  QTimer timer;
  timer.setSingleShot(true);
  QTimer cancelTimer;
  cancelTimer.setInterval(150);
  QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
  QObject::connect(&timer, &QTimer::timeout, reply, &QNetworkReply::abort);
  QObject::connect(&cancelTimer, &QTimer::timeout, reply, [&cancel, reply] {
    if (cancel.load() && reply->isRunning()) reply->abort();
  });
  timer.start(timeoutMs);
  cancelTimer.start();
  loop.exec();
  timer.stop();
  cancelTimer.stop();
  result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  result.body = reply->readAll();
  const QNetworkReply::NetworkError error = reply->error();
  result.error = reply->errorString();
  reply->deleteLater();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  if (error != QNetworkReply::NoError || result.status < 200 || result.status >= 300) {
    result.ok = false;
    result.error = result.status > 0 ? QStringLiteral("HTTP %1").arg(result.status) : result.error;
    if (cancel.load()) result.cancelled = true;
    return result;
  }
  result.ok = true;
  result.error.clear();
  return result;
}

QByteArray basicAuth() { return "Basic " + QByteArray(QByteArray(kEpicClientId) + ":" + kEpicClientSecret).toBase64(); }

QString errorFromEpic(const QByteArray& body, const QString& fallback) {
  const QJsonObject obj = QJsonDocument::fromJson(body).object();
  const QString message = obj.value(QStringLiteral("errorMessage")).toString().trimmed();
  if (!message.isEmpty()) return message;
  const QString code = obj.value(QStringLiteral("errorCode")).toString().trimmed();
  if (!code.isEmpty()) return code;
  return fallback;
}

struct WritePart {
  QString path;
  quint32 chunkOffset = 0;
  quint32 size = 0;
  quint32 fileOffset = 0;
};

struct ChunkWork {
  const rancha::epic::ChunkInfo* info = nullptr;
  QString path;
  QString url;
  QList<WritePart> parts;
};

QString safeRelativePath(QString filename) {
  filename.replace(QLatin1Char('\\'), QLatin1Char('/'));
  if (filename.startsWith(QLatin1Char('/')) || QRegularExpression(QStringLiteral("^[A-Za-z]:")).match(filename).hasMatch())
    return {};
  while (filename.startsWith(QStringLiteral("./"))) filename.remove(0, 2);
  QStringList parts;
  for (const QString& part : filename.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
    if (part == QLatin1String(".")) continue;
    if (part == QLatin1String("..") || part.contains(QLatin1Char('\0'))) return {};
    parts.append(part);
  }
  return parts.join(QLatin1Char('/'));
}

QString normalizeLaunchExe(QString path) {
  path.replace(QLatin1Char('\\'), QLatin1Char('/'));
  while (path.startsWith(QStringLiteral("./"))) path.remove(0, 2);
  while (path.startsWith(QLatin1Char('/'))) path.remove(0, 1);
  return QDir::cleanPath(path);
}

bool endsWithExe(const QString& path) { return path.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive); }

QString ticketLabel(const QString& labelName) {
  const QStringList parts = labelName.split(QLatin1Char('-'), Qt::SkipEmptyParts);
  return parts.isEmpty() ? QStringLiteral("Live") : parts.first();
}

QString ticketPlatform(const QString& labelName) {
  const QStringList parts = labelName.split(QLatin1Char('-'), Qt::SkipEmptyParts);
  return parts.size() >= 2 ? parts.at(1) : QStringLiteral("Windows");
}

bool removeDirectoryRecursive(const QString& path) {
  std::error_code ec;
  const std::filesystem::path p = rancha::pathFromUtf8(path.toStdString());
  std::filesystem::remove_all(p, ec);
  return !ec;
}

}  // namespace

EpicInstaller::EpicInstaller(QObject* parent) : QObject(parent) {}

EpicInstaller::~EpicInstaller() {
  cancel_.store(true);
  if (thread_) {
    thread_->wait();
    delete thread_;
    thread_ = nullptr;
  }
}

void EpicInstaller::cancel() { cancel_.store(true); }

void EpicInstaller::start(const Request& request) {
  cancel_.store(false);
  if (thread_) {
    thread_->wait();
    delete thread_;
    thread_ = nullptr;
  }
  // Qt's network classes and QEventLoop/QTimer need a thread started by QThread (a raw std::thread has no Qt
  // event dispatcher: timers never fire and requests hang or fail at once).
  thread_ = QThread::create([this, request] {
    try {
      run(request);
    } catch (const std::exception& error) {
      emitFinished(false, QString::fromUtf8(error.what()), {}, {}, {}, {});
    } catch (...) {
      emitFinished(false, tr("The install stopped unexpectedly."), {}, {}, {}, {});
    }
  });
  thread_->start();
}

void EpicInstaller::emitProgress(int percent, const QString& stage) {
  percent = std::clamp(percent, 0, 100);
  QMetaObject::invokeMethod(
      this, [this, percent, stage] { emit progress(percent, stage); }, Qt::QueuedConnection);
}

void EpicInstaller::emitFinished(bool ok, const QString& error, const QString& installPath, const QString& exePath,
                                 const QString& launchArgs, const QString& buildVersion) {
  QMetaObject::invokeMethod(
      this,
      [this, ok, error, installPath, exePath, launchArgs, buildVersion] {
        emit finished(ok, error, installPath, exePath, launchArgs, buildVersion);
      },
      Qt::QueuedConnection);
}

void EpicInstaller::emitSession(const QString& accountId, const QString& accessToken, const QString& refreshToken) {
  QMetaObject::invokeMethod(
      this,
      [this, accountId, accessToken, refreshToken] { emit sessionRefreshed(accountId, accessToken, refreshToken); },
      Qt::QueuedConnection);
}

void EpicInstaller::run(Request request) {
  using namespace rancha::epic;
  auto finish = [this](bool ok, const QString& error, const QString& installPath = {}, const QString& exePath = {},
                       const QString& launchArgs = {}, const QString& buildVersion = {}) {
    emitFinished(ok, error, installPath, exePath, launchArgs, buildVersion);
  };
  emitProgress(0, QObject::tr("Connecting to Epic Games…"));
  QNetworkAccessManager nam;

  // ---- session ----
  QByteArray tokenBody = "grant_type=refresh_token&token_type=eg1&refresh_token=" +
                         QUrl::toPercentEncoding(request.refreshToken);
  QList<QPair<QByteArray, QByteArray>> tokenHeaders;
  tokenHeaders.append(qMakePair(QByteArray("Authorization"), basicAuth()));
  tokenHeaders.append(qMakePair(QByteArray("Content-Type"), QByteArray("application/x-www-form-urlencoded")));
  HttpResult reply = httpRequest(nam, "POST", QString::fromLatin1(kEpicTokenUrl), tokenHeaders, tokenBody, cancel_);
  if (!reply.ok) {
    finish(false, reply.cancelled ? QObject::tr("Install cancelled.")
                                  : QObject::tr("Epic session expired or Epic could not be reached: %1")
                                        .arg(errorFromEpic(reply.body, reply.error)));
    return;
  }
  const QJsonObject token = QJsonDocument::fromJson(reply.body).object();
  QString accessToken = token.value(QStringLiteral("access_token")).toString();
  const QString refreshToken = token.value(QStringLiteral("refresh_token")).toString();
  QString accountId =
      token.value(QStringLiteral("account_id")).toString().isEmpty()
          ? request.accountId
          : token.value(QStringLiteral("account_id")).toString();
  if (accessToken.isEmpty()) {
    finish(false, QObject::tr("Epic sign-in expired. Connect the Epic account again."));
    return;
  }
  if (!refreshToken.isEmpty()) request.refreshToken = refreshToken;
  emitSession(accountId, accessToken, request.refreshToken);
  if (cancel_.load()) {
    finish(false, QObject::tr("Install cancelled."));
    return;
  }

  auto bearerHeaders = [&accessToken]() {
    QList<QPair<QByteArray, QByteArray>> headers;
    headers.append(qMakePair(QByteArray("Authorization"), "Bearer " + accessToken.toLatin1()));
    return headers;
  };

  // ---- build information (from the account's assets when the cached entry lacks it) ----
  if (request.buildVersion.isEmpty() || request.labelName.isEmpty() || request.catalogItemId.isEmpty() ||
      request.namespaceId.isEmpty()) {
    emitProgress(1, QObject::tr("Reading the game's build information…"));
    reply = httpRequest(nam, "GET", QString::fromLatin1(kEpicAssetsUrl), bearerHeaders(), {}, cancel_);
    if (!reply.ok) {
      finish(false, reply.cancelled ? QObject::tr("Install cancelled.")
                                    : QObject::tr("Could not read the Epic games list: %1")
                                          .arg(errorFromEpic(reply.body, reply.error)));
      return;
    }
    for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
      const QJsonObject asset = value.toObject();
      if (asset.value(QStringLiteral("appName")).toString() != request.appName) continue;
      if (request.catalogItemId.isEmpty()) request.catalogItemId = asset.value(QStringLiteral("catalogItemId")).toString();
      if (request.namespaceId.isEmpty()) request.namespaceId = asset.value(QStringLiteral("namespace")).toString();
      if (request.buildVersion.isEmpty()) request.buildVersion = asset.value(QStringLiteral("buildVersion")).toString();
      if (request.labelName.isEmpty()) request.labelName = asset.value(QStringLiteral("labelName")).toString();
      if (request.assetId.isEmpty()) request.assetId = asset.value(QStringLiteral("assetId")).toString();
      break;
    }
  }
  if (request.buildVersion.isEmpty() || request.labelName.isEmpty() || request.catalogItemId.isEmpty() ||
      request.namespaceId.isEmpty()) {
    finish(false, QObject::tr("Epic did not list a downloadable build for this game yet."));
    return;
  }
  const QString label = ticketLabel(request.labelName);
  const QString platform = ticketPlatform(request.labelName);

  // ---- manifest info ----
  emitProgress(2, QObject::tr("Getting the download manifest…"));
  const QString manifestInfoUrl =
      QString::fromLatin1(kEpicManifestInfoBase) + platform + QStringLiteral("/namespace/") + request.namespaceId +
      QStringLiteral("/catalogItem/") + request.catalogItemId + QStringLiteral("/app/") + request.appName +
      QStringLiteral("/label/Live");
  reply = httpRequest(nam, "GET", manifestInfoUrl, bearerHeaders(), {}, cancel_);
  if (!reply.ok) {
    finish(false, reply.cancelled ? QObject::tr("Install cancelled.")
                                  : QObject::tr("Could not get the download information of this game: %1")
                                        .arg(errorFromEpic(reply.body, reply.error)));
    return;
  }
  QString manifestHash;
  bool useSignedUrl = false;
  QStringList manifestUrls;
  QStringList baseUrls;
  std::map<std::string, std::string> secrets;
  const QJsonObject infoRoot = QJsonDocument::fromJson(reply.body).object();
  const QJsonArray elements = infoRoot.value(QStringLiteral("elements")).toArray();
  if (elements.isEmpty()) {
    finish(false, QObject::tr("Epic sent no build information for this game."));
    return;
  }
  {
    const QJsonObject element = elements.first().toObject();
    manifestHash = element.value(QStringLiteral("hash")).toString();
    useSignedUrl = element.value(QStringLiteral("useSignedUrl")).toBool();
    for (const QJsonValue& value : element.value(QStringLiteral("manifests")).toArray()) {
      const QJsonObject m = value.toObject();
      QString uri = m.value(QStringLiteral("uri")).toString();
      if (uri.isEmpty()) continue;
      const int slash = uri.lastIndexOf(QLatin1Char('/'));
      if (slash > 0) {
        const QString base = uri.left(slash);
        if (!baseUrls.contains(base)) baseUrls.append(base);
      }
      const QJsonArray params = m.value(QStringLiteral("queryParams")).toArray();
      if (!params.isEmpty()) {
        QStringList pairs;
        for (const QJsonValue& pv : params) {
          const QJsonObject p = pv.toObject();
          pairs.append(p.value(QStringLiteral("name")).toString() + QLatin1Char('=') +
                       p.value(QStringLiteral("value")).toString());
        }
        uri += (uri.contains(QLatin1Char('?')) ? QLatin1Char('&') : QLatin1Char('?')) + pairs.join(QLatin1Char('&'));
      }
      manifestUrls.append(uri);
    }
    const QJsonObject secretObj = element.value(QStringLiteral("secrets")).toObject();
    for (auto it = secretObj.begin(); it != secretObj.end(); ++it) {
      if (it.value().isString()) secrets[it.key().toStdString()] = it.value().toString().toStdString();
    }
  }
  if (baseUrls.isEmpty() && manifestUrls.isEmpty()) {
    finish(false, QObject::tr("Epic listed no manifest addresses for this game."));
    return;
  }

  // ---- download the manifest ----
  QByteArray manifestBytes;
  QString manifestError = QObject::tr("Epic listed no manifest addresses");
  for (const QString& url : manifestUrls) {
    if (cancel_.load()) {
      finish(false, QObject::tr("Install cancelled."));
      return;
    }
    const HttpResult mr = httpRequest(nam, "GET", url, {}, {}, cancel_, 60000);
    if (!mr.ok) {
      manifestError = mr.error;
      continue;
    }
    if (!manifestHash.isEmpty()) {
      const QString got =
          QString::fromLatin1(QCryptographicHash::hash(mr.body, QCryptographicHash::Sha1).toHex()).toLower();
      if (got != manifestHash.toLower()) {
        manifestError = QObject::tr("The manifest hash does not match");
        continue;
      }
    }
    manifestBytes = mr.body;
    manifestError.clear();
    break;
  }
  if (manifestBytes.isEmpty()) {
    finish(false, QObject::tr("Could not download the game's manifest: %1").arg(manifestError));
    return;
  }

  emitProgress(4, QObject::tr("Reading the game's files…"));
  Manifest manifest;
  std::string parseError;
  if (!manifest.parse(reinterpret_cast<const uint8_t*>(manifestBytes.constData()),
                      static_cast<std::size_t>(manifestBytes.size()), parseError)) {
    finish(false, QObject::tr("Could not read the game's manifest: %1").arg(QString::fromStdString(parseError)));
    return;
  }
  if (manifest.encrypted) {
    if (!manifest.decrypt(secrets, parseError)) {
      finish(false, QObject::tr("Could not decrypt the game's manifest: %1").arg(QString::fromStdString(parseError)));
      return;
    }
  }
  if (manifest.files.empty()) {
    finish(false, QObject::tr("The game's manifest has no files."));
    return;
  }

  // ---- choose the installation folder ----
  QString base = request.installBase.trimmed();
  if (base.isEmpty()) {
    const std::filesystem::path folder = rancha::ranchaFolder();
    base = folder.empty() ? QDir::homePath() + QStringLiteral("/Rancha/Games")
                          : QString::fromStdString(rancha::utf8Of(folder / "Games"));
  }
  if (QDir::isRelativePath(base)) base = QDir::current().absoluteFilePath(base);
  base = QDir::cleanPath(base);
  const QString folderName = QString::fromStdString(rancha::safeFolderName(request.title.toStdString()));
  QDir().mkpath(base);
  QString installDir = QDir(base).filePath(folderName);
  auto folderHasEntries = [](const QString& path) {
    QDir dir(path);
    return dir.exists() && !dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty();
  };
  if (folderHasEntries(installDir)) {
    const QString suffix = QString::fromStdString(rancha::safeFolderName(request.appName.toStdString()));
    QString candidate = QDir(base).filePath(folderName + QLatin1Char('-') + suffix);
    int n = 2;
    while (folderHasEntries(candidate)) candidate = QDir(base).filePath(folderName + QLatin1Char('-') + suffix + QLatin1Char('-') + QString::number(n++));
    installDir = candidate;
  }
  if (!QDir().mkpath(installDir)) {
    finish(false, QObject::tr("Could not make the installation folder: %1").arg(installDir));
    return;
  }
  const bool freshDirectory = true;
  auto fail = [&](const QString& error) {
    if (freshDirectory) removeDirectoryRecursive(installDir);
    finish(false, error);
  };

  // ---- chunk map and file parts ----
  QHash<QString, QList<WritePart>> partsByChunk;
  QSet<QString> referencedChunks;
  struct SymlinkEntry {
    QString path;
    QString target;
  };
  QVector<SymlinkEntry> symlinks;
  quint64 totalFileBytes = 0;
  for (const FileEntry& file : manifest.files) {
    const QString relative = safeRelativePath(QString::fromStdString(file.filename));
    if (relative.isEmpty()) {
      fail(QObject::tr("The game's manifest has an unsafe file name."));
      return;
    }
    const QString fullPath = QDir(installDir).filePath(relative);
    const QString parent = QFileInfo(fullPath).absolutePath();
    if (!parent.isEmpty() && !QDir().mkpath(parent)) {
      fail(QObject::tr("Could not make the folder %1").arg(parent));
      return;
    }
    if (!file.symlinkTarget.empty()) {
      symlinks.append({fullPath, QString::fromStdString(file.symlinkTarget)});
      continue;
    }
    QFile out(fullPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      fail(QObject::tr("Could not create %1").arg(fullPath));
      return;
    }
    if (!out.resize(static_cast<qint64>(file.fileSize))) {
      fail(QObject::tr("Could not make room for %1").arg(fullPath));
      return;
    }
    out.close();
    totalFileBytes += file.fileSize;
    for (const ChunkPart& part : file.chunkParts) {
      const QString key = QString::fromStdString(part.guidKey());
      referencedChunks.insert(key);
      WritePart write;
      write.path = fullPath;
      write.chunkOffset = part.offset;
      write.size = part.size;
      write.fileOffset = part.fileOffset;
      partsByChunk[key].append(write);
    }
  }
  if (symlinks.size() > 0) {
    for (const SymlinkEntry& entry : symlinks) {
      // Never follow a link outside the installation folder: only plain relative targets are created.
      QString target = entry.target;
      target.replace(QLatin1Char('\\'), QLatin1Char('/'));
      if (target.isEmpty() || target.startsWith(QLatin1Char('/')) || target.contains(QStringLiteral("..")) ||
          QRegularExpression(QStringLiteral("^[A-Za-z]:")).match(target).hasMatch())
        continue;
      std::error_code ec;
      std::filesystem::create_symlink(rancha::pathFromUtf8(target.toStdString()),
                                      rancha::pathFromUtf8(entry.path.toStdString()), ec);
      // Symlinks are rare on Windows manifest files; a failed one should not hide the whole game.
    }
  }

  std::vector<ChunkWork> workList;
  quint64 totalDownloadBytes = 0;
  for (const ChunkInfo& chunk : manifest.chunks) {
    const QString key = QString::fromStdString(chunk.guidKey());
    if (!referencedChunks.contains(key)) continue;
    if (chunk.fileSize < 0) {
      fail(QObject::tr("The game's chunk list is damaged."));
      return;
    }
    ChunkWork work;
    work.info = &chunk;
    work.path = QString::fromStdString(chunk.path(manifest.meta.featureLevel));
    work.parts = partsByChunk.value(key);
    totalDownloadBytes += static_cast<quint64>(chunk.fileSize);
    workList.push_back(std::move(work));
  }
  if (workList.empty() && totalFileBytes > 0) {
    fail(QObject::tr("The game's manifest has no chunks for its files."));
    return;
  }
  if (workList.empty()) {
    // No chunks (only empty files): still finish below.
  }
  const quint64 progressTotal = totalDownloadBytes > 0 ? totalDownloadBytes : std::max<quint64>(1, totalFileBytes);
  std::atomic<quint64> doneBytes{0};
  std::atomic<bool> chunkStop{false};
  std::mutex errorMutex;
  QString chunkError;
  std::mutex progressMutex;
  int lastPercent = -1;
  auto setChunkError = [&](const QString& error) {
    std::lock_guard<std::mutex> lock(errorMutex);
    if (chunkError.isEmpty()) chunkError = error;
    chunkStop.store(true);
  };
  auto reportProgress = [&](quint64 add) {
    const quint64 done = doneBytes.fetch_add(add) + add;
    const int percent = 5 + static_cast<int>(std::min<quint64>(94, (done * 94) / progressTotal));
    std::lock_guard<std::mutex> lock(progressMutex);
    if (percent != lastPercent && (percent >= lastPercent + 1)) {
      lastPercent = percent;
      emitProgress(percent, QObject::tr("Downloading game files…"));
    }
  };

  auto fetchTicket = [&](QString& ticket) {
    QJsonObject body;
    body[QStringLiteral("catalogItemId")] = request.catalogItemId;
    body[QStringLiteral("buildVersion")] = request.buildVersion;
    body[QStringLiteral("appName")] = request.appName;
    body[QStringLiteral("namespace")] = request.namespaceId;
    body[QStringLiteral("label")] = label;
    body[QStringLiteral("platform")] = platform;
    auto headers = bearerHeaders();
    headers.append(qMakePair(QByteArray("Content-Type"), QByteArray("application/json")));
    const HttpResult tr = httpRequest(nam, "POST", QString::fromLatin1(kEpicTicketUrl), headers,
                                      QJsonDocument(body).toJson(QJsonDocument::Compact), cancel_);
    if (!tr.ok) {
      return tr.cancelled ? QObject::tr("Install cancelled.")
                          : QObject::tr("Could not get a download ticket: %1")
                                .arg(errorFromEpic(tr.body, tr.error));
    }
    const QJsonObject obj = QJsonDocument::fromJson(tr.body).object();
    ticket = obj.value(QStringLiteral("signedTicket")).toString();
    return ticket.isEmpty() ? QObject::tr("Epic sent no download ticket.") : QString();
  };

  QString signedTicket;
  auto fetchSignedUrls = [&](const QVector<int>& batch, std::vector<QString>& urls) -> QString {
    QJsonArray ids;
    for (int index : batch) ids.append(workList[static_cast<std::size_t>(index)].path);
    auto doCall = [&]() -> QString {
      QJsonObject body;
      body[QStringLiteral("signedTicket")] = signedTicket;
      body[QStringLiteral("chunkIds")] = ids;
      body[QStringLiteral("deltaId")] = QStringLiteral("");
      body[QStringLiteral("clientMetrics")] = QJsonObject();
      auto headers = bearerHeaders();
      headers.append(qMakePair(QByteArray("Content-Type"), QByteArray("application/json")));
      const QString endpoint =
          QString::fromLatin1(kEpicDownloadUrlsBase) + accountId + QStringLiteral("/downloadurls");
      const HttpResult r = httpRequest(nam, "POST", endpoint, headers, QJsonDocument(body).toJson(QJsonDocument::Compact),
                                       cancel_, 60000);
      if (!r.ok) {
        return r.cancelled ? QObject::tr("Install cancelled.")
                           : QObject::tr("Could not get the chunk download addresses: %1")
                                 .arg(errorFromEpic(r.body, r.error));
      }
      const QJsonObject map = QJsonDocument::fromJson(r.body).object();
      bool missing = false;
      for (int i = 0; i < batch.size(); ++i) {
        const QString path = workList[static_cast<std::size_t>(batch.at(i))].path;
        const QString url = map.value(path).toString();
        if (url.isEmpty()) {
          missing = true;
          break;
        }
        urls[static_cast<std::size_t>(i)] = url;
      }
      return missing ? QObject::tr("Epic did not sign every chunk address.") : QString();
    };
    if (signedTicket.isEmpty()) {
      const QString err = fetchTicket(signedTicket);
      if (!err.isEmpty()) return err;
    }
    QString err = doCall();
    if (!err.isEmpty() && !cancel_.load()) {
      // The ticket may have expired: ask for a fresh one once.
      const QString ticketErr = fetchTicket(signedTicket);
      if (ticketErr.isEmpty()) err = doCall();
    }
    return err;
  };

  // ---- download chunks in batches, writing their parts straight into the files ----
  const int batchSize = 128;
  for (int batchStart = 0; batchStart < static_cast<int>(workList.size()); batchStart += batchSize) {
    if (cancel_.load()) {
      fail(QObject::tr("Install cancelled."));
      return;
    }
    const int batchEnd = std::min<int>(static_cast<int>(workList.size()), batchStart + batchSize);
    QVector<int> batch;
    for (int i = batchStart; i < batchEnd; ++i) batch.append(i);
    std::vector<QString> urls(batch.size());
    if (useSignedUrl) {
      const QString err = fetchSignedUrls(batch, urls);
      if (!err.isEmpty()) {
        if (err == QObject::tr("Install cancelled.")) fail(err);
        else fail(err);
        return;
      }
    } else {
      if (baseUrls.isEmpty()) {
        fail(QObject::tr("Epic listed no chunk download address."));
        return;
      }
      const QString base = baseUrls.first();
      for (int i = 0; i < batch.size(); ++i)
        urls[static_cast<std::size_t>(i)] = base + QLatin1Char('/') + workList[static_cast<std::size_t>(batch.at(i))].path;
    }
    for (int i = 0; i < batch.size(); ++i) workList[static_cast<std::size_t>(batch.at(i))].url = urls[static_cast<std::size_t>(i)];
    const int threads = std::min<int>(4, batch.size());
    std::vector<QThread*> workers;
    workers.reserve(static_cast<std::size_t>(threads));
    for (int t = 0; t < threads; ++t) {
      QThread* worker = QThread::create([&, t] {
        QNetworkAccessManager localNam;
        for (int bi = t; bi < batch.size(); bi += threads) {
          if (cancel_.load()) {
            chunkStop.store(true);
            break;
          }
          if (chunkStop.load()) break;
          ChunkWork& work = workList[static_cast<std::size_t>(batch.at(bi))];
          QByteArray raw;
          QString lastError;
          bool got = false;
          for (int attempt = 0; attempt < 3 && !chunkStop.load() && !cancel_.load(); ++attempt) {
            const HttpResult r = httpRequest(localNam, "GET", work.url, {}, {}, cancel_, 90000);
            if (r.ok && !r.body.isEmpty()) {
              raw = r.body;
              got = true;
              break;
            }
            lastError = r.cancelled ? QObject::tr("Install cancelled.") : r.error;
            if (r.cancelled) break;
          }
          if (!got) {
            setChunkError(QObject::tr("Could not download a game chunk: %1").arg(lastError));
            break;
          }
          std::vector<uint8_t> data;
          std::string decodeError;
          if (!decodeChunk(reinterpret_cast<const uint8_t*>(raw.constData()), static_cast<std::size_t>(raw.size()),
                           secrets, &work.info->shaHash, data, decodeError)) {
            setChunkError(QObject::tr("Could not decode a game chunk: %1").arg(QString::fromStdString(decodeError)));
            break;
          }
          bool writeFailed = false;
          static std::mutex writeMutex;
          std::lock_guard<std::mutex> writeLock(writeMutex);
          for (const WritePart& part : work.parts) {
            if (static_cast<quint64>(part.chunkOffset) + part.size > data.size()) {
              setChunkError(QObject::tr("A file part points outside its chunk."));
              writeFailed = true;
              break;
            }
            QFile out(part.path);
            if (!out.open(QIODevice::ReadWrite)) {
              setChunkError(QObject::tr("Could not write %1").arg(part.path));
              writeFailed = true;
              break;
            }
            if (!out.seek(static_cast<qint64>(part.fileOffset)) ||
                out.write(reinterpret_cast<const char*>(data.data() + part.chunkOffset), part.size) !=
                    static_cast<qint64>(part.size)) {
              setChunkError(QObject::tr("Could not write %1").arg(part.path));
              writeFailed = true;
              break;
            }
            out.close();
          }
          if (writeFailed) break;
          reportProgress(static_cast<quint64>(std::max<qint64>(0, work.info->fileSize)));
        }
      });
      workers.push_back(worker);
      worker->start();
    }
    for (QThread* worker : workers) {
      worker->wait();
      delete worker;
    }
    if (chunkStop.load()) {
      const QString error = [&] {
        std::lock_guard<std::mutex> lock(errorMutex);
        return chunkError.isEmpty() ? QObject::tr("The download failed.") : chunkError;
      }();
      fail(error);
      return;
    }
    if (cancel_.load()) {
      fail(QObject::tr("Install cancelled."));
      return;
    }
  }

  // ---- find the executable and mark the install ----
  emitProgress(99, QObject::tr("Finishing…"));
  QString launchExe = normalizeLaunchExe(QString::fromStdString(manifest.meta.launchExe));
  auto existsInManifest = [&](const QString& rel) {
    for (const FileEntry& file : manifest.files) {
      if (normalizeLaunchExe(QString::fromStdString(file.filename)) == rel) return true;
    }
    return false;
  };
  if (launchExe.isEmpty() || (!existsInManifest(launchExe) && !QFileInfo::exists(QDir(installDir).filePath(launchExe)))) {
    launchExe.clear();
    for (const FileEntry& file : manifest.files) {
      const QString rel = normalizeLaunchExe(QString::fromStdString(file.filename));
      if ((file.flags & 4) && endsWithExe(rel)) {
        launchExe = rel;
        break;
      }
    }
    if (launchExe.isEmpty()) {
      for (const FileEntry& file : manifest.files) {
        const QString rel = normalizeLaunchExe(QString::fromStdString(file.filename));
        if (endsWithExe(rel)) {
          launchExe = rel;
          break;
        }
      }
    }
  }
  if (launchExe.isEmpty()) {
    for (const FileEntry& file : manifest.files) {
      const QString rel = normalizeLaunchExe(QString::fromStdString(file.filename));
      if (!rel.isEmpty()) {
        launchExe = rel;
        break;
      }
    }
  }
  if (launchExe.isEmpty()) {
    fail(QObject::tr("The game has no runnable file."));
    return;
  }
  const QString exePath = QDir(installDir).filePath(launchExe);
  if (!QFileInfo::exists(exePath)) {
    fail(QObject::tr("The game's executable was not installed: %1").arg(launchExe));
    return;
  }
  const QString launchArgs = QString::fromStdString(manifest.meta.launchCommand).trimmed();
  QJsonObject marker;
  marker[QStringLiteral("appName")] = request.appName;
  marker[QStringLiteral("accountId")] = accountId;
  marker[QStringLiteral("buildVersion")] = request.buildVersion;
  marker[QStringLiteral("launchExe")] = launchExe;
  marker[QStringLiteral("launchArgs")] = launchArgs;
  marker[QStringLiteral("installedAt")] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
  QSaveFile markerFile(QDir(installDir).filePath(QStringLiteral(".rancha-epic.json")));
  if (markerFile.open(QIODevice::WriteOnly)) {
    markerFile.write(QJsonDocument(marker).toJson(QJsonDocument::Compact));
    markerFile.commit();
  }
  emitProgress(100, QObject::tr("Installed"));
  finish(true, {}, installDir, exePath, launchArgs,
         manifest.meta.buildVersion.empty() ? request.buildVersion : QString::fromStdString(manifest.meta.buildVersion));
}
