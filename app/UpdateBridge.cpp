#include "UpdateBridge.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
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
#include <QSaveFile>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <system_error>

#include "AppInstall.h"
#include "SettingsAccess.h"
#include "TrayBridge.h"
#include "rancha/app_update.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/settings.h"
#include "rancha/tool_unpack.h"
#include "rancha/version.h"

namespace fs = std::filesystem;

struct UpdateInstallOutcome {
  bool ok = false;
  QString error;
  QString backupPath;
  QString installPath;
  QString targetFile;
  QString targetDir;
  QString staging;
  QString exe;
  QString helper;
  QString report;
  QString state;
};

namespace {

constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
constexpr char kReleasesUrl[] = "https://api.github.com/repos/ariaprk/rancha/releases?per_page=30";
constexpr char kReleasesPageUrl[] = "https://github.com/ariaprk/rancha/releases";

QString toQString(const fs::path& path) {
  return QString::fromStdString(rancha::utf8Of(path));
}

fs::path toFsPath(const QString& text) {
  const QByteArray utf8 = text.toUtf8();
  return rancha::pathFromUtf8(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

fs::path updatesFsPath() {
  try {
    return rancha::dataPaths().updates();
  } catch (const std::exception& error) {
    qWarning("Could not find the data folder for updates: %s", error.what());
    return {};
  }
}

QString updatesDir() {
  const fs::path path = updatesFsPath();
  return path.empty() ? QString() : toQString(path);
}

bool isAllowedUpdateUrl(const QUrl& url) {
  if (!url.isValid() || url.isEmpty()) return false;
  const QString scheme = url.scheme().toLower();
  if (scheme == QStringLiteral("https")) return true;
  if (scheme == QStringLiteral("http")) {
    const QString host = url.host().toLower();
    return host == QStringLiteral("localhost") || host == QStringLiteral("127.0.0.1") || host == QStringLiteral("::1");
  }
  return false;
}

QString sha256OfFile(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  QCryptographicHash hash(QCryptographicHash::Sha256);
  while (!file.atEnd()) {
    const QByteArray chunk = file.read(1 << 20);
    if (chunk.isEmpty() && file.error() != QFileDevice::NoError) return {};
    hash.addData(chunk);
  }
  return QString::fromLatin1(hash.result().toHex());
}

}  // namespace

UpdateBridge::UpdateBridge(QObject* parent) : QObject(parent), network_(new QNetworkAccessManager(this)) {
  backupCopy_ = AppInstall::isBackupCopy();
  supportsUpdates_ = !backupCopy_ && canAutoInstall();
  recoverState();

  // Quitting after choosing "Later" lets the Windows helper swap the staged folder once the old
  // process has exited; the next launch then starts the new version.
  connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
    if (backupCopy_ || helperSpawned_ || !pending_.valid || pending_.state != QStringLiteral("staged") ||
        !updateReady_)
      return;
    QString error;
    if (!spawnHelper(false, &error)) qWarning("Could not start the update helper on exit: %s", qPrintable(error));
  });

  periodic_.setInterval(15 * 60 * 1000);  // checks every 15 min whether 24 hours have passed since the last check
  connect(&periodic_, &QTimer::timeout, this, [this] {
    if (!autoCheckEnabled() || !supportsUpdates_ || backupCopy_ || checking_ || downloading_ || installing_ ||
        updateReady_)
      return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastAttemptMs_ != 0 && now - lastAttemptMs_ < kDayMs) return;
    const qint64 last = lastCheckTime();
    if (last == 0 || lastCheckVersion() != currentVersion() || now - last >= kDayMs) startCheck(true);
  });
  periodic_.start();
  // If a staged update was left ready by an earlier session (for example the app was killed
  // before the Windows helper could run), show the restart prompt again on this launch.
  if (updateReady_) {
    QTimer::singleShot(800, this, [this] {
      if (updateReady_) emit updateReady();
    });
  }
  // After the window has had a moment to show, check if this launch should look for updates.
  QTimer::singleShot(1500, this, [this] { checkOnLaunch(); });
}

UpdateBridge::~UpdateBridge() {
  if (reply_) {
    reply_->disconnect(this);
    reply_->abort();
  }
  if (downloadReply_) {
    downloadReply_->disconnect(this);
    downloadReply_->abort();
  }
  if (downloadFile_) downloadFile_->close();
  if (downloading_ && !downloadPath_.isEmpty()) QFile::remove(downloadPath_);
  if (installThread_) {
    installThread_->requestInterruption();
    installThread_->wait();
  }
}

QString UpdateBridge::currentVersion() const { return QString::fromLatin1(rancha::kVersion); }

bool UpdateBridge::autoCheckEnabled() const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  return store ? store->get().updateAutoCheck : true;
}

qint64 UpdateBridge::lastCheckTime() const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  return store ? static_cast<qint64>(store->get().updateLastCheck) : 0;
}

QString UpdateBridge::lastCheckVersion() const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  return store ? QString::fromStdString(store->get().updateLastCheckVersion) : QString();
}

void UpdateBridge::saveCheckResult(qint64 ms, const QString& installed) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{"updateLastCheck", static_cast<long long>(ms)},
                                 {"updateLastCheckVersion", installed.toStdString()}});
  } catch (const std::exception& error) {
    qWarning("Could not save the update check result: %s", error.what());
  }
}

void UpdateBridge::clearLatest() {
  latestTag_.clear();
  latestVersion_.clear();
  latestName_.clear();
  releaseUrl_.clear();
  releaseNotes_.clear();
  haveAsset_ = false;
  asset_ = {};
}

QString UpdateBridge::defaultBackupPath() const {
#ifdef Q_OS_WIN
  return AppInstall::windowsBackupDir();
#else
  return AppInstall::linuxBackupPath();
#endif
}

bool UpdateBridge::canAutoInstall() const {
  if (backupCopy_) return false;
#ifdef Q_OS_WIN
  const QString marker = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("rancha-bundle.json"));
  return QFileInfo::exists(marker);
#else
  const QString image = qEnvironmentVariable("APPIMAGE");
  return !image.isEmpty() && QFileInfo::exists(image);
#endif
}

void UpdateBridge::clearPending() { pending_ = PendingUpdate{}; }

void UpdateBridge::removeStateAndUpdates() {
  const QString updates = updatesDir();
  if (!updates.isEmpty()) {
    QFile::remove(QDir(updates).filePath(QStringLiteral("state.json")));
    std::string fsError;
    if (!rancha::removePathRecursive(toFsPath(updates), &fsError)) {
      QFile::remove(QDir(updates).filePath(QStringLiteral("state.json")));
    }
  }
  clearPending();
}

void UpdateBridge::recoverState() {
  const QString updates = updatesDir();
  const QString statePath = updates.isEmpty() ? QString() : QDir(updates).filePath(QStringLiteral("state.json"));

  if (backupCopy_) {
    if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
    return;
  }
  // Development/unmanaged builds (no AppImage runtime on Linux, no release zip marker on Windows)
  // never check for or install updates. Only the installed release build does.
  if (!supportsUpdates_) return;

  QJsonObject state;
  bool haveState = false;
  if (!statePath.isEmpty() && QFileInfo::exists(statePath)) {
    QFile file(statePath);
    if (file.open(QIODevice::ReadOnly)) {
      const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
      file.close();
      if (doc.isObject()) {
        state = doc.object();
        haveState = true;
      }
    }
  }

  if (haveState) {
    const QString version = QString::fromStdString(rancha::normalizedVersion(state.value(QStringLiteral("version")).toString().toStdString()));
    if (rancha::isValidVersion(version.toStdString())) {
      const int comparison = rancha::compareVersions(version.toStdString(), currentVersion().toStdString());
      if (comparison > 0) {
        // Did the Windows helper leave a result? An error means the old version is still running.
        const QString reportPath = state.value(QStringLiteral("report")).toString();
        if (!reportPath.isEmpty() && QFileInfo::exists(reportPath)) {
          bool reportOk = true;
          QString reportError;
          QFile report(reportPath);
          if (report.open(QIODevice::ReadOnly)) {
            const QJsonDocument reportDoc = QJsonDocument::fromJson(report.readAll());
            report.close();
            if (reportDoc.isObject()) {
              reportOk = reportDoc.object().value(QStringLiteral("ok")).toBool(false);
              reportError = reportDoc.object().value(QStringLiteral("error")).toString();
            } else {
              reportOk = false;
            }
          }
          if (!reportOk) {
            errorMessage_ = reportError.isEmpty()
                                ? QStringLiteral("The previous update could not be applied.")
                                : QStringLiteral("The previous update could not be applied: %1").arg(reportError);
            status_ = QStringLiteral("failed");
            updateAvailable_ = false;
            removeStateAndUpdates();
            if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
            QTimer::singleShot(1800, this, [this] {
              if (status_ == QStringLiteral("failed") && !errorMessage_.isEmpty()) emit checkFailed();
            });
            return;
          }
          // The helper reported success; let the normal startup check run again instead of looping.
          removeStateAndUpdates();
          if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
          return;
        }

        PendingUpdate restored;
        restored.version = version;
        restored.state = state.value(QStringLiteral("state")).toString();
        restored.targetFile = state.value(QStringLiteral("targetFile")).toString();
        restored.targetDir = state.value(QStringLiteral("targetDir")).toString();
        restored.backup = state.value(QStringLiteral("backup")).toString();
        restored.staging = state.value(QStringLiteral("staging")).toString();
        restored.exe = state.value(QStringLiteral("exe")).toString();
        restored.helper = state.value(QStringLiteral("helper")).toString();
        restored.report = state.value(QStringLiteral("report")).toString();

        bool usable = false;
#ifdef Q_OS_WIN
        if (restored.state == QStringLiteral("staged")) {
          usable = !restored.targetDir.isEmpty() && QFileInfo::exists(restored.staging) &&
                   QFileInfo::exists(restored.helper) && !restored.exe.isEmpty() && !restored.report.isEmpty();
        }
#else
        if (restored.state == QStringLiteral("installed")) {
          usable = !restored.targetFile.isEmpty() && QFileInfo::exists(restored.targetFile);
        }
#endif
        if (usable) {
          restored.valid = true;
          pending_ = restored;
          latestVersion_ = version;
          latestTag_ = state.value(QStringLiteral("tag")).toString();
          if (latestTag_.isEmpty()) latestTag_ = QStringLiteral("v") + latestVersion_;
          latestName_ = state.value(QStringLiteral("name")).toString();
          releaseNotes_ = state.value(QStringLiteral("notes")).toString();
          releaseUrl_ = state.value(QStringLiteral("url")).toString();
          updateAvailable_ = true;
          updateReady_ = true;
          status_ = QStringLiteral("ready");
          errorMessage_.clear();
          backupPath_ = restored.backup;
          installPath_ = restored.state == QStringLiteral("staged")
                             ? QDir(restored.targetDir).filePath(restored.exe)
                             : restored.targetFile;
          return;
        }
        errorMessage_ = QStringLiteral("The downloaded update is no longer ready. Please download it again.");
        status_ = QStringLiteral("failed");
        updateAvailable_ = false;
        removeStateAndUpdates();
        if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
        QTimer::singleShot(1800, this, [this] {
          if (status_ == QStringLiteral("failed") && !errorMessage_.isEmpty()) emit checkFailed();
        });
        return;
      }
      // The installed version caught up with (or passed) the saved update: this is the new version
      // starting. Clean the update workspace, keep the backup, and avoid an immediate re-check.
      removeStateAndUpdates();
      saveCheckResult(QDateTime::currentMSecsSinceEpoch(), currentVersion());
      if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
      return;
    }
  }

  // No usable state: clear stale downloads/staging from an interrupted attempt (never the backup).
  if (!updates.isEmpty()) QFile::remove(statePath);
  removeStateAndUpdates();
  if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
}

void UpdateBridge::writeState() {
  if (!pending_.valid) return;
  const QString updates = updatesDir();
  if (updates.isEmpty()) return;
  if (!QDir().mkpath(updates)) {
    qWarning("Could not create the update state folder");
    return;
  }
  QJsonObject obj;
  obj.insert(QStringLiteral("version"), pending_.version);
  obj.insert(QStringLiteral("state"), pending_.state);
  obj.insert(QStringLiteral("targetFile"), pending_.targetFile);
  obj.insert(QStringLiteral("targetDir"), pending_.targetDir);
  obj.insert(QStringLiteral("backup"), pending_.backup);
  obj.insert(QStringLiteral("staging"), pending_.staging);
  obj.insert(QStringLiteral("exe"), pending_.exe);
  obj.insert(QStringLiteral("helper"), pending_.helper);
  obj.insert(QStringLiteral("report"), pending_.report);
  obj.insert(QStringLiteral("tag"), latestTag_);
  obj.insert(QStringLiteral("name"), latestName_);
  obj.insert(QStringLiteral("notes"), releaseNotes_);
  obj.insert(QStringLiteral("url"), releaseUrl_);
  QSaveFile file(QDir(updates).filePath(QStringLiteral("state.json")));
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    qWarning("Could not write the update state file");
    return;
  }
  file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
  if (!file.commit()) qWarning("Could not save the update state file");
}

void UpdateBridge::checkOnLaunch() {
  if (!supportsUpdates_ || backupCopy_ || checking_ || downloading_ || installing_ || updateReady_) return;
  if (!autoCheckEnabled()) return;
  const QString installed = currentVersion();
  const qint64 last = lastCheckTime();
  const bool due = last == 0 || lastCheckVersion() != installed ||
                   QDateTime::currentMSecsSinceEpoch() - last >= kDayMs;
  if (due) startCheck(true);
}

void UpdateBridge::checkNow() {
  if (!supportsUpdates_ || backupCopy_ || checking_ || downloading_ || installing_ || updateReady_) return;
  startCheck(false);
}

void UpdateBridge::startCheck(bool autoDownload) {
  if (!supportsUpdates_ || checking_ || downloading_ || installing_ || updateReady_ || backupCopy_) return;
  autoDownloadPending_ = autoDownload;
  checking_ = true;
  errorMessage_.clear();
  status_ = QStringLiteral("checking");
  emit changed();
  fetch();
}

void UpdateBridge::fetch() {
  QNetworkRequest request{QUrl(qEnvironmentVariable("RANCHA_UPDATE_URL", QString::fromLatin1(kReleasesUrl)))};
  request.setRawHeader("Accept", "application/vnd.github+json");
  request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
  request.setRawHeader("User-Agent", "Rancha/" + currentVersion().toLatin1());
  request.setTransferTimeout(15000);
  reply_ = network_->get(request);
  QNetworkReply* reply = reply_;
  connect(reply, &QNetworkReply::finished, this, [this, reply] { handleReply(reply); });
}

void UpdateBridge::handleReply(QNetworkReply* reply) {
  const auto finishFailed = [this, reply] {
    if (reply_ == reply) reply_ = nullptr;
    reply->deleteLater();
    checking_ = false;
    autoDownloadPending_ = false;
    lastAttemptMs_ = QDateTime::currentMSecsSinceEpoch();
    // A newer release may exist that we do not know of, so never keep showing stale release details.
    clearLatest();
    updateAvailable_ = false;
    errorMessage_ = QStringLiteral("Could not check for updates.");
    status_ = QStringLiteral("failed");
    emit changed();
    emit checkFailed();
  };

  const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (reply->error() != QNetworkReply::NoError || http < 200 || http >= 300) {
    finishFailed();
    return;
  }
  const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
  if (!doc.isArray()) {
    finishFailed();
    return;
  }

  const QString current = currentVersion();
  if (!rancha::isValidVersion(current.toStdString())) {
    finishFailed();
    return;
  }

  QJsonObject bestRelease;
  QString bestTag;
  bool haveBest = false;
  for (const QJsonValue& value : doc.array()) {
    const QJsonObject release = value.toObject();
    if (release.value(QStringLiteral("draft")).toBool()) continue;
    // Only normal (stable) releases count; pre-releases are never offered as an update.
    if (release.value(QStringLiteral("prerelease")).toBool()) continue;
    const QString tag = release.value(QStringLiteral("tag_name")).toString();
    if (!rancha::isValidVersion(tag.toStdString())) continue;
    if (!haveBest || rancha::compareVersions(tag.toStdString(), bestTag.toStdString()) > 0) {
      bestTag = tag;
      bestRelease = release;
      haveBest = true;
    }
  }

  if (reply_ == reply) reply_ = nullptr;
  reply->deleteLater();
  checking_ = false;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  lastAttemptMs_ = now;

  if (!haveBest || rancha::compareVersions(bestTag.toStdString(), current.toStdString()) <= 0) {
    clearLatest();
    updateAvailable_ = false;
    errorMessage_.clear();
    autoDownloadPending_ = false;
    status_ = QStringLiteral("upToDate");
    saveCheckResult(now, current);
    emit changed();
    return;
  }

  latestTag_ = bestRelease.value(QStringLiteral("tag_name")).toString();
  latestVersion_ = QString::fromStdString(rancha::normalizedVersion(latestTag_.toStdString()));
  latestName_ = bestRelease.value(QStringLiteral("name")).toString();
  releaseUrl_ = bestRelease.value(QStringLiteral("html_url")).toString();
  releaseNotes_ = bestRelease.value(QStringLiteral("body")).toString();
  updateAvailable_ = true;
  errorMessage_.clear();
  haveAsset_ = false;
  asset_ = {};

  std::vector<rancha::UpdateAsset> assets;
  for (const QJsonValue& value : bestRelease.value(QStringLiteral("assets")).toArray()) {
    const QJsonObject obj = value.toObject();
    rancha::UpdateAsset entry;
    entry.name = obj.value(QStringLiteral("name")).toString().toStdString();
    entry.url = obj.value(QStringLiteral("browser_download_url")).toString().toStdString();
    const double size = obj.value(QStringLiteral("size")).toDouble(0);
    entry.size = size > 0 ? static_cast<std::uint64_t>(size) : 0;
    entry.digest = obj.value(QStringLiteral("digest")).toString().toStdString();
    if (!entry.url.empty()) assets.push_back(std::move(entry));
  }
  const auto selected = rancha::selectUpdateAsset(assets, rancha::kPlatform, latestVersion_.toStdString());
  if (selected) {
    asset_ = assets[*selected];
    haveAsset_ = !asset_.url.empty();
  }

  const bool shouldAutoDownload = autoDownloadPending_;
  autoDownloadPending_ = false;
  saveCheckResult(now, current);

  const bool canAuto = canAutoInstall();
  if (shouldAutoDownload && !haveAsset_) {
    errorMessage_ = QStringLiteral("This release has no download for this system yet. Try again later.");
  }
  status_ = QStringLiteral("available");
  emit changed();
  emit updateFound();
  if (shouldAutoDownload && haveAsset_ && canAuto) startDownload();
}

void UpdateBridge::openReleasesPage() const {
  QDesktopServices::openUrl(QUrl(QString::fromLatin1(kReleasesPageUrl)));
}

void UpdateBridge::failDownload(const QString& message, bool emitFailure) {
  errorMessage_ = message;
  downloading_ = false;
  installing_ = false;
  status_ = QStringLiteral("failed");
  if (downloadFile_) {
    downloadFile_->close();
    downloadFile_->deleteLater();
    downloadFile_ = nullptr;
  }
  if (!downloadPath_.isEmpty()) QFile::remove(downloadPath_);
  cancelRequested_ = false;
  receivedBytes_ = 0;
  totalBytes_ = 0;
  downloadProgress_ = 0.0;
  emit changed();
  if (emitFailure) emit downloadFailed();
}

void UpdateBridge::downloadUpdate() {
  if (!supportsUpdates_ || backupCopy_) return;
  if (downloading_ || installing_ || checking_ || updateReady_) return;
  if (!updateAvailable_) {
    failDownload(QStringLiteral("No update is available."), true);
    return;
  }
  if (!haveAsset_) {
    failDownload(QStringLiteral("This release has no download for this system yet. Try again later."), true);
    return;
  }
  if (!canAutoInstall()) {
    failDownload(QStringLiteral("Automatic installation is only available in the released Rancha build."), true);
    return;
  }
  startDownload();
}

void UpdateBridge::startDownload() {
  if (downloading_ || installing_ || checking_ || updateReady_ || !updateAvailable_ || !haveAsset_) return;
  const QString version = QString::fromStdString(rancha::normalizedVersion(latestVersion_.toStdString()));
  if (version.isEmpty()) {
    failDownload(QStringLiteral("The update is missing a version number."), true);
    return;
  }
  if (!rancha::isSafeAssetFileName(asset_.name)) {
    failDownload(QStringLiteral("The update file name is not safe."), true);
    return;
  }
  const QUrl url(QString::fromStdString(asset_.url));
  if (!isAllowedUpdateUrl(url)) {
    failDownload(QStringLiteral("The update download link is not secure."), true);
    return;
  }
  const QString updates = updatesDir();
  if (updates.isEmpty()) {
    failDownload(QStringLiteral("The folder for downloads is not available."), true);
    return;
  }
  std::string fsError;
  rancha::removePathRecursive(toFsPath(updates), &fsError);  // Keep only one download/payload on disk.
  const QString versionDir = QDir(updates).filePath(version);
  if (!QDir().mkpath(versionDir)) {
    failDownload(QStringLiteral("Could not create the update folder."), true);
    return;
  }
  downloadVersion_ = version;
  downloadPath_ = QDir(versionDir).filePath(QString::fromStdString(asset_.name));
  QFile::remove(downloadPath_);
  downloadFile_ = new QFile(downloadPath_, this);
  if (!downloadFile_->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    downloadFile_->deleteLater();
    downloadFile_ = nullptr;
    failDownload(QStringLiteral("Could not save the downloaded update."), true);
    return;
  }

  errorMessage_.clear();
  downloadError_.clear();
  cancelRequested_ = false;
  receivedBytes_ = 0;
  totalBytes_ = asset_.size > 0 ? static_cast<qint64>(asset_.size) : 0;
  downloadProgress_ = 0.0;
  progressEmitTimer_.restart();
  downloading_ = true;
  status_ = QStringLiteral("downloading");
  emit changed();

  QNetworkRequest request(url);
  request.setRawHeader("Accept", "application/octet-stream");
  request.setRawHeader("User-Agent", "Rancha/" + currentVersion().toLatin1());
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  request.setTransferTimeout(60000);
  QNetworkReply* reply = network_->get(request);
  downloadReply_ = reply;

  connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
    if (downloadReply_ != reply || !downloadFile_) return;
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    if (downloadFile_->write(chunk) != chunk.size()) {
      downloadError_ = QStringLiteral("Could not save the downloaded update.");
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64 total) {
    if (downloadReply_ != reply) return;
    handleDownloadProgress(received, total);
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply] { handleDownloadFinished(reply); });
}

void UpdateBridge::handleDownloadProgress(qint64 received, qint64 total) {
  if (received >= 0) receivedBytes_ = received;
  if (total > 0) totalBytes_ = total;
  else if (totalBytes_ <= 0 && asset_.size > 0) totalBytes_ = static_cast<qint64>(asset_.size);
  if (totalBytes_ > 0) {
    downloadProgress_ = std::clamp(static_cast<double>(receivedBytes_) / static_cast<double>(totalBytes_), 0.0, 1.0);
  }
  const bool complete = totalBytes_ > 0 && receivedBytes_ >= totalBytes_;
  if (!progressEmitTimer_.isValid() || progressEmitTimer_.elapsed() >= 120 || complete) {
    progressEmitTimer_.restart();
    emit changed();
  }
}

void UpdateBridge::cancelDownload() {
  if (!downloading_) return;
  cancelRequested_ = true;
  if (downloadReply_) {
    downloadReply_->abort();
    return;
  }
  if (downloadFile_) {
    downloadFile_->close();
    downloadFile_->deleteLater();
    downloadFile_ = nullptr;
  }
  if (!downloadPath_.isEmpty()) QFile::remove(downloadPath_);
  cancelRequested_ = false;
  downloading_ = false;
  installing_ = false;
  receivedBytes_ = 0;
  totalBytes_ = 0;
  downloadProgress_ = 0.0;
  errorMessage_.clear();
  status_ = updateAvailable_ ? QStringLiteral("available") : QStringLiteral("idle");
  emit changed();
}

bool UpdateBridge::verifyDownloadedFile(QString* error) const {
  const QFileInfo info(downloadPath_);
  if (!info.exists() || !info.isFile()) {
    if (error) *error = QStringLiteral("The downloaded update file is missing.");
    return false;
  }
  if (asset_.size > 0 && static_cast<std::uint64_t>(info.size()) != asset_.size) {
    if (error) *error = QStringLiteral("The downloaded update is incomplete. Please try again.");
    return false;
  }
  const QString digest = QString::fromStdString(asset_.digest).trimmed();
  if (digest.startsWith(QStringLiteral("sha256:"), Qt::CaseInsensitive)) {
    const QString actual = sha256OfFile(downloadPath_);
    if (actual.isEmpty()) {
      if (error) *error = QStringLiteral("Could not verify the downloaded update.");
      return false;
    }
    if (actual.compare(digest.mid(7).trimmed(), Qt::CaseInsensitive) != 0) {
      if (error) *error = QStringLiteral("The downloaded update failed its integrity check. Please try again.");
      return false;
    }
  }

  QFile file(downloadPath_);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("Could not check the downloaded update.");
    return false;
  }
  const QByteArray head = file.read(4);
  file.close();
#ifdef Q_OS_WIN
  if (head.size() < 2 || head[0] != 'P' || head[1] != 'K') {
    if (error) *error = QStringLiteral("The downloaded file is not a valid Windows Rancha package.");
    return false;
  }
#else
  if (head.size() < 4 || head[0] != '\x7f' || head[1] != 'E' || head[2] != 'L' || head[3] != 'F') {
    if (error) *error = QStringLiteral("The downloaded file is not a valid Linux Rancha build.");
    return false;
  }
#endif
  return true;
}

void UpdateBridge::handleDownloadFinished(QNetworkReply* reply) {
  if (downloadReply_ == reply) downloadReply_ = nullptr;
  const QNetworkReply::NetworkError netError = reply->error();
  const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const QString netErrorText = reply->errorString();
  const QString ioError = downloadError_;
  const bool wasCancel = cancelRequested_ || netError == QNetworkReply::OperationCanceledError;
  reply->deleteLater();
  if (downloadFile_) {
    downloadFile_->close();
    downloadFile_->deleteLater();
    downloadFile_ = nullptr;
  }
  cancelRequested_ = false;

  if (wasCancel) {
    if (!downloadPath_.isEmpty()) QFile::remove(downloadPath_);
    downloading_ = false;
    installing_ = false;
    receivedBytes_ = 0;
    totalBytes_ = 0;
    downloadProgress_ = 0.0;
    errorMessage_.clear();
    status_ = updateAvailable_ ? QStringLiteral("available") : QStringLiteral("idle");
    emit changed();
    return;
  }

  if (!ioError.isEmpty() || netError != QNetworkReply::NoError || http < 200 || http >= 300) {
    QString message;
    if (!ioError.isEmpty()) {
      message = ioError;
    } else if (netError != QNetworkReply::NoError) {
      message = QStringLiteral("Could not download the update: %1").arg(netErrorText);
    } else {
      message = QStringLiteral("Could not download the update (HTTP %1).").arg(http);
    }
    failDownload(message, true);
    return;
  }

  QString verifyError;
  if (!verifyDownloadedFile(&verifyError)) {
    failDownload(verifyError, true);
    return;
  }
  if (!downloadPath_.isEmpty()) {
    const qint64 size = QFileInfo(downloadPath_).size();
    if (size > 0) {
      receivedBytes_ = size;
      totalBytes_ = size;
    }
  }
  downloadProgress_ = 1.0;
  downloading_ = false;
  status_ = QStringLiteral("installing");
  installing_ = true;
  emit changed();
  beginInstall();
}

void UpdateBridge::beginInstall() {
  if (installing_ == false) return;
  if (downloadPath_.isEmpty() || !QFileInfo::exists(downloadPath_)) {
    failDownload(QStringLiteral("The downloaded update file is missing."), true);
    return;
  }
  const QString updates = updatesDir();
  if (updates.isEmpty()) {
    failDownload(QStringLiteral("The folder for updates is not available."), true);
    return;
  }

  auto outcome = std::make_shared<UpdateInstallOutcome>();
#ifdef Q_OS_WIN
  if (!canAutoInstall()) {
    failDownload(QStringLiteral("Automatic installation is only available in the released Rancha build."), true);
    return;
  }
  const QString targetDir = AppInstall::windowsInstallDir();
  const QString backupDir = AppInstall::windowsBackupDir();
  const QString stagingDir = QDir(updates).filePath(QStringLiteral("payload"));
  const QString helperCopy = QDir(updates).filePath(QStringLiteral("rancha-updater.exe"));
  const QString reportPath = QDir(updates).filePath(QStringLiteral("update-report.json"));
  outcome->state = QStringLiteral("staged");
  outcome->targetDir = targetDir;
  outcome->backupPath = backupDir;
  outcome->staging = stagingDir;
  outcome->exe = QStringLiteral("rancha.exe");
  outcome->helper = helperCopy;
  outcome->report = reportPath;
  outcome->installPath = QDir(targetDir).filePath(QStringLiteral("rancha.exe"));
  QFile::remove(reportPath);

  const fs::path downloadFs = toFsPath(downloadPath_);
  const fs::path stagingFs = toFsPath(stagingDir);
  const fs::path helperCopyFs = toFsPath(helperCopy);
  installThread_ = QThread::create([this, outcome, downloadFs, stagingFs, helperCopyFs] {
    auto postOutcome = [this, outcome] {
      QMetaObject::invokeMethod(
          this, [this, outcome] { finishInstall(outcome); }, Qt::QueuedConnection);
    };
    std::string fsError;
    rancha::removePathRecursive(stagingFs);
    rancha::UnpackLimits limits;
    limits.zipAnd7z = true;
    limits.maxBytes = 4ull << 30;
    limits.maxEntries = 100000;
    const rancha::UnpackResult result = rancha::unpackToolArchive(
        downloadFs, stagingFs, 0,
        [](std::uint64_t) { return !QThread::currentThread()->isInterruptionRequested(); }, limits);
    if (!result.ok) {
      outcome->error = result.cancelled ? QStringLiteral("The update was cancelled.")
                                        : QString::fromStdString(result.error.empty() ? "Could not unpack the update."
                                                                                       : result.error);
      postOutcome();
      return;
    }
    std::error_code ec;
    const bool hasExe = fs::is_regular_file(stagingFs / "rancha.exe", ec);
    ec.clear();
    const bool hasUpdater = fs::is_regular_file(stagingFs / "rancha-updater.exe", ec);
    ec.clear();
    const bool hasMarker = fs::is_regular_file(stagingFs / "rancha-bundle.json", ec);
    if (!hasExe || !hasUpdater || !hasMarker) {
      outcome->error = QStringLiteral("The update package is incomplete.");
      rancha::removePathRecursive(stagingFs);
      postOutcome();
      return;
    }
    ec.clear();
    fs::remove(helperCopyFs, ec);
    ec.clear();
    fs::copy_file(stagingFs / "rancha-updater.exe", helperCopyFs, fs::copy_options::overwrite_existing, ec);
    if (ec) {
      outcome->error = QStringLiteral("Could not prepare the update helper: %1")
                           .arg(QString::fromStdString(ec.message()));
      rancha::removePathRecursive(stagingFs);
      postOutcome();
      return;
    }
    outcome->ok = true;
    postOutcome();
  });
#else
  if (!canAutoInstall()) {
    failDownload(QStringLiteral("Automatic installation is only available in the released Rancha build."), true);
    return;
  }
  const QString targetFile = AppInstall::programPath();
  const QString backupFile = AppInstall::linuxBackupPath();
  outcome->state = QStringLiteral("installed");
  outcome->targetFile = targetFile;
  outcome->backupPath = backupFile;
  outcome->installPath = targetFile;
  const fs::path sourceFs = toFsPath(downloadPath_);
  const fs::path targetFs = toFsPath(targetFile);
  const fs::path backupFs = toFsPath(backupFile);
  installThread_ = QThread::create([this, outcome, sourceFs, targetFs, backupFs] {
    std::string fsError;
    const bool ok = rancha::replaceFileWithBackup(sourceFs, targetFs, backupFs, &fsError);
    outcome->ok = ok;
    if (!ok) outcome->error = QString::fromStdString(fsError.empty() ? "Could not replace Rancha." : fsError);
    QMetaObject::invokeMethod(
        this, [this, outcome] { finishInstall(outcome); }, Qt::QueuedConnection);
  });
#endif
  installThread_->setParent(this);
  connect(installThread_, &QThread::finished, installThread_, &QObject::deleteLater);
  installThread_->start();
}

void UpdateBridge::finishInstall(std::shared_ptr<UpdateInstallOutcome> outcome) {
  installing_ = false;
  if (!outcome || !outcome->ok) {
    const QString error = outcome && !outcome->error.isEmpty() ? outcome->error
                                                                : QStringLiteral("The update could not be installed.");
#ifdef Q_OS_WIN
    if (outcome && outcome->state == QStringLiteral("staged")) {
      rancha::removePathRecursive(toFsPath(outcome->staging));
      if (!outcome->helper.isEmpty()) QFile::remove(outcome->helper);
    }
#endif
    failDownload(QStringLiteral("Could not install the update: %1").arg(error), true);
    return;
  }

#ifdef Q_OS_WIN
  if (outcome->state == QStringLiteral("staged")) {
    const QString marker = QDir(outcome->staging).filePath(QStringLiteral("rancha-bundle.json"));
    const QString packageVersion = AppInstall::readBundleVersion(marker);
    if (packageVersion.isEmpty() ||
        rancha::compareVersions(packageVersion.toStdString(), downloadVersion_.toStdString()) != 0) {
      rancha::removePathRecursive(toFsPath(outcome->staging));
      if (!outcome->helper.isEmpty()) QFile::remove(outcome->helper);
      failDownload(QStringLiteral("The downloaded package is not the expected Rancha version."), true);
      return;
    }
    pending_ = PendingUpdate{};
    pending_.valid = true;
    pending_.version = downloadVersion_;
    pending_.state = QStringLiteral("staged");
    pending_.targetDir = outcome->targetDir;
    pending_.backup = outcome->backupPath;
    pending_.staging = outcome->staging;
    pending_.exe = outcome->exe;
    pending_.helper = outcome->helper;
    pending_.report = outcome->report;
    backupPath_ = outcome->backupPath;
    installPath_ = outcome->installPath;
  } else
#endif
  {
    pending_ = PendingUpdate{};
    pending_.valid = true;
    pending_.version = downloadVersion_;
    pending_.state = QStringLiteral("installed");
    pending_.targetFile = outcome->targetFile;
    pending_.backup = outcome->backupPath;
    backupPath_ = outcome->backupPath;
    installPath_ = outcome->installPath;
  }

  if (!downloadPath_.isEmpty()) QFile::remove(downloadPath_);
  writeState();
  updateReady_ = true;
  status_ = QStringLiteral("ready");
  errorMessage_.clear();
  emit changed();
  emit updateReady();
}

bool UpdateBridge::spawnHelper(bool launch, QString* error) {
#ifdef Q_OS_WIN
  if (helperSpawned_) return true;
  if (!pending_.valid || pending_.state != QStringLiteral("staged")) {
    if (error) *error = QStringLiteral("No staged update is ready.");
    return false;
  }
  if (pending_.helper.isEmpty() || !QFileInfo::exists(pending_.helper)) {
    if (error) *error = QStringLiteral("The update helper is missing.");
    return false;
  }
  if (pending_.staging.isEmpty() || !QFileInfo::exists(pending_.staging) || pending_.targetDir.isEmpty() ||
      pending_.backup.isEmpty() || pending_.report.isEmpty()) {
    if (error) *error = QStringLiteral("The staged update is incomplete.");
    return false;
  }
  if (!QDir().mkpath(QFileInfo(pending_.report).absolutePath())) {
    if (error) *error = QStringLiteral("Could not create the update report folder.");
    return false;
  }
  QFile::remove(pending_.report);
  QStringList args;
  args << QStringLiteral("--wait-pid") << QString::number(QCoreApplication::applicationPid()) << QStringLiteral("--target")
       << pending_.targetDir << QStringLiteral("--staging") << pending_.staging << QStringLiteral("--backup")
       << pending_.backup << QStringLiteral("--exe") << pending_.exe << QStringLiteral("--report") << pending_.report;
  if (launch) args << QStringLiteral("--launch");
  if (!QProcess::startDetached(pending_.helper, args, QFileInfo(pending_.helper).absolutePath())) {
    if (error) *error = QStringLiteral("Could not start the update helper.");
    return false;
  }
  helperSpawned_ = true;
  return true;
#else
  Q_UNUSED(launch);
  if (pending_.state == QStringLiteral("staged")) {
    if (error) *error = QStringLiteral("The staged update helper is Windows only.");
    return false;
  }
  return false;
#endif
}

void UpdateBridge::quitAppForUpdate() {
  if (TrayBridge* tray = TrayBridge::instance()) {
    tray->quitApp();
  } else {
    QCoreApplication::quit();
  }
}

void UpdateBridge::restartNow() {
  if (backupCopy_ || !updateReady_ || !pending_.valid) return;
#ifdef Q_OS_WIN
  if (pending_.state == QStringLiteral("staged")) {
    QString error;
    if (!spawnHelper(true, &error)) {
      errorMessage_ = error;
      emit changed();
      return;
    }
    quitAppForUpdate();
  }
#else
  if (pending_.state == QStringLiteral("installed")) {
    const QString target = pending_.targetFile;
    if (target.isEmpty() || !QFileInfo::exists(target)) {
      errorMessage_ = QStringLiteral("The downloaded update is no longer available. Please download it again.");
      emit changed();
      return;
    }
    const QStringList args = QCoreApplication::arguments().mid(1);
    if (!QProcess::startDetached(target, args, QFileInfo(target).absolutePath())) {
      errorMessage_ = QStringLiteral("Could not restart Rancha. Please start it again manually.");
      emit changed();
      return;
    }
    quitAppForUpdate();
  }
#endif
}
