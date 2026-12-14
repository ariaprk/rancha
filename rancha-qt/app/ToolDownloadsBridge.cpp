#include "ToolDownloadsBridge.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStringList>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <system_error>

#include "GamingAccess.h"
#include "rancha/file_kinds.h"  // kPlatform
#include "rancha/download_cache.h"
#include "rancha/tool_unpack.h"

namespace fs = std::filesystem;

namespace {

QString qt(const std::string& text) { return QString::fromStdString(text); }
fs::path fsPath(const QString& path) { return fs::path(path.toStdString()); }

constexpr int kTimeoutMs = 30000;                 // a request with no data for this long gives up
constexpr qint64 kMaxListBytes = 8ll << 20;       // GitHub's list of releases
constexpr qint64 kMaxChecksumBytes = 64ll << 10;  // a sha512sum file is one line
constexpr qint64 kMaxUnknownSize = 8ll << 30;     // a download whose size GitHub did not say

/// GitHub's own hosts: the API, the release pages and where release files are really served from.
bool allowedUrl(const QUrl& url) {
  static const QStringList hosts{QStringLiteral("api.github.com"), QStringLiteral("github.com"),
                                 QStringLiteral("objects.githubusercontent.com"),
                                 QStringLiteral("release-assets.githubusercontent.com")};
  return url.scheme() == QLatin1String("https") && hosts.contains(url.host().toLower());
}

}  // namespace

struct ToolDownloadsBridge::Work {
  std::atomic<bool> cancel{false};
  std::atomic<bool> unpacking{false};
  std::atomic<std::uint64_t> done{0};  // bytes checked, then bytes unpacked
  std::uint64_t fileSize = 0;
  QString error;  // read only after the thread finished
  bool cancelled = false;
};

ToolDownloadsBridge::ToolDownloadsBridge(QObject* parent) : QObject(parent) {
  if (available()) host_ = currentWineHost();
  tick_.setInterval(250);
  connect(&tick_, &QTimer::timeout, this, [this] {
    Job* job = find(activeKey_);
    if (!job || !work_) return;
    job->stage = work_->unpacking ? Stage::Unpacking : Stage::Checking;
    job->received = static_cast<qint64>(work_->done.load());
    job->total = job->stage == Stage::Checking ? static_cast<qint64>(work_->fileSize) : 0;
    emit jobsChanged();
  });
  rescanInstalled();
}

ToolDownloadsBridge::~ToolDownloadsBridge() {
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

bool ToolDownloadsBridge::available() const { return rancha::kPlatform == rancha::Platform::Linux; }

QVariantList ToolDownloadsBridge::sources() const {
  QVariantList list;
  for (rancha::ToolSource source : rancha::kToolSources) {
    list.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(rancha::toolSourceId(source))},
                            {QStringLiteral("name"), QString::fromUtf8(rancha::toolSourceName(source))},
                            {QStringLiteral("kind"), QString::fromLatin1(rancha::toString(rancha::toolSourceKind(source)))}});
  }
  return list;
}

QString ToolDownloadsBridge::toolsFolder() const { return qt(host_.toolsFolder); }

const char* ToolDownloadsBridge::stageId(Stage stage) {
  switch (stage) {
    case Stage::Queued: return "queued";
    case Stage::Downloading: return "downloading";
    case Stage::Checking: return "checking";
    case Stage::Unpacking: return "unpacking";
    case Stage::Done: return "done";
    case Stage::Failed: return "failed";
    case Stage::Cancelled: return "cancelled";
  }
  return "queued";
}

ToolDownloadsBridge::Job* ToolDownloadsBridge::find(const QString& key) {
  if (key.isEmpty()) return nullptr;
  for (Job& job : jobs_) {
    if (job.key == key) return &job;
  }
  return nullptr;
}

const ToolDownloadsBridge::Job* ToolDownloadsBridge::findBusy(const QString& key) const {
  for (const Job& job : jobs_) {
    if (job.key == key && !finished(job.stage)) return &job;
  }
  return nullptr;
}

bool ToolDownloadsBridge::isInstalled(const rancha::ToolRelease& release) const {
  const std::string folder = rancha::toolKindFolder(host_, rancha::toolSourceKind(release.source));
  return QFileInfo::exists(qt(folder + "/" + release.folder));
}

QString ToolDownloadsBridge::partPath(const rancha::ToolRelease& release) const {
  // The folder name is checked to be safe; libarchive finds the compression from the file itself.
  return qt(host_.toolsFolder) + QStringLiteral("/.downloads/") + qt(release.folder) + QLatin1Char('.') +
         QString::fromLatin1(rancha::toolSourceId(release.source)) + QStringLiteral(".part");
}

void ToolDownloadsBridge::bump() {
  ++revision_;
  emit revisionChanged();
}

void ToolDownloadsBridge::progressTick() {
  if (lastEmit_.isValid() && lastEmit_.elapsed() < 200) return;
  lastEmit_.restart();
  emit jobsChanged();
}

QVariantList ToolDownloadsBridge::jobs() const {
  QVariantList list;
  for (const Job& job : jobs_) {
    list.append(QVariantMap{
        {QStringLiteral("key"), job.key},
        {QStringLiteral("name"), qt(job.release.folder)},
        {QStringLiteral("source"), QString::fromUtf8(rancha::toolSourceName(job.release.source))},
        {QStringLiteral("stage"), QString::fromLatin1(stageId(job.stage))},
        {QStringLiteral("received"), static_cast<double>(job.received)},
        {QStringLiteral("total"), static_cast<double>(job.total)},
        {QStringLiteral("error"), job.error},
        {QStringLiteral("cancelling"), job.cancelRequested},
    });
  }
  return list;
}

QVariantMap ToolDownloadsBridge::releases(const QString& sourceId) const {
  const auto it = listings_.find(sourceId);
  if (it == listings_.end()) {
    return {{QStringLiteral("fetched"), false}, {QStringLiteral("loading"), false}, {QStringLiteral("error"), QString()},
            {QStringLiteral("releases"), QVariantList()}};
  }
  const Listing& listing = it->second;
  QVariantList list;
  for (const rancha::ToolRelease& release : listing.releases) {
    const QString key = sourceId + QLatin1Char(':') + qt(release.tag);
    list.append(QVariantMap{
        {QStringLiteral("key"), key},
        {QStringLiteral("tag"), qt(release.tag)},
        {QStringLiteral("folder"), qt(release.folder)},
        {QStringLiteral("size"), static_cast<double>(release.size)},
        {QStringLiteral("date"), qt(release.date)},
        {QStringLiteral("notes"), qt(release.notes)},
        {QStringLiteral("prerelease"), release.prerelease},
        {QStringLiteral("checksum"), !release.checksum.empty()},
        {QStringLiteral("installed"), isInstalled(release)},
        {QStringLiteral("busy"), findBusy(key) != nullptr},
    });
  }
  return {{QStringLiteral("fetched"), listing.fetched}, {QStringLiteral("loading"), listing.loading},
          {QStringLiteral("error"), listing.error}, {QStringLiteral("releases"), list}};
}

QNetworkReply* ToolDownloadsBridge::get(const QUrl& url, const QByteArray& range, std::shared_ptr<bool> blocked) {
  QNetworkRequest net{url};
  net.setTransferTimeout(kTimeoutMs);
  net.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));  // generic: nothing about the user
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  if (url.host() == QLatin1String("api.github.com")) net.setRawHeader("Accept", "application/vnd.github+json");
  if (!range.isEmpty()) net.setRawHeader("Range", range);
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

void ToolDownloadsBridge::refresh(const QString& sourceId) {
  const std::optional<rancha::ToolSource> source = rancha::toolSourceFromId(sourceId.toStdString());
  if (!source || !available()) return;
  Listing& listing = listings_[sourceId];
  if (listing.loading) return;
  listing.loading = true;
  listing.error.clear();
  bump();

  const auto blocked = std::make_shared<bool>(false);
  QNetworkReply* reply = get(QUrl(qt(rancha::toolReleasesUrl(*source))), {}, blocked);
  connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64 total) {
    if (received > kMaxListBytes || total > kMaxListBytes) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, sourceId, src = *source, blocked] {
    reply->deleteLater();
    Listing& listing = listings_[sourceId];
    listing.loading = false;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (*blocked) {
      listing.error = QStringLiteral("GitHub sent the request somewhere else, so it was stopped.");
    } else if (!status.isValid()) {
      listing.error = QStringLiteral("Could not reach GitHub. Check the internet connection and try again.");
    } else if (code == 403 || code == 429) {
      listing.error = QStringLiteral("GitHub is limiting requests from this connection for now. Try again in a while.");
    } else if (code < 200 || code > 299) {
      listing.error = QStringLiteral("GitHub answered with an error (%1).").arg(code);
    } else {
      const QByteArray bytes = reply->readAll();
      std::optional<std::vector<rancha::ToolRelease>> parsed =
          rancha::parseToolReleases(src, std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
      if (!parsed) {
        listing.error = QStringLiteral("GitHub's answer could not be read.");
      } else {
        listing.releases = std::move(*parsed);
        listing.fetched = true;
      }
    }
    bump();
  });
}

QString ToolDownloadsBridge::install(const QString& sourceId, const QString& tag) {
  if (!available()) return QStringLiteral("Downloads are only for Linux.");
  const auto it = listings_.find(sourceId);
  if (it == listings_.end()) return QStringLiteral("Check for versions first.");
  const auto release = std::find_if(it->second.releases.begin(), it->second.releases.end(),
                                    [&](const rancha::ToolRelease& r) { return qt(r.tag) == tag; });
  if (release == it->second.releases.end()) return QStringLiteral("That version is not in the list any more.");
  if (isInstalled(*release)) return QStringLiteral("%1 is already installed.").arg(qt(release->folder));
  const QString key = sourceId + QLatin1Char(':') + tag;
  if (findBusy(key)) return QStringLiteral("%1 is already in the queue.").arg(qt(release->folder));
  for (const Job& job : jobs_) {
    if (!finished(job.stage) && job.release.folder == release->folder && job.release.source == release->source)
      return QStringLiteral("%1 is already in the queue.").arg(qt(release->folder));
  }
  jobs_.remove_if([&](const Job& job) { return job.key == key; });  // an older failed try
  Job job;
  job.key = key;
  job.sourceId = sourceId;
  job.release = *release;
  job.total = static_cast<qint64>(release->size);
  jobs_.push_back(std::move(job));
  emit jobsChanged();
  bump();
  startNext();
  return {};
}

void ToolDownloadsBridge::startNext() {
  if (!activeKey_.isEmpty()) return;
  for (Job& job : jobs_) {
    if (job.stage == Stage::Queued) {
      activeKey_ = job.key;
      startDownload(job.key);
      return;
    }
  }
}

void ToolDownloadsBridge::startDownload(const QString& key) {
  Job* job = find(key);
  if (!job) return;
  const QString part = partPath(job->release);
  if (!QDir().mkpath(QFileInfo(part).absolutePath())) {
    endJob(key, Stage::Failed, QStringLiteral("Could not make the downloads folder in %1.").arg(qt(host_.toolsFolder)));
    return;
  }
  if (QFileInfo(part).isSymLink()) QFile::remove(part);  // never written through a link
  qint64 have = QFileInfo(part).isFile() ? QFileInfo(part).size() : 0;
  const qint64 expected = static_cast<qint64>(job->release.size);
  if (expected > 0 && have > expected) {
    QFile::remove(part);
    have = 0;
  }
  job->stage = Stage::Downloading;
  job->received = have;
  job->total = expected;
  emit jobsChanged();
  if (expected > 0 && have == expected) {  // an earlier try got all of it
    fetchChecksum(key);
    return;
  }

  file_ = std::make_unique<QFile>(part);
  if (!file_->open(QIODevice::ReadWrite)) {
    file_.reset();
    endJob(key, Stage::Failed, QStringLiteral("Could not write the download to disk."));
    return;
  }

  struct State {
    bool started = false;
    bool writing = false;
    bool writeFailed = false;
    bool tooBig = false;
    bool badRange = false;
    qint64 offset = 0;
  };
  const auto state = std::make_shared<State>();
  state->offset = have;
  const auto blocked = std::make_shared<bool>(false);
  const QByteArray range = have > 0 ? QByteArray("bytes=") + QByteArray::number(have) + '-' : QByteArray();
  QNetworkReply* reply = get(QUrl(qt(job->release.download)), range, blocked);
  reply_ = reply;
  const qint64 limit = expected > 0 ? expected : kMaxUnknownSize;

  connect(reply, &QNetworkReply::readyRead, this, [this, reply, key, state, limit] {
    Job* job = find(key);
    if (!job || !file_) {
      reply->abort();
      return;
    }
    if (!state->started) {
      state->started = true;
      const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      if (code == 206 && state->offset > 0) {  // continues where the part file stops
        // The rest must start right where the file stops, else nothing is written.
        const auto start = rancha::contentRangeStart(reply->rawHeader("Content-Range").toStdString());
        if (!start || *start != static_cast<std::uint64_t>(state->offset)) {
          state->badRange = true;
          reply->abort();
          return;
        }
        state->writing = file_->seek(state->offset);
      } else if (code == 200) {  // the whole file (the server ignored the range)
        state->offset = 0;
        state->writing = file_->resize(0) && file_->seek(0);
      }
    }
    const QByteArray chunk = reply->readAll();
    if (!state->writing) return;
    if (file_->write(chunk) != chunk.size()) {
      state->writeFailed = true;
      reply->abort();
      return;
    }
    job->received = file_->pos();
    if (job->received > limit) {
      state->tooBig = true;
      reply->abort();
      return;
    }
    progressTick();
  });
  connect(reply, &QNetworkReply::downloadProgress, this, [this, key, state](qint64, qint64 total) {
    Job* job = find(key);
    if (job && job->release.size == 0 && total > 0) job->total = state->offset + total;
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, key, state, blocked, part] {
    reply->deleteLater();
    reply_ = nullptr;
    if (file_) {
      file_->close();
      file_.reset();
    }
    Job* job = find(key);
    if (!job) return;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    // Kept: Install goes on from here next time (Settings > Downloads can remove it).
    if (job->cancelRequested) return endJob(key, Stage::Cancelled);
    if (*blocked) {
      QFile::remove(part);
      return endJob(key, Stage::Failed, QStringLiteral("The download was sent to an address that is not GitHub's, so it was stopped."));
    }
    if (state->badRange) {
      QFile::remove(part);
      return endJob(key, Stage::Failed, QStringLiteral("GitHub sent the wrong part of the file. Press Install to start again."));
    }
    if (state->writeFailed) return endJob(key, Stage::Failed, QStringLiteral("Could not write the download to disk (is it full?)."));
    if (state->tooBig) {
      QFile::remove(part);
      return endJob(key, Stage::Failed, QStringLiteral("The download is larger than GitHub said, so it was thrown away."));
    }
    if (!status.isValid()) {
      return endJob(key, Stage::Failed,
                    QStringLiteral("The download stopped (is the internet connection down?). Press Install again to "
                                   "continue where it stopped."));
    }
    if (code == 416) {  // the part file does not fit the file any more
      QFile::remove(part);
      return endJob(key, Stage::Failed, QStringLiteral("The download could not be continued. Press Install to start again."));
    }
    if (code < 200 || code > 299) return endJob(key, Stage::Failed, QStringLiteral("GitHub answered with an error (%1).").arg(code));
    const qint64 size = QFileInfo(part).size();
    if (job->release.size > 0 && size != static_cast<qint64>(job->release.size)) {
      return endJob(key, Stage::Failed,
                    QStringLiteral("The download stopped early. Press Install again to continue where it stopped."));
    }
    fetchChecksum(key);
  });
}

void ToolDownloadsBridge::fetchChecksum(const QString& key) {
  Job* job = find(key);
  if (!job) return;
  job->stage = Stage::Checking;
  emit jobsChanged();
  if (job->release.checksum.empty()) {  // none published: the download is still only taken from the project's releases
    startWork(key, std::nullopt);
    return;
  }
  const QUrl url(qt(job->release.checksum));
  const std::optional<rancha::DigestKind> kind = rancha::digestKindOf(url.fileName().toStdString());
  if (!kind) return endJob(key, Stage::Failed, QStringLiteral("The checksum file of this version cannot be read."));

  const auto blocked = std::make_shared<bool>(false);
  QNetworkReply* reply = get(url, {}, blocked);
  reply_ = reply;
  connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64 total) {
    if (received > kMaxChecksumBytes || total > kMaxChecksumBytes) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, key, blocked, kind = *kind] {
    reply->deleteLater();
    reply_ = nullptr;
    Job* job = find(key);
    if (!job) return;
    if (job->cancelRequested) {
      QFile::remove(partPath(job->release));
      return endJob(key, Stage::Cancelled);
    }
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (*blocked || !status.isValid() || code < 200 || code > 299) {
      return endJob(key, Stage::Failed,
                    QStringLiteral("Could not get the checksum to check the download. Press Install to try again."));
    }
    const QByteArray text = reply->readAll();
    const std::optional<std::string> digest = rancha::parseChecksumFile(
        std::string_view(text.constData(), static_cast<std::size_t>(text.size())), job->release.fileName, kind);
    if (!digest) return endJob(key, Stage::Failed, QStringLiteral("The checksum file does not list this download."));
    startWork(key, std::make_pair(kind, *digest));
  });
}

void ToolDownloadsBridge::startWork(const QString& key, std::optional<std::pair<rancha::DigestKind, std::string>> digest) {
  Job* job = find(key);
  if (!job) return;
  const rancha::WineKind kind = rancha::toolSourceKind(job->release.source);
  const fs::path part = fsPath(partPath(job->release));
  const fs::path staging = fs::path(host_.toolsFolder) / ".staging" / job->release.folder;
  const fs::path kindFolder = fs::path(rancha::toolKindFolder(host_, kind));
  const fs::path target = kindFolder / job->release.folder;

  work_ = std::make_shared<Work>();
  work_->fileSize = static_cast<std::uint64_t>(QFileInfo(partPath(job->release)).size());
  const std::shared_ptr<Work> work = work_;
  worker_ = QThread::create([work, digest, part, staging, kindFolder, target, kind] {
    std::error_code ec;
    if (digest) {
      QFile file(QString::fromStdString(part.string()));
      if (!file.open(QIODevice::ReadOnly)) {
        work->error = QStringLiteral("Could not read the download to check it.");
        return;
      }
      QCryptographicHash hash(digest->first == rancha::DigestKind::Sha512 ? QCryptographicHash::Sha512
                                                                          : QCryptographicHash::Sha256);
      while (!file.atEnd()) {
        if (work->cancel) {
          work->cancelled = true;
          return;
        }
        const QByteArray chunk = file.read(4 << 20);
        if (chunk.isEmpty()) {
          work->error = QStringLiteral("Could not read the download to check it.");
          return;
        }
        hash.addData(chunk);
        work->done += static_cast<std::uint64_t>(chunk.size());
      }
      if (!rancha::checksumMatches(digest->second, hash.result().toHex().toStdString())) {
        file.close();
        fs::remove(part, ec);
        work->error = QStringLiteral("The download does not match its published checksum, so it was thrown away. Try again.");
        return;
      }
    }

    work->done = 0;
    work->unpacking = true;
    fs::remove_all(staging, ec);  // a try that stopped half way
    fs::create_directories(staging.parent_path(), ec);
    const rancha::UnpackResult result =
        rancha::unpackToolArchive(part, staging, 1, [work](std::uint64_t written) {
          work->done = written;
          return !work->cancel;
        });
    if (result.cancelled) {
      work->cancelled = true;
      return;
    }
    if (!result.ok) {
      work->error = QString::fromStdString(result.error);
      return;
    }
    if (!rancha::isToolBuild(kind, staging.string(), rancha::realWineFs())) {
      fs::remove_all(staging, ec);
      work->error = kind == rancha::WineKind::Proton ? QStringLiteral("The download is not a Proton build (no \"proton\" in it).")
                                                     : QStringLiteral("The download is not a Wine build (no bin/wine in it).");
      return;
    }
    fs::create_directories(kindFolder, ec);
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
    fs::remove(part, ec);
  });
  QThread* thread = worker_;
  connect(thread, &QThread::finished, this, [this, thread, work, key, part] {
    thread->deleteLater();
    if (worker_ == thread) worker_ = nullptr;
    if (work_ == work) work_.reset();
    tick_.stop();
    Job* job = find(key);
    const bool cancelled = work->cancelled || (job && job->cancelRequested);
    if (cancelled) {
      std::error_code ec;
      fs::remove(part, ec);
      return endJob(key, Stage::Cancelled);
    }
    if (!work->error.isEmpty()) return endJob(key, Stage::Failed, work->error);
    endJob(key, Stage::Done);
    rescanInstalled();
    noteToolsChanged();
    emit toolsChanged();
  });
  tick_.start();
  thread->start();
}

void ToolDownloadsBridge::endJob(const QString& key, Stage stage, const QString& error) {
  if (Job* job = find(key)) {
    job->stage = stage;
    job->error = error;
    if (stage == Stage::Done) job->received = job->total;
  }
  if (activeKey_ == key) activeKey_.clear();
  emit jobsChanged();
  bump();
  startNext();
}

void ToolDownloadsBridge::cancel(const QString& key) {
  Job* job = find(key);
  if (!job || finished(job->stage)) return;
  if (job->stage == Stage::Queued) return endJob(key, Stage::Cancelled);
  job->cancelRequested = true;
  emit jobsChanged();
  if (activeKey_ != key) return;
  if (reply_) {
    reply_->abort();  // its finished handler ends the job
  } else if (work_) {
    work_->cancel = true;  // the worker stops at its next step
  }
}

void ToolDownloadsBridge::dismiss(const QString& key) {
  const auto before = jobs_.size();
  jobs_.remove_if([&](const Job& job) { return job.key == key && finished(job.stage); });
  if (jobs_.size() != before) emit jobsChanged();
}

QString ToolDownloadsBridge::remove(const QString& kind, const QString& folder) {
  if (!available()) return QStringLiteral("Downloads are only for Linux.");
  const std::string name = folder.toStdString();
  if (!rancha::isSafeToolFolder(name)) return QStringLiteral("That is not a folder Rancha installed.");
  const rancha::WineKind k = kind == QLatin1String("wine") ? rancha::WineKind::Wine : rancha::WineKind::Proton;
  for (const Job& job : jobs_) {
    if (!finished(job.stage) && job.release.folder == name) return QStringLiteral("Wait until its download is finished.");
  }
  const fs::path path = fs::path(rancha::toolKindFolder(host_, k)) / name;
  std::error_code ec;
  fs::remove_all(path, ec);  // a link is removed itself, never followed
  rescanInstalled();
  noteToolsChanged();
  emit toolsChanged();
  if (ec) return QStringLiteral("Could not remove all of %1: %2").arg(folder, qt(ec.message()));
  return {};
}

void ToolDownloadsBridge::rescanInstalled() {
  QVariantList list;
  if (available()) {
    const rancha::WineFs wineFs = rancha::realWineFs();
    for (rancha::WineKind kind : {rancha::WineKind::Proton, rancha::WineKind::Wine}) {
      const QString folder = qt(rancha::toolKindFolder(host_, kind));
      QStringList names = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
      QCollator collator;
      collator.setNumericMode(true);
      std::sort(names.begin(), names.end(), [&](const QString& a, const QString& b) { return collator.compare(a, b) > 0; });
      for (const QString& name : names) {
        const QString path = folder + QLatin1Char('/') + name;
        list.append(QVariantMap{
            {QStringLiteral("kind"), QString::fromLatin1(rancha::toString(kind))},
            {QStringLiteral("folder"), name},
            {QStringLiteral("path"), path},
            {QStringLiteral("works"), rancha::isToolBuild(kind, path.toStdString(), wineFs)},
        });
      }
    }
  }
  installed_ = list;
  bump();
}

void ToolDownloadsBridge::openToolsFolder() const {
  if (!available()) return;
  QDir().mkpath(qt(host_.toolsFolder));
  QDesktopServices::openUrl(QUrl::fromLocalFile(qt(host_.toolsFolder)));
}
