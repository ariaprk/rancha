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
#include "SingleInstance.h"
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

// The release the user has already been told about (newer than the installed version). Kept apart from
// state.json (a downloaded update waiting for a restart) so a known available update survives restarts.
QString availableStatePath() {
  const QString updates = updatesDir();
  return updates.isEmpty() ? QString() : QDir(updates).filePath(QStringLiteral("available.json"));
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

  retryTimer_.setSingleShot(false);
  retryTimer_.setInterval(1000);
  connect(&retryTimer_, &QTimer::timeout, this, [this] {
    if (!downloading_ || !retrying_) {
      retryTimer_.stop();
      return;
    }
    if (--retrySecondsLeft_ > 0) {
      emit changed();
      return;
    }
    retryTimer_.stop();
    retrying_ = false;
    retrySecondsLeft_ = 0;
    startAttempt();
  });
  startTimeout_.setSingleShot(true);
  startTimeout_.setInterval(kStartTimeoutMs);
  connect(&startTimeout_, &QTimer::timeout, this, [this] {
    if (!downloading_ || retrying_ || !downloadReply_ || attemptWritten_ > 0) return;
    attemptTimedOut_ = true;
    downloadReply_->abort();
  });

  periodic_.setInterval(15 * 60 * 1000);  // checks every 15 min whether 24 hours have passed since the last check
  connect(&periodic_, &QTimer::timeout, this, [this] {
    if (!autoCheckEnabled() || !supportsUpdates_ || backupCopy_ || checking_ || downloading_ || installing_ ||
        updateReady_)
      return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastAttemptMs_ != 0 && now - lastAttemptMs_ < kDayMs) return;
    const qint64 last = lastCheckTime();
    if (last == 0 || lastCheckVersion() != currentVersion() || now - last >= kDayMs) startCheck();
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
  closeDownloadFile();  // keep the partial file: the next run resumes it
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

bool UpdateBridge::hasKnownUpdate() const {
  if (!updateAvailable_ || latestVersion_.isEmpty()) return false;
  const std::string latest = latestVersion_.toStdString();
  const std::string installed = currentVersion().toStdString();
  return rancha::isValidVersion(latest) && rancha::isValidVersion(installed) &&
         rancha::compareVersions(latest, installed) > 0;
}

void UpdateBridge::clearAvailable() {
  const QString path = availableStatePath();
  if (!path.isEmpty()) QFile::remove(path);
}

void UpdateBridge::saveAvailable() {
  if (!hasKnownUpdate()) {
    clearAvailable();
    return;
  }
  const QString path = availableStatePath();
  if (path.isEmpty()) return;
  if (!QDir().mkpath(updatesDir())) {
    qWarning("Could not create the update state folder");
    return;
  }
  QJsonObject obj;
  obj.insert(QStringLiteral("version"), latestVersion_);
  obj.insert(QStringLiteral("tag"), latestTag_);
  obj.insert(QStringLiteral("name"), latestName_);
  obj.insert(QStringLiteral("notes"), releaseNotes_);
  obj.insert(QStringLiteral("url"), releaseUrl_);
  obj.insert(QStringLiteral("assetName"), QString::fromStdString(asset_.name));
  obj.insert(QStringLiteral("assetUrl"), QString::fromStdString(asset_.url));
  obj.insert(QStringLiteral("assetSize"), static_cast<qint64>(asset_.size));
  obj.insert(QStringLiteral("assetDigest"), QString::fromStdString(asset_.digest));
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    qWarning("Could not write the available update state file");
    return;
  }
  file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
  if (!file.commit()) qWarning("Could not save the available update state file");
}

bool UpdateBridge::loadAvailable() {
  const QString path = availableStatePath();
  if (path.isEmpty() || !QFileInfo::exists(path)) return false;
  QJsonObject obj;
  {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
      clearAvailable();
      return false;
    }
    obj = doc.object();
  }
  const QString version = QString::fromStdString(
      rancha::normalizedVersion(obj.value(QStringLiteral("version")).toString().toStdString()));
  if (!rancha::isValidVersion(version.toStdString()) ||
      rancha::compareVersions(version.toStdString(), currentVersion().toStdString()) <= 0) {
    clearAvailable();
    return false;
  }
  latestVersion_ = version;
  latestTag_ = obj.value(QStringLiteral("tag")).toString();
  if (latestTag_.isEmpty()) latestTag_ = QStringLiteral("v") + latestVersion_;
  latestName_ = obj.value(QStringLiteral("name")).toString();
  releaseNotes_ = obj.value(QStringLiteral("notes")).toString();
  releaseUrl_ = obj.value(QStringLiteral("url")).toString();
  asset_ = {};
  asset_.name = obj.value(QStringLiteral("assetName")).toString().toStdString();
  asset_.url = obj.value(QStringLiteral("assetUrl")).toString().toStdString();
  const qint64 size = obj.value(QStringLiteral("assetSize")).toVariant().toLongLong();
  asset_.size = size > 0 ? static_cast<std::uint64_t>(size) : 0;
  asset_.digest = obj.value(QStringLiteral("assetDigest")).toString().toStdString();
  haveAsset_ = !asset_.url.empty();
  updateAvailable_ = true;
  errorMessage_.clear();
  status_ = QStringLiteral("available");
  syncAvailableDownloadState();
  return true;
}

void UpdateBridge::clearLatest() {
  notified_ = false;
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
  return AppInstall::isLinuxInstalledCopy();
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

  // No usable state: keep partial downloads so the next run can resume them (never touch the backup).
  if (!statePath.isEmpty()) QFile::remove(statePath);
  clearPending();
  if (QFileInfo::exists(defaultBackupPath())) backupPath_ = defaultBackupPath();
  // A release found by an earlier check (manual or automatic) is remembered across restarts.
  loadAvailable();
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
  if (launchCheckStarted_) return;
  launchCheckStarted_ = true;
  if (!supportsUpdates_ || backupCopy_ || checking_ || downloading_ || installing_ || updateReady_) return;
  // A newer release is already known (the user was told on an earlier run): always look again when the
  // app opens, even with automatic checks off, so a release published in the meantime is not missed and
  // the newest one is what gets downloaded. If the check fails, the known update stays available.
  if (hasKnownUpdate()) {
    startCheck();
    return;
  }
  if (!autoCheckEnabled()) return;
  const QString installed = currentVersion();
  const qint64 last = lastCheckTime();
  const bool due = last == 0 || lastCheckVersion() != installed ||
                   QDateTime::currentMSecsSinceEpoch() - last >= kDayMs;
  if (due) startCheck();
}

void UpdateBridge::checkNow() {
  if (!supportsUpdates_ || backupCopy_ || checking_ || downloading_ || installing_ || updateReady_) return;
  startCheck();
}

void UpdateBridge::showUpdateDialog() {
  if (!updateAvailable_ && !downloading_ && !installing_ && !updateReady_) return;
  emit updateDialogRequested();
}

void UpdateBridge::startCheck() {
  if (!supportsUpdates_ || checking_ || downloading_ || installing_ || updateReady_ || backupCopy_) return;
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
  // Drop pooled sockets so a network/VPN change cannot leave the check reusing a dead connection.
  network_->clearConnectionCache();
  reply_ = network_->get(request);
  QNetworkReply* reply = reply_;
  connect(reply, &QNetworkReply::finished, this, [this, reply] { handleReply(reply); });
}

void UpdateBridge::handleReply(QNetworkReply* reply) {
  const auto finishFailed = [this, reply] {
    if (reply_ == reply) reply_ = nullptr;
    reply->deleteLater();
    checking_ = false;
    lastAttemptMs_ = QDateTime::currentMSecsSinceEpoch();
    if (hasKnownUpdate()) {
      // Offline or a temporary GitHub error: keep the update we already know about and show its notice
      // again on this launch instead of forgetting it.
      errorMessage_.clear();
      status_ = QStringLiteral("available");
      const bool notify = !notified_;
      notified_ = true;
      emit changed();
      if (notify) emit updateFound();
      return;
    }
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
    clearAvailable();
    updateAvailable_ = false;
    errorMessage_.clear();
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

  // A newer release replaces any partial download of an older version.
  pruneUpdateWorkspace(latestVersion_, haveAsset_ ? QString::fromStdString(asset_.name) : QString());
  syncAvailableDownloadState();
  saveAvailable();
  saveCheckResult(now, current);
  errorMessage_.clear();
  status_ = QStringLiteral("available");
  notified_ = true;
  emit changed();
  emit updateFound();
}

void UpdateBridge::syncAvailableDownloadState() {
  downloadVersion_.clear();
  downloadPath_.clear();
  receivedBytes_ = 0;
  totalBytes_ = asset_.size > 0 ? static_cast<qint64>(asset_.size) : 0;
  downloadProgress_ = 0.0;
  bytesPerSecond_ = 0;
  etaSeconds_ = -1;
  retrying_ = false;
  retrySecondsLeft_ = 0;
  retryCount_ = 0;
  activeElapsedMs_ = 0;
  speedBaseBytes_ = 0;
  attemptTimer_.invalidate();
  if (!haveAsset_) return;
  const QString version = QString::fromStdString(rancha::normalizedVersion(latestVersion_.toStdString()));
  const QString updates = updatesDir();
  if (version.isEmpty() || updates.isEmpty() || !rancha::isSafeAssetFileName(asset_.name)) return;
  const QString fileName = QString::fromStdString(asset_.name);
  const QString path = QDir(QDir(updates).filePath(version)).filePath(fileName);
  if (!QFileInfo::exists(path)) return;
  qint64 size = QFileInfo(path).size();
  if (size <= 0 || (totalBytes_ > 0 && size > totalBytes_)) {
    QFile::remove(path);
    return;
  }
  downloadVersion_ = version;
  downloadPath_ = path;
  receivedBytes_ = size;
  speedBaseBytes_ = size;
  downloadProgress_ =
      totalBytes_ > 0 ? std::clamp(static_cast<double>(size) / static_cast<double>(totalBytes_), 0.0, 1.0) : 0.0;
}

void UpdateBridge::openReleasesPage() const {
  QDesktopServices::openUrl(QUrl(QString::fromLatin1(kReleasesPageUrl)));
}

void UpdateBridge::closeDownloadFile() {
  if (downloadFile_) {
    downloadFile_->close();
    downloadFile_->deleteLater();
    downloadFile_ = nullptr;
  }
}

void UpdateBridge::updateTransferStats() {
  const qint64 activeMs = activeElapsedMs_ + (attemptTimer_.isValid() ? attemptTimer_.elapsed() : 0);
  const qint64 transferred = receivedBytes_ - speedBaseBytes_;
  if (activeMs >= 100 && transferred > 0) {
    bytesPerSecond_ = transferred * 1000 / activeMs;
    const qint64 remaining = totalBytes_ - receivedBytes_;
    etaSeconds_ = remaining <= 0 ? 0 : (bytesPerSecond_ > 0 ? (remaining + bytesPerSecond_ - 1) / bytesPerSecond_ : -1);
  } else {
    bytesPerSecond_ = 0;
    etaSeconds_ = -1;
  }
}

void UpdateBridge::pruneUpdateWorkspace(const QString& keepVersion, const QString& keepFile) {
  const QString updates = updatesDir();
  if (updates.isEmpty()) return;
  const QDir root(updates);
  if (!root.exists()) return;
  const QFileInfoList entries = root.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
  std::string fsError;
  for (const QFileInfo& info : entries) {
    if (info.fileName() == QLatin1String("state.json") || info.fileName() == QLatin1String("available.json")) continue;
    if (info.isDir() && info.fileName() == keepVersion && !keepVersion.isEmpty()) {
      if (!keepFile.isEmpty()) {
        const QDir versionDir(info.absoluteFilePath());
        const QFileInfoList files = versionDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
        for (const QFileInfo& file : files)
          if (file.fileName() != keepFile) rancha::removePathRecursive(toFsPath(file.absoluteFilePath()), &fsError);
      }
      continue;
    }
    rancha::removePathRecursive(toFsPath(info.absoluteFilePath()), &fsError);
  }
}

void UpdateBridge::failDownload(const QString& message, bool emitFailure, bool discardPartial) {
  const bool wasActive = downloading_ || installing_;
  const qint64 knownTotal = asset_.size > 0 ? static_cast<qint64>(asset_.size) : totalBytes_;
  closeDownloadFile();
  startTimeout_.stop();
  retryTimer_.stop();
  if (discardPartial && !downloadPath_.isEmpty()) QFile::remove(downloadPath_);
  errorMessage_ = message.isEmpty() ? QStringLiteral("The update could not be completed.") : message;
  downloading_ = false;
  installing_ = false;
  retrying_ = false;
  retrySecondsLeft_ = 0;
  retryCount_ = 0;
  status_ = QStringLiteral("failed");
  const qint64 keptSize =
      (!discardPartial && !downloadPath_.isEmpty() && QFileInfo::exists(downloadPath_))
          ? QFileInfo(downloadPath_).size()
          : 0;
  if (wasActive && keptSize > 0) {
    receivedBytes_ = keptSize;
    totalBytes_ = knownTotal;
    downloadProgress_ = totalBytes_ > 0
                            ? std::clamp(static_cast<double>(keptSize) / static_cast<double>(totalBytes_), 0.0, 1.0)
                            : 0.0;
  } else {
    receivedBytes_ = 0;
    totalBytes_ = knownTotal;
    downloadProgress_ = 0.0;
  }
  bytesPerSecond_ = 0;
  etaSeconds_ = -1;
  cancelRequested_ = false;
  attemptTimer_.invalidate();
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
  const QString fileName = QString::fromStdString(asset_.name);
  // Keep a partial download only for this exact release; anything older is discarded.
  pruneUpdateWorkspace(version, fileName);
  const QString versionDir = QDir(updates).filePath(version);
  if (!QDir().mkpath(versionDir)) {
    failDownload(QStringLiteral("Could not create the update folder."), true);
    return;
  }
  downloadVersion_ = version;
  downloadPath_ = QDir(versionDir).filePath(fileName);

  qint64 existing = QFileInfo::exists(downloadPath_) ? QFileInfo(downloadPath_).size() : 0;
  if (existing > 0 && asset_.size > 0 && existing > static_cast<qint64>(asset_.size)) {
    QFile::remove(downloadPath_);
    existing = 0;
  }
  if (existing > 0 && asset_.size > 0 && existing == static_cast<qint64>(asset_.size)) {
    // A previous run already finished the bytes; verify and install instead of downloading again.
    if (verifyDownloadedFile(nullptr)) {
      errorMessage_.clear();
      downloading_ = false;
      installing_ = true;
      status_ = QStringLiteral("installing");
      receivedBytes_ = existing;
      totalBytes_ = existing;
      downloadProgress_ = 1.0;
      bytesPerSecond_ = 0;
      etaSeconds_ = 0;
      emit changed();
      beginInstall();
      return;
    }
    QFile::remove(downloadPath_);
    existing = 0;
  }

  errorMessage_.clear();
  downloadError_.clear();
  cancelRequested_ = false;
  retrying_ = false;
  retryTimer_.stop();
  startTimeout_.stop();
  retryCount_ = 0;
  retrySecondsLeft_ = 0;
  responseReady_ = false;
  attemptTimedOut_ = false;
  baseOffset_ = existing;
  attemptWritten_ = 0;
  receivedBytes_ = existing;
  totalBytes_ = asset_.size > 0 ? static_cast<qint64>(asset_.size) : 0;
  downloadProgress_ = totalBytes_ > 0
                          ? std::clamp(static_cast<double>(existing) / static_cast<double>(totalBytes_), 0.0, 1.0)
                          : 0.0;
  speedBaseBytes_ = existing;
  activeElapsedMs_ = 0;
  bytesPerSecond_ = 0;
  etaSeconds_ = -1;
  attemptTimer_.invalidate();
  progressEmitTimer_.restart();
  downloading_ = true;
  status_ = QStringLiteral("downloading");
  emit changed();
  startAttempt();
}

void UpdateBridge::startAttempt() {
  if (!downloading_ || cancelRequested_ || updateReady_) return;
  const QString version = downloadVersion_;
  const QString updates = updatesDir();
  if (version.isEmpty() || updates.isEmpty() || downloadPath_.isEmpty()) {
    failDownload(QStringLiteral("Could not save the downloaded update."), true);
    return;
  }
  QDir().mkpath(QDir(updates).filePath(version));
  qint64 existing = QFileInfo::exists(downloadPath_) ? QFileInfo(downloadPath_).size() : 0;
  if (existing > 0 && asset_.size > 0 && existing >= static_cast<qint64>(asset_.size)) {
    QFile::remove(downloadPath_);
    existing = 0;
  }
  closeDownloadFile();
  downloadFile_ = new QFile(downloadPath_, this);
  bool opened = false;
  if (existing > 0) {
    opened = downloadFile_->open(QIODevice::ReadWrite);
    if (opened) opened = downloadFile_->seek(existing);
  } else {
    opened = downloadFile_->open(QIODevice::WriteOnly | QIODevice::Truncate);
  }
  if (!opened) {
    closeDownloadFile();
    failDownload(QStringLiteral("Could not save the downloaded update."), true);
    return;
  }
  downloadError_.clear();
  responseReady_ = false;
  attemptTimedOut_ = false;
  baseOffset_ = existing;
  attemptWritten_ = 0;
  receivedBytes_ = existing;
  if (asset_.size > 0) totalBytes_ = static_cast<qint64>(asset_.size);
  downloadProgress_ = totalBytes_ > 0
                          ? std::clamp(static_cast<double>(existing) / static_cast<double>(totalBytes_), 0.0, 1.0)
                          : 0.0;
  attemptTimer_.start();
  updateTransferStats();
  progressEmitTimer_.restart();
  emit changed();

  const QUrl url(QString::fromStdString(asset_.url));
  QNetworkRequest request(url);
  request.setRawHeader("Accept", "application/octet-stream");
  request.setRawHeader("Accept-Encoding", "identity");
  request.setRawHeader("User-Agent", "Rancha/" + currentVersion().toLatin1());
  if (existing > 0)
    request.setRawHeader("Range", QByteArray("bytes=") + QByteArray::number(static_cast<qlonglong>(existing)) + "-");
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  request.setTransferTimeout(30000);
  // Start every attempt on a fresh connection: after a VPN or network switch Qt may still hold an
  // idle socket that looks reusable but can never deliver data, which would stall at 0% forever.
  network_->clearConnectionCache();
  QNetworkReply* reply = network_->get(request);
  downloadReply_ = reply;
  startTimeout_.start();

  connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply] {
    if (downloadReply_ == reply) setupDownloadResponse(reply);
  });
  connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
    if (downloadReply_ != reply || !downloadFile_) return;
    if (!responseReady_) setupDownloadResponse(reply);
    if (!responseReady_ || !downloadFile_) {
      reply->readAll();  // ignore redirect/error body
      return;
    }
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    startTimeout_.stop();
    if (downloadFile_->write(chunk) != chunk.size()) {
      downloadError_ = QStringLiteral("Could not save the downloaded update.");
      reply->abort();
      return;
    }
    attemptWritten_ += chunk.size();
    receivedBytes_ = baseOffset_ + attemptWritten_;
    if (totalBytes_ <= 0 && asset_.size > 0) totalBytes_ = static_cast<qint64>(asset_.size);
    if (totalBytes_ > 0)
      downloadProgress_ = std::clamp(static_cast<double>(receivedBytes_) / static_cast<double>(totalBytes_), 0.0, 1.0);
    updateTransferStats();
    const bool complete = totalBytes_ > 0 && receivedBytes_ >= totalBytes_;
    if (!progressEmitTimer_.isValid() || progressEmitTimer_.elapsed() >= 120 || complete) {
      progressEmitTimer_.restart();
      emit changed();
    }
  });
  connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64 total) {
    if (downloadReply_ != reply) return;
    handleDownloadProgress(received, total);
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply] { handleDownloadFinished(reply); });
}

void UpdateBridge::setupDownloadResponse(QNetworkReply* reply) {
  if (!reply || downloadReply_ != reply || responseReady_ || !downloadFile_) return;
  const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (http == 0 || (http >= 300 && http < 400)) return;  // redirects finish internally
  if (http == 206) {
    qint64 start = -1;
    qint64 fullTotal = 0;
    const QByteArray range = reply->rawHeader("Content-Range");
    const QList<QByteArray> parts = range.split(' ');
    if (parts.size() >= 2) {
      const QByteArray span = parts.at(1);
      const QList<QByteArray> slash = span.split('/');
      const QList<QByteArray> dash = slash.value(0).split('-');
      start = dash.value(0).trimmed().toLongLong();
      const QByteArray totalPart = slash.value(1).trimmed();
      if (totalPart != "*") fullTotal = totalPart.toLongLong();
    }
    if (start >= 0 && start != baseOffset_) {
      downloadError_ = QStringLiteral("The download server returned an unexpected range.");
      reply->abort();
      return;
    }
    responseReady_ = true;
    if (fullTotal > 0) totalBytes_ = fullTotal;
    else if (asset_.size > 0) totalBytes_ = static_cast<qint64>(asset_.size);
    else {
      const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
      if (length > 0) totalBytes_ = baseOffset_ + length;
    }
    receivedBytes_ = baseOffset_;
    downloadProgress_ = totalBytes_ > 0
                            ? std::clamp(static_cast<double>(receivedBytes_) / static_cast<double>(totalBytes_), 0.0, 1.0)
                            : 0.0;
    return;
  }
  if (http == 200) {
    responseReady_ = true;
    if (baseOffset_ > 0) {
      // The server ignored the Range header: start the file over cleanly.
      if (!downloadFile_->resize(0) || !downloadFile_->seek(0)) {
        downloadError_ = QStringLiteral("Could not save the downloaded update.");
        reply->abort();
        return;
      }
      baseOffset_ = 0;
      attemptWritten_ = 0;
      receivedBytes_ = 0;
      speedBaseBytes_ = 0;
      activeElapsedMs_ = 0;
      attemptTimer_.restart();
    }
    const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
    if (length > 0) totalBytes_ = length;
    else if (asset_.size > 0) totalBytes_ = static_cast<qint64>(asset_.size);
  }
}

void UpdateBridge::handleDownloadProgress(qint64 received, qint64 total) {
  // The file writes drive progress (accurate across resumed ranges); this only fills in the total early.
  if (total > 0 && totalBytes_ <= 0) totalBytes_ = total;
  Q_UNUSED(received);
}

void UpdateBridge::cancelDownload() {
  if (!downloading_) return;
  cancelRequested_ = true;
  retryTimer_.stop();
  startTimeout_.stop();
  if (downloadReply_) {
    downloadReply_->abort();
    return;
  }
  closeDownloadFile();
  retrying_ = false;
  retrySecondsLeft_ = 0;
  cancelRequested_ = false;
  downloading_ = false;
  installing_ = false;
  if (!downloadPath_.isEmpty() && QFileInfo::exists(downloadPath_)) {
    receivedBytes_ = QFileInfo(downloadPath_).size();
    downloadProgress_ = totalBytes_ > 0
                            ? std::clamp(static_cast<double>(receivedBytes_) / static_cast<double>(totalBytes_), 0.0, 1.0)
                            : 0.0;
  }
  bytesPerSecond_ = 0;
  etaSeconds_ = -1;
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

void UpdateBridge::scheduleDownloadRetry(const QString& reason, bool discardPartial) {
  closeDownloadFile();
  startTimeout_.stop();
  if (attemptTimer_.isValid()) {
    activeElapsedMs_ += attemptTimer_.elapsed();
    attemptTimer_.invalidate();
  }
  if (discardPartial && !downloadPath_.isEmpty()) QFile::remove(downloadPath_);
  if (!downloadPath_.isEmpty() && QFileInfo::exists(downloadPath_)) {
    const qint64 size = QFileInfo(downloadPath_).size();
    receivedBytes_ = size;
    downloadProgress_ = totalBytes_ > 0
                            ? std::clamp(static_cast<double>(size) / static_cast<double>(totalBytes_), 0.0, 1.0)
                            : 0.0;
  } else {
    receivedBytes_ = 0;
    downloadProgress_ = 0.0;
  }
  if (retryCount_ >= kRetryLimit) {
    failDownload(reason, true);
    return;
  }
  ++retryCount_;
  retrying_ = true;
  downloading_ = true;
  installing_ = false;
  retrySecondsLeft_ = kRetryDelayMs / 1000;
  errorMessage_.clear();
  updateTransferStats();
  emit changed();
  retryTimer_.start();
}

void UpdateBridge::handleDownloadFinished(QNetworkReply* reply) {
  if (downloadReply_ == reply) downloadReply_ = nullptr;
  const QNetworkReply::NetworkError netError = reply->error();
  const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const QString netErrorText = reply->errorString();
  const QString ioError = downloadError_;
  const bool wasCancel = cancelRequested_;
  const bool timedOut = attemptTimedOut_;
  reply->deleteLater();
  startTimeout_.stop();
  closeDownloadFile();
  if (attemptTimer_.isValid()) {
    activeElapsedMs_ += attemptTimer_.elapsed();
    attemptTimer_.invalidate();
  }
  const qint64 fileSize = !downloadPath_.isEmpty() && QFileInfo::exists(downloadPath_) ? QFileInfo(downloadPath_).size() : 0;
  if (fileSize > 0) receivedBytes_ = fileSize;
  cancelRequested_ = false;

  auto retryableNet = [](QNetworkReply::NetworkError error) {
    switch (error) {
      case QNetworkReply::NoError:
      case QNetworkReply::ContentNotFoundError:
      case QNetworkReply::ContentAccessDenied:
      case QNetworkReply::AuthenticationRequiredError:
      case QNetworkReply::ProtocolUnknownError:
        return false;
      case QNetworkReply::OperationCanceledError:
      case QNetworkReply::TimeoutError:
      case QNetworkReply::TemporaryNetworkFailureError:
      case QNetworkReply::NetworkSessionFailedError:
      case QNetworkReply::ProxyTimeoutError:
        return true;
      default:
        return true;
    }
  };
  auto retryableHttp = [](int code) {
    return code == 0 || code == 408 || code == 429 || (code >= 500 && code < 600);
  };

  if (wasCancel) {
    retrying_ = false;
    retryTimer_.stop();
    retrySecondsLeft_ = 0;
    retryCount_ = 0;
    downloading_ = false;
    installing_ = false;
    if (fileSize > 0) {
      receivedBytes_ = fileSize;
      downloadProgress_ = totalBytes_ > 0
                              ? std::clamp(static_cast<double>(fileSize) / static_cast<double>(totalBytes_), 0.0, 1.0)
                              : 0.0;
    }
    bytesPerSecond_ = 0;
    etaSeconds_ = -1;
    errorMessage_.clear();
    status_ = updateAvailable_ ? QStringLiteral("available") : QStringLiteral("idle");
    emit changed();
    return;
  }

  updateTransferStats();

  if (!ioError.isEmpty()) {
    failDownload(ioError, true);
    return;
  }
  if (http == 416) {
    scheduleDownloadRetry(QStringLiteral("Could not resume the update download. Retrying from the start."), true);
    return;
  }
  if (http == 206 && !responseReady_) {
    // setupDownloadResponse aborted on a bad range.
    scheduleDownloadRetry(QStringLiteral("The download server returned an unexpected range."), false);
    return;
  }
  if (netError != QNetworkReply::NoError) {
    if (timedOut || retryableNet(netError)) {
      QString detail;
      if (timedOut) {
        detail = QStringLiteral("the connection did not start in time");
      } else if (netError == QNetworkReply::OperationCanceledError) {
        // Qt reports its transfer-timeout abort as OperationCanceledError; the user did not cancel.
        detail = QStringLiteral("the connection stalled or timed out");
      } else {
        detail = netErrorText.isEmpty() ? QStringLiteral("the connection was interrupted") : netErrorText;
      }
      scheduleDownloadRetry(QStringLiteral("Could not download the update: %1").arg(detail), false);
      return;
    }
    if (http >= 400)
      failDownload(QStringLiteral("Could not download the update (HTTP %1).").arg(http), true);
    else
      failDownload(QStringLiteral("Could not download the update: %1").arg(netErrorText), true);
    return;
  }
  if (http < 200 || http >= 300) {
    if (retryableHttp(http)) {
      scheduleDownloadRetry(QStringLiteral("Could not download the update (HTTP %1).").arg(http), false);
      return;
    }
    failDownload(QStringLiteral("Could not download the update (HTTP %1).").arg(http), true);
    return;
  }
  if (totalBytes_ > 0 && fileSize < totalBytes_) {
    scheduleDownloadRetry(QStringLiteral("The connection ended before the download finished."), false);
    return;
  }
  if (fileSize <= 0) {
    scheduleDownloadRetry(QStringLiteral("The update download did not start."), false);
    return;
  }

  QString verifyError;
  if (!verifyDownloadedFile(&verifyError)) {
    const QString message = verifyError;
    const bool incomplete = message.contains(QLatin1String("incomplete"));
    if (incomplete) {
      scheduleDownloadRetry(message, false);
    } else {
      failDownload(message, true, true);  // corrupted or wrong file: discard it
    }
    return;
  }
  retrying_ = false;
  retryTimer_.stop();
  retrySecondsLeft_ = 0;
  retryCount_ = 0;
  const qint64 size = QFileInfo(downloadPath_).size();
  receivedBytes_ = size;
  if (totalBytes_ <= 0) totalBytes_ = size;
  downloadProgress_ = 1.0;
  bytesPerSecond_ = 0;
  etaSeconds_ = 0;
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
    SingleInstance::releaseForHandoff();
    if (!AppInstall::launchDetached(target, QFileInfo(target).absolutePath())) {
      SingleInstance::reclaimAfterFailedHandoff();
      errorMessage_ = QStringLiteral("Could not restart Rancha. Please start it again manually.");
      emit changed();
      return;
    }
    quitAppForUpdate();
  }
#endif
}
