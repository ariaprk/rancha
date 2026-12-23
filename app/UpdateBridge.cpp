#include "UpdateBridge.h"

#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QVector>

#include <algorithm>
#include "SettingsAccess.h"
#include "rancha/settings.h"
#include "rancha/version.h"

namespace {

constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
constexpr char kReleasesUrl[] = "https://api.github.com/repos/ariaprk/rancha/releases?per_page=30";
constexpr char kDownloadPageUrl[] = "https://github.com/ariaprk/rancha";
constexpr char kReleasesPageUrl[] = "https://github.com/ariaprk/rancha/releases";

// ---- version numbers (SemVer: v2.0.0, 2.0.0-beta.1, ...) ----

struct Version {
  QVector<int> core;
  QStringList pre;
  bool hasPre = false;
  bool valid = false;
};

QString stripV(QString text) {
  text = text.trimmed();
  if (text.startsWith('v') || text.startsWith('V')) text.remove(0, 1);
  return text;
}

Version parseVersion(QString text) {
  Version out;
  text = stripV(text);
  const int plus = text.indexOf('+');
  if (plus >= 0) text.truncate(plus);  // build metadata does not take part in comparing
  const int dash = text.indexOf('-');
  if (dash >= 0) {
    const QString pre = text.mid(dash + 1);
    text.truncate(dash);
    if (pre.isEmpty()) return out;
    out.pre = pre.split('.');
    out.hasPre = true;
  }
  const QStringList parts = text.split('.');
  if (parts.isEmpty() || text.isEmpty()) return out;
  for (const QString& p : parts) {
    bool ok = false;
    const int n = p.toInt(&ok);
    if (!ok || n < 0) return out;
    out.core.push_back(n);
  }
  out.valid = true;
  return out;
}

int comparePre(const QStringList& a, const QStringList& b) {
  const int n = std::min(a.size(), b.size());
  for (int i = 0; i < n; ++i) {
    bool aNum = false, bNum = false;
    const int an = a[i].toInt(&aNum), bn = b[i].toInt(&bNum);
    if (aNum && bNum) {
      if (an != bn) return an < bn ? -1 : 1;
    } else if (aNum != bNum) {
      return aNum ? -1 : 1;  // numeric identifiers sort lower than words
    } else if (a[i] != b[i]) {
      return a[i] < b[i] ? -1 : 1;
    }
  }
  if (a.size() == b.size()) return 0;
  return a.size() < b.size() ? -1 : 1;
}

// <0: a older than b, 0: same, >0: a newer than b
int compareVersions(const Version& a, const Version& b) {
  const int n = std::max(a.core.size(), b.core.size());
  for (int i = 0; i < n; ++i) {
    const int av = i < a.core.size() ? a.core[i] : 0;
    const int bv = i < b.core.size() ? b.core[i] : 0;
    if (av != bv) return av < bv ? -1 : 1;
  }
  if (a.hasPre != b.hasPre) return a.hasPre ? -1 : 1;  // a pre-release comes before the stable release
  if (!a.hasPre) return 0;
  return comparePre(a.pre, b.pre);
}

}  // namespace

UpdateBridge::UpdateBridge(QObject* parent) : QObject(parent), network_(new QNetworkAccessManager(this)) {
  periodic_.setInterval(15 * 60 * 1000);  // checks every 15 min whether 24 hours have passed since the last check
  connect(&periodic_, &QTimer::timeout, this, [this] {
    if (!autoCheckEnabled() || checking_) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastAttemptMs_ != 0 && now - lastAttemptMs_ < kDayMs) return;
    const qint64 last = lastCheckTime();
    if (last == 0 || lastCheckVersion() != currentVersion() || now - last >= kDayMs) checkNow();
  });
  periodic_.start();
  // After the window has had a moment to show, check if this launch should look for updates.
  QTimer::singleShot(1500, this, [this] { checkOnLaunch(); });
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

QString UpdateBridge::pendingVersion() const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  return store ? QString::fromStdString(store->get().updatePendingVersion) : QString();
}

void UpdateBridge::savePendingVersion(const QString& version) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{"updatePendingVersion", version.toStdString()}});
  } catch (const std::exception& error) {
    qWarning("Could not save the pending update version: %s", error.what());
  }
}

void UpdateBridge::saveCheckResult(qint64 ms, const QString& installed, const QString& pending) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{"updateLastCheck", static_cast<long long>(ms)},
                                 {"updateLastCheckVersion", installed.toStdString()},
                                 {"updatePendingVersion", pending.toStdString()}});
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
}

void UpdateBridge::checkOnLaunch() {
  if (checking_) return;
  const QString installed = currentVersion();
  const QString pending = pendingVersion();
  bool knownUpdate = false;
  if (!pending.isEmpty()) {
    // A remembered newer release forces a check on every start, regardless of automatic checks and the
    // 24-hour interval, until a successful check sees that the installed version has caught up.
    const Version remembered = parseVersion(pending);
    const Version current = parseVersion(installed);
    if (!(current.valid && remembered.valid && compareVersions(remembered, current) > 0))
      savePendingVersion(QString());  // the user installed the remembered release
    knownUpdate = true;
  }
  bool due = knownUpdate;
  if (!due && autoCheckEnabled()) {
    const qint64 last = lastCheckTime();
    due = last == 0 || lastCheckVersion() != installed ||
          QDateTime::currentMSecsSinceEpoch() - last >= kDayMs;
  }
  if (due) checkNow();
}

void UpdateBridge::checkNow() {
  if (checking_) return;
  checking_ = true;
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
    lastAttemptMs_ = QDateTime::currentMSecsSinceEpoch();
    // A newer release may exist that we do not know of, so never keep showing stale release details.
    // The remembered pending version is left alone: the next start checks again.
    clearLatest();
    updateAvailable_ = false;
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

  const Version current = parseVersion(currentVersion());
  if (!current.valid) {
    finishFailed();
    return;
  }
  QJsonObject bestRelease;
  Version best;
  bool haveBest = false;
  for (const QJsonValue& value : doc.array()) {
    const QJsonObject release = value.toObject();
    if (release.value(QStringLiteral("draft")).toBool()) continue;
    // Only normal (stable) releases count; pre-releases are never offered as an update.
    if (release.value(QStringLiteral("prerelease")).toBool()) continue;
    const Version candidate = parseVersion(release.value(QStringLiteral("tag_name")).toString());
    if (!candidate.valid) continue;
    if (!haveBest || compareVersions(candidate, best) > 0) {
      best = candidate;
      bestRelease = release;
      haveBest = true;
    }
  }

  if (reply_ == reply) reply_ = nullptr;
  reply->deleteLater();
  checking_ = false;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  lastAttemptMs_ = now;

  if (!haveBest) {
    // No suitable release in the list: nothing newer to offer.
    clearLatest();
    updateAvailable_ = false;
    status_ = QStringLiteral("upToDate");
    saveCheckResult(now, currentVersion(), QString());
    emit changed();
    return;
  }

  const bool newer = compareVersions(best, current) > 0;
  if (newer) {
    latestTag_ = bestRelease.value(QStringLiteral("tag_name")).toString();
    latestVersion_ = stripV(latestTag_);
    latestName_ = bestRelease.value(QStringLiteral("name")).toString();
    releaseUrl_ = bestRelease.value(QStringLiteral("html_url")).toString();
    releaseNotes_ = bestRelease.value(QStringLiteral("body")).toString();
    updateAvailable_ = true;
    status_ = QStringLiteral("available");
    saveCheckResult(now, currentVersion(), latestVersion_);
    emit changed();
    emit updateFound();
  } else {
    clearLatest();
    updateAvailable_ = false;
    status_ = QStringLiteral("upToDate");
    saveCheckResult(now, currentVersion(), QString());
    emit changed();
  }
}

void UpdateBridge::openDownloadPage() const { QDesktopServices::openUrl(QUrl(QString::fromLatin1(kDownloadPageUrl))); }

void UpdateBridge::openReleasesPage() const { QDesktopServices::openUrl(QUrl(QString::fromLatin1(kReleasesPageUrl))); }
