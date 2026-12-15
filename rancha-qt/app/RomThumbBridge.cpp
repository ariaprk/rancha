#include "RomThumbBridge.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <string>

#include "rancha/retroarch_systems.h"

namespace {

constexpr int kTimeoutMs = 30000;
constexpr std::size_t kMaxTries = 12;  // a name that matches nothing stops here, not after every console

bool allowedUrl(const QUrl& url) {
  return url.scheme() == QStringLiteral("https") && url.host() == QString::fromLatin1(rancha::kRomThumbHost);
}

std::vector<rancha::RomThumb> candidatesFor(const QString& core, const QString& romPath, const QString& kind) {
  std::vector<rancha::RomThumb> out;
  const std::string rom = romPath.toStdString();
  for (const std::string& system : rancha::systemsOfCore(core.toStdString()))
    for (auto& c : rancha::romThumbCandidates(system, rom))
      if (kind == QLatin1String(rancha::romThumbKindId(c.kind)) && out.size() < kMaxTries) out.push_back(std::move(c));
  return out;
}

}  // namespace

struct RomThumbBridge::Job {
  int ticket = 0;
  std::vector<rancha::RomThumb> candidates;
  std::size_t next = 0;
};

RomThumbBridge::RomThumbBridge(QObject* parent) : QObject(parent) {}

RomThumbBridge::~RomThumbBridge() {
  for (const QString& path : tempPictures_) QFile::remove(path);
}

bool RomThumbBridge::available(const QString& core) const {
  for (const std::string& system : rancha::systemsOfCore(core.toStdString()))
    if (!rancha::romThumbRepos(system).empty()) return true;
  return false;
}

int RomThumbBridge::find(const QString& core, const QString& romPath, const QString& kind) {
  auto job = std::make_shared<Job>();
  job->ticket = ++nextTicket_;
  job->candidates = candidatesFor(core, romPath.trimmed(), kind);
  // Always answer on the next turn of the event loop, so the ticket is known before the answer arrives.
  QTimer::singleShot(0, this, [this, job] { tryNext(job); });
  return job->ticket;
}

void RomThumbBridge::tryNext(std::shared_ptr<Job> job) {
  if (job->next >= job->candidates.size()) {
    emit found(job->ticket, {},
               job->candidates.empty() ? QStringLiteral("libretro-thumbnails has no pictures for this console.")
                                       : QStringLiteral("libretro-thumbnails has no picture with this ROM's name."));
    return;
  }
  const rancha::RomThumb& thumb = job->candidates[job->next++];
  const QUrl url(QString::fromStdString(thumb.url), QUrl::StrictMode);
  if (!url.isValid() || !allowedUrl(url)) return tryNext(job);

  QNetworkRequest net{url};
  net.setTransferTimeout(kTimeoutMs);
  net.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));  // generic: nothing about the user
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  QNetworkReply* reply = network_.get(net);
  connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& next) {
    if (allowedUrl(next)) {
      emit reply->redirectAllowed();
    } else {
      reply->setProperty("blocked", true);
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64 total) {
    const auto limit = static_cast<qint64>(rancha::kMaxRomThumbBytes);
    if (received > limit || total > limit) {
      reply->setProperty("tooBig", true);
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, job] {
    reply->deleteLater();
    const auto fail = [this, job](const QString& error) { emit found(job->ticket, {}, error); };
    if (reply->property("blocked").toBool()) return fail(QStringLiteral("GitHub sent Rancha somewhere else."));
    if (reply->property("tooBig").toBool()) return fail(QStringLiteral("The picture is too large."));
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (code == 404) return tryNext(job);  // not under this name: the next candidate
    if (reply->error() != QNetworkReply::NoError || code < 200 || code > 299)
      return fail(QStringLiteral("Could not reach libretro-thumbnails."));
    QByteArray bytes = reply->readAll();
    if (bytes.isEmpty() || bytes.size() > static_cast<qsizetype>(rancha::kMaxRomThumbBytes))
      return fail(QStringLiteral("The picture is empty or too large."));
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    if (format.isEmpty() || reader.read().isNull()) return fail(QStringLiteral("The picture could not be read."));
    buffer.close();
    const QString path = QDir::temp().filePath(QStringLiteral("rancha-romthumb-%1.%2")
                                                   .arg(QUuid::createUuid().toString(QUuid::WithoutBraces),
                                                        QString::fromLatin1(format)));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
      file.close();
      QFile::remove(path);
      return fail(QStringLiteral("The picture could not be stored."));
    }
    file.close();
    tempPictures_ << path;
    emit found(job->ticket, QUrl::fromLocalFile(path).toString(), {});
  });
}
