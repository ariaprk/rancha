#include "GraphicsToolsBridge.h"

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "GamingAccess.h"
#include "rancha/file_kinds.h"
#include "rancha/tool_unpack.h"

namespace fs = std::filesystem;

namespace {

constexpr int kTimeoutMs = 30000;
constexpr qint64 kMaxListBytes = 8ll << 20;
constexpr qint64 kMaxArchiveBytes = 512ll << 20;

bool allowedUrl(const QUrl& url) {
  static const QStringList hosts{QStringLiteral("api.github.com"), QStringLiteral("github.com"),
                                 QStringLiteral("objects.githubusercontent.com"),
                                 QStringLiteral("release-assets.githubusercontent.com")};
  return url.scheme() == QLatin1String("https") && hosts.contains(url.host().toLower());
}

QString qt(const std::string& text) { return QString::fromStdString(text); }

bool safeVersion(const QString& text) {
  if (text.isEmpty() || text.size() > 64 || text.startsWith(QLatin1Char('.')) || text.contains(QStringLiteral("..")))
    return false;
  for (const QChar c : text) {
    if (!(c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('_') || c == QLatin1Char('-') ||
          c == QLatin1Char('+')))
      return false;
  }
  return true;
}

}  // namespace

GraphicsToolsBridge::GraphicsToolsBridge(QObject* parent) : QObject(parent) {
  if (available()) host_ = currentWineHost();
  tick_.setInterval(250);
  connect(&tick_, &QTimer::timeout, this, [this] {
    if (!work_ || !busy_) return;
    job_[QStringLiteral("stage")] = work_->unpacking ? QStringLiteral("unpacking") : QStringLiteral("downloading");
    job_[QStringLiteral("received")] = static_cast<double>(work_->done.load());
    emit jobChanged();
  });
  rescan();
}

GraphicsToolsBridge::~GraphicsToolsBridge() {
  if (reply_) {
    reply_->disconnect(this);
    reply_->abort();
  }
  if (worker_) {
    worker_->disconnect(this);
    if (work_) work_->cancel = true;
    worker_->wait();
    delete worker_;
  }
}

bool GraphicsToolsBridge::available() const { return rancha::kPlatform == rancha::Platform::Linux; }

QVariantMap GraphicsToolsBridge::versionsMap() const { return versions_; }

QVariantMap GraphicsToolsBridge::releases(const QString& toolId) const {
  const auto it = listings_.find(toolId);
  if (it == listings_.end()) {
    return {{QStringLiteral("fetched"), false},
            {QStringLiteral("loading"), false},
            {QStringLiteral("error"), QString()},
            {QStringLiteral("releases"), QVariantList()}};
  }
  const Listing& listing = it->second;
  const bool active = busy_ && job_.value(QStringLiteral("tool")).toString() == toolId;
  QVariantList list;
  for (const rancha::GraphicsRelease& release : listing.releases) {
    const QString folder = qt(release.folder);
    const bool installed = QFileInfo::exists(
        qt(rancha::graphicsLayerFolder(host_, release.layer)) + QLatin1Char('/') + folder);
    list.append(QVariantMap{
        {QStringLiteral("tag"), qt(release.tag)},
        {QStringLiteral("folder"), folder},
        {QStringLiteral("size"), static_cast<double>(release.size)},
        {QStringLiteral("date"), qt(release.date)},
        {QStringLiteral("notes"), qt(release.notes)},
        {QStringLiteral("prerelease"), release.prerelease},
        {QStringLiteral("installed"), installed},
        {QStringLiteral("busy"), active && job_.value(QStringLiteral("tag")).toString() == qt(release.tag)},
    });
  }
  return {{QStringLiteral("fetched"), listing.fetched},
          {QStringLiteral("loading"), listing.loading},
          {QStringLiteral("error"), listing.error},
          {QStringLiteral("releases"), list}};
}

void GraphicsToolsBridge::rescan() {
  QVariantMap versions;
  if (available()) {
    const rancha::WineFs wineFs = rancha::realWineFs();
    for (rancha::GraphicsLayer layer : rancha::kGraphicsLayers) {
      const QString folder = qt(rancha::graphicsLayerFolder(host_, layer));
      QStringList names = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
      QCollator collator;
      collator.setNumericMode(true);
      std::sort(names.begin(), names.end(),
                [&](const QString& a, const QString& b) { return collator.compare(a, b) > 0; });
      QStringList installed;
      for (const QString& name : names) {
        if (!safeVersion(name)) continue;
        if (!rancha::isInstalledGraphicsLayer(layer, (folder + QLatin1Char('/') + name).toStdString(), wineFs))
          continue;
        installed << name;
      }
      versions[QString::fromLatin1(rancha::graphicsLayerId(layer))] = installed;
    }
  }
  versions_ = versions;
  ++revision_;
  emit revisionChanged();
}

QNetworkReply* GraphicsToolsBridge::get(const QUrl& url, std::shared_ptr<bool> blocked) {
  QNetworkRequest net{url};
  net.setTransferTimeout(kTimeoutMs);
  net.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  if (url.host() == QLatin1String("api.github.com")) net.setRawHeader("Accept", "application/vnd.github+json");
  QNetworkReply* reply = network_.get(net);
  connect(reply, &QNetworkReply::redirected, this, [reply, blocked](const QUrl& next) {
    if (allowedUrl(next)) {
      emit reply->redirectAllowed();
    } else {
      *blocked = true;
      reply->abort();
    }
  });
  return reply;
}

void GraphicsToolsBridge::refresh(const QString& toolId) {
  const std::optional<rancha::GraphicsLayer> layer = rancha::graphicsLayerFromId(toolId.toStdString());
  if (!layer || !available()) return;
  Listing& listing = listings_[toolId];
  if (listing.loading) return;
  listing.loading = true;
  listing.error.clear();
  ++revision_;
  emit revisionChanged();

  const auto blocked = std::make_shared<bool>(false);
  QNetworkReply* reply = get(QUrl(qt(rancha::graphicsReleasesUrl(*layer))), blocked);
  connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64 total) {
    if (received > kMaxListBytes || total > kMaxListBytes) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, toolId, layerValue = *layer, blocked] {
    reply->deleteLater();
    Listing& entry = listings_[toolId];
    entry.loading = false;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (*blocked) {
      entry.error = QStringLiteral("GitHub sent the request somewhere else, so it was stopped.");
    } else if (!status.isValid()) {
      entry.error = QStringLiteral("Could not reach GitHub. Check the internet connection and try again.");
    } else if (code == 403 || code == 429) {
      entry.error = QStringLiteral("GitHub is limiting requests from this connection for now. Try again in a while.");
    } else if (code < 200 || code > 299) {
      entry.error = QStringLiteral("GitHub answered with an error (%1).").arg(code);
    } else {
      const QByteArray bytes = reply->readAll();
      auto parsed = rancha::parseGraphicsReleases(
          layerValue, std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
      if (!parsed) {
        entry.error = QStringLiteral("GitHub's answer could not be read.");
      } else {
        entry.releases = std::move(*parsed);
        entry.fetched = true;
      }
    }
    ++revision_;
    emit revisionChanged();
  });
}

void GraphicsToolsBridge::setJob(const QString& tool, const QString& tag, const QString& stage, qint64 received,
                                 qint64 total, const QString& error) {
  job_ = QVariantMap{
      {QStringLiteral("active"), stage == QLatin1String("downloading") || stage == QLatin1String("unpacking")},
      {QStringLiteral("tool"), tool},
      {QStringLiteral("tag"), tag},
      {QStringLiteral("stage"), stage},
      {QStringLiteral("received"), static_cast<double>(received)},
      {QStringLiteral("total"), static_cast<double>(total)},
      {QStringLiteral("error"), error},
  };
  emit jobChanged();
  ++revision_;
  emit revisionChanged();
}

QString GraphicsToolsBridge::install(const QString& toolId, const QString& tag) {
  if (!available()) return QStringLiteral("Downloads are only for Linux.");
  if (busy_) return QStringLiteral("Another download is running. Wait until it finishes.");
  const std::optional<rancha::GraphicsLayer> layer = rancha::graphicsLayerFromId(toolId.toStdString());
  if (!layer) return QStringLiteral("Unknown graphics layer.");
  const auto it = listings_.find(toolId);
  if (it == listings_.end() || !it->second.fetched) return QStringLiteral("Check the versions first.");
  const auto release = std::find_if(it->second.releases.begin(), it->second.releases.end(),
                                    [&](const rancha::GraphicsRelease& r) { return qt(r.tag) == tag; });
  if (release == it->second.releases.end()) return QStringLiteral("That version is not in the list any more.");
  if (!safeVersion(tag)) return QStringLiteral("That version name cannot be used as a folder.");
  const QString target = qt(rancha::graphicsLayerFolder(host_, *layer)) + QLatin1Char('/') + tag;
  if (QFileInfo::exists(target)) return QStringLiteral("%1 %2 is already installed.").arg(toolId, tag);

  const QString part = qt(host_.toolsFolder) + QStringLiteral("/.downloads/") + toolId + QLatin1Char('-') + tag +
                       QStringLiteral(".part");
  if (!QDir().mkpath(QFileInfo(part).absolutePath())) {
    return QStringLiteral("Could not make the downloads folder in %1.").arg(qt(host_.toolsFolder));
  }
  QFile::remove(part);
  file_ = std::make_unique<QFile>(part);
  if (!file_->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    file_.reset();
    return QStringLiteral("Could not write the download to disk.");
  }
  busy_ = true;
  cancelRequested_ = false;
  jobTotal_ = static_cast<qint64>(release->size);
  setJob(toolId, tag, QStringLiteral("downloading"), 0, jobTotal_);

  const auto blocked = std::make_shared<bool>(false);
  QNetworkReply* reply = get(QUrl(qt(release->download)), blocked);
  reply_ = reply;
  const auto progress = std::make_shared<qint64>(0);
  connect(reply, &QNetworkReply::readyRead, this, [this, reply, progress] {
    if (!file_) {
      reply->abort();
      return;
    }
    const QByteArray chunk = reply->readAll();
    if (file_->write(chunk) != chunk.size()) {
      reply->abort();
      return;
    }
    *progress += chunk.size();
    if (*progress > kMaxArchiveBytes) {
      reply->abort();
      return;
    }
    job_[QStringLiteral("received")] = static_cast<double>(*progress);
    if (jobTotal_ == 0) job_[QStringLiteral("total")] = static_cast<double>(*progress);
    if (!lastEmit_.isValid() || lastEmit_.elapsed() >= 200) {
      lastEmit_.restart();
      emit jobChanged();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, part, layerValue = *layer, rel = *release, blocked] {
    reply->deleteLater();
    reply_ = nullptr;
    if (file_) {
      file_->close();
      file_.reset();
    }
    const bool cancelled = cancelRequested_;
    const bool wasBlocked = *blocked;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (cancelled) {
      QFile::remove(part);
      busy_ = false;
      cancelRequested_ = false;
      setJob(qt(rancha::graphicsLayerId(layerValue)), qt(rel.tag), QStringLiteral("cancelled"), 0, jobTotal_);
      return;
    }
    if (wasBlocked) {
      QFile::remove(part);
      busy_ = false;
      setJob(qt(rancha::graphicsLayerId(layerValue)), qt(rel.tag), QStringLiteral("failed"), 0, jobTotal_,
             QStringLiteral("The download was sent to an address that is not GitHub's, so it was stopped."));
      return;
    }
    if (!status.isValid() || code < 200 || code > 299) {
      QFile::remove(part);
      busy_ = false;
      setJob(qt(rancha::graphicsLayerId(layerValue)), qt(rel.tag), QStringLiteral("failed"), 0, jobTotal_,
             !status.isValid() ? QStringLiteral("The download stopped. Check the internet connection and try again.")
                               : QStringLiteral("GitHub answered with an error (%1).").arg(code));
      return;
    }
    const qint64 size = QFileInfo(part).size();
    if (rel.size > 0 && size != static_cast<qint64>(rel.size)) {
      QFile::remove(part);
      busy_ = false;
      setJob(qt(rancha::graphicsLayerId(layerValue)), qt(rel.tag), QStringLiteral("failed"), size, jobTotal_,
             QStringLiteral("The download stopped early. Try again."));
      return;
    }
    if (size > kMaxArchiveBytes) {
      QFile::remove(part);
      busy_ = false;
      setJob(qt(rancha::graphicsLayerId(layerValue)), qt(rel.tag), QStringLiteral("failed"), size, jobTotal_,
             QStringLiteral("The download is larger than expected, so it was thrown away."));
      return;
    }
    unpack(part, layerValue, qt(rel.tag));
  });
  return {};
}

void GraphicsToolsBridge::unpack(const QString& part, rancha::GraphicsLayer layer, const QString& tag) {
  const QString toolId = QString::fromLatin1(rancha::graphicsLayerId(layer));
  const fs::path partPath(part.toStdString());
  const fs::path staging = fs::path(host_.toolsFolder) / ".staging" / (toolId + QLatin1Char('-') + tag).toStdString();
  const fs::path target = fs::path(rancha::graphicsLayerFolder(host_, layer)) / tag.toStdString();
  work_ = std::make_shared<Work>();
  work_->fileSize = static_cast<std::uint64_t>(QFileInfo(part).size());
  jobTotal_ = static_cast<qint64>(work_->fileSize);
  setJob(toolId, tag, QStringLiteral("unpacking"), 0, jobTotal_);
  tick_.start();
  const std::shared_ptr<Work> work = work_;
  worker_ = QThread::create([work, partPath, staging, target, layer] {
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging.parent_path(), ec);
    work->unpacking = true;
    const rancha::UnpackResult result =
        rancha::unpackToolArchive(partPath, staging, 1, [work](std::uint64_t written) {
          work->done = written;
          return !work->cancel.load();
        });
    if (result.cancelled) {
      work->cancelled = true;
      fs::remove_all(staging, ec);
      return;
    }
    if (!result.ok) {
      work->error = QString::fromStdString(result.error);
      fs::remove_all(staging, ec);
      return;
    }
    if (!rancha::isInstalledGraphicsLayer(layer, staging.string(), rancha::realWineFs())) {
      fs::remove_all(staging, ec);
      work->error = QStringLiteral("The download does not contain the expected DLL files.");
      return;
    }
    fs::create_directories(target.parent_path(), ec);
    if (fs::exists(fs::symlink_status(target, ec))) {
      fs::remove_all(staging, ec);
      work->error = QStringLiteral("A version with this name is already installed.");
      return;
    }
    fs::rename(staging, target, ec);
    if (ec) {
      fs::remove_all(staging, ec);
      work->error = QStringLiteral("Could not move the new version into place.");
      return;
    }
    fs::remove(partPath, ec);
  });
  QThread* thread = worker_;
  connect(thread, &QThread::finished, this, [this, thread, work, part, toolId, tag] {
    thread->deleteLater();
    if (worker_ == thread) worker_ = nullptr;
    if (work_ == work) work_.reset();
    tick_.stop();
    busy_ = false;
    if (work->cancelled) {
      std::error_code ec;
      fs::remove(part.toStdString(), ec);
      setJob(toolId, tag, QStringLiteral("cancelled"), 0, 0);
    } else if (!work->error.isEmpty()) {
      std::error_code ec;
      fs::remove(part.toStdString(), ec);
      setJob(toolId, tag, QStringLiteral("failed"), 0, 0, work->error);
    } else {
      setJob(toolId, tag, QStringLiteral("done"), jobTotal_, jobTotal_);
      rescan();
      noteToolsChanged();
    }
  });
  thread->start();
}

void GraphicsToolsBridge::cancel() {
  if (!busy_) return;
  cancelRequested_ = true;
  if (reply_) {
    reply_->abort();
  } else if (work_) {
    work_->cancel = true;
  }
}

void GraphicsToolsBridge::dismiss() {
  if (busy_) return;
  job_ = {};
  emit jobChanged();
}

QString GraphicsToolsBridge::remove(const QString& toolId, const QString& version) {
  if (!available()) return QStringLiteral("Downloads are only for Linux.");
  const std::optional<rancha::GraphicsLayer> layer = rancha::graphicsLayerFromId(toolId.toStdString());
  if (!layer) return QStringLiteral("Unknown graphics layer.");
  if (!safeVersion(version)) return QStringLiteral("That is not a folder Rancha installed.");
  if (busy_ && job_.value(QStringLiteral("tool")).toString() == toolId &&
      job_.value(QStringLiteral("tag")).toString() == version)
    return QStringLiteral("Wait until its download is finished.");
  const fs::path path = fs::path(rancha::graphicsLayerFolder(host_, *layer)) / version.toStdString();
  std::error_code ec;
  fs::remove_all(path, ec);  // a link is removed itself, never followed
  rescan();
  noteToolsChanged();
  if (ec) return QStringLiteral("Could not remove all of %1: %2").arg(version, qt(ec.message()));
  return {};
}
