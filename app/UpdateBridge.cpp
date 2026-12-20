#include "UpdateBridge.h"

#include <QCoreApplication>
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
const char* kReleasesUrl = "https://api.github.com/repos/ariaprk/rancha/releases?per_page=30";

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
    const qint64 last = lastCheckTime();
    if (last == 0 || QDateTime::currentMSecsSinceEpoch() - last >= kDayMs) checkNow();
  });
  periodic_.start();
  // On every start: check once (when automatic checks are on), after the window has had a moment to show.
  QTimer::singleShot(1500, this, [this] {
    if (autoCheckEnabled() && !checking_) checkNow();
  });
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

void UpdateBridge::saveLastCheck(qint64 ms) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{"updateLastCheck", static_cast<long long>(ms)}});
  } catch (const std::exception& error) {
    qWarning("Could not save the update check time: %s", error.what());
  }
}

void UpdateBridge::setStatus(const QString& status) {
  if (status_ == status) return;
  status_ = status;
  emit changed();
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
    updateAvailable_ = false;
    saveLastCheck(QDateTime::currentMSecsSinceEpoch());
    status_ = QStringLiteral("failed");
    emit changed();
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
    const bool preRelease = release.value(QStringLiteral("prerelease")).toBool();
    if (preRelease && !current.hasPre) continue;  // stable builds are only offered stable releases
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
  saveLastCheck(QDateTime::currentMSecsSinceEpoch());

  if (!haveBest) {
    // No suitable release in the list: nothing newer to offer.
    updateAvailable_ = false;
    status_ = QStringLiteral("upToDate");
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
    emit changed();
    emit updateFound();
  } else {
    latestTag_.clear();
    latestVersion_.clear();
    latestName_.clear();
    releaseUrl_.clear();
    releaseNotes_.clear();
    updateAvailable_ = false;
    status_ = QStringLiteral("upToDate");
    emit changed();
  }
}

void UpdateBridge::openReleasePage() const {
  const QUrl url = releaseUrl_.isEmpty() ? QUrl(QStringLiteral("https://github.com/ariaprk/rancha/releases/latest"))
                                         : QUrl(releaseUrl_);
  QDesktopServices::openUrl(url);
}
