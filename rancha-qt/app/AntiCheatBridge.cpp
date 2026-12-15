#include "AntiCheatBridge.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStringList>
#include <QUrl>

#include <memory>

#include "rancha/data_paths.h"

namespace {

constexpr int kTimeoutMs = 30000;

QString cachePath() {
  const std::u8string s = rancha::dataPaths().antiCheatCache().u8string();
  return QString::fromUtf8(reinterpret_cast<const char*>(s.data()), static_cast<qsizetype>(s.size()));
}

// Only GitHub's raw file host, over https, may answer (a redirect elsewhere is refused).
bool allowedUrl(const QUrl& url) {
  return url.scheme() == QStringLiteral("https") && url.host() == QStringLiteral("raw.githubusercontent.com");
}

}  // namespace

AntiCheatBridge::AntiCheatBridge(QObject* parent) : QObject(parent) {}

void AntiCheatBridge::loadCache() {
  loaded_ = true;
  QFile file(cachePath());
  if (file.size() > rancha::kAntiCheatMaxBytes || !file.open(QIODevice::ReadOnly)) return;
  const QByteArray data = file.read(rancha::kAntiCheatMaxBytes);
  list_ = rancha::parseAntiCheatList(std::string(data.constData(), static_cast<size_t>(data.size())));
}

bool AntiCheatBridge::cacheIsOld() const {
  const QFileInfo info(cachePath());
  if (!info.exists()) return true;
  return info.lastModified().daysTo(QDateTime::currentDateTime()) >= rancha::kAntiCheatMaxAgeDays;
}

std::optional<rancha::AntiCheatEntry> AntiCheatBridge::find(const std::string& name, const std::string& steamId) {
  if (!loaded_) loadCache();
  return rancha::findAntiCheat(list_, name, steamId);
}

QVariantMap AntiCheatBridge::lookup(const QString& name, const QString& steamId) {
  if (!loaded_) loadCache();
  // One automatic download per run, and only when the cache is missing or old.
  if (!triedRefresh_ && !loading_ && cacheIsOld()) refresh();
  const auto hit = rancha::findAntiCheat(list_, name.toStdString(), steamId.toStdString());
  if (!hit) return {};
  QStringList cheats;
  for (const auto& c : hit->antiCheats) cheats << QString::fromStdString(c);
  QVariantMap out;
  out.insert(QStringLiteral("name"), QString::fromStdString(hit->name));
  out.insert(QStringLiteral("status"), QString::fromStdString(hit->status));
  out.insert(QStringLiteral("antiCheats"), cheats);
  out.insert(QStringLiteral("blocks"), rancha::antiCheatBlocks(hit->status));
  if (!hit->slug.empty())
    out.insert(QStringLiteral("url"), QStringLiteral("https://areweanticheatyet.com/game/") +
                                          QString::fromStdString(hit->slug));
  return out;
}

void AntiCheatBridge::refresh() {
  if (loading_) return;
  triedRefresh_ = true;
  loading_ = true;
  error_.clear();
  emit changed();

  QNetworkRequest net{QUrl(QString::fromUtf8(rancha::kAntiCheatUrl))};
  net.setTransferTimeout(kTimeoutMs);
  net.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));  // generic: nothing about the user
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  QNetworkReply* reply = network_.get(net);
  auto data = std::make_shared<QByteArray>();
  connect(reply, &QNetworkReply::redirected, this, [reply](const QUrl& next) {
    if (allowedUrl(next)) {
      emit reply->redirectAllowed();
    } else {
      reply->setProperty("blocked", true);
      reply->abort();
    }
  });
  connect(reply, &QIODevice::readyRead, this, [reply, data] {
    data->append(reply->readAll());
    if (data->size() > rancha::kAntiCheatMaxBytes) {
      reply->setProperty("tooBig", true);
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, data] {
    reply->deleteLater();
    loading_ = false;
    if (reply->property("tooBig").toBool()) {
      error_ = QStringLiteral("AreWeAntiCheatYet sent too much.");
    } else if (reply->property("blocked").toBool()) {
      error_ = QStringLiteral("AreWeAntiCheatYet sent Rancha somewhere else.");
    } else if (reply->error() != QNetworkReply::NoError) {
      error_ = QStringLiteral("Could not reach AreWeAntiCheatYet.");
    } else {
      data->append(reply->readAll());
      auto parsed = rancha::parseAntiCheatList(std::string(data->constData(), static_cast<size_t>(data->size())));
      if (parsed.empty()) {
        error_ = QStringLiteral("AreWeAntiCheatYet sent a list Rancha can't read.");  // the old cache stays
      } else {
        list_ = std::move(parsed);
        loaded_ = true;
        const QString path = cachePath();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
          file.write(*data);
          file.commit();
        }
        ++revision_;
      }
    }
    emit changed();
  });
}
