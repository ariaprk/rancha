#include "EmulatorDownloadsBridge.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>
#include <vector>

#include "rancha/data_paths.h"
#include "rancha/download_cache.h"
#include "rancha/file_kinds.h"
#include "rancha/tool_unpack.h"

namespace fs = std::filesystem;

namespace {

QString qt(const std::string& text) { return QString::fromStdString(text); }
QString s(const char* text) { return QString::fromUtf8(text); }
fs::path fsPath(const QString& path) { return fs::path(path.toStdU16String()); }
fs::path fromU8(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }
QString nativePath(const fs::path& path) {
  return QDir::toNativeSeparators(QString::fromStdU16String(path.generic_u16string()));
}

constexpr int kTimeoutMs = 30000;                 // a request with no data for this long gives up
constexpr qint64 kMaxListBytes = 8ll << 20;       // GitHub's list of releases
constexpr qint64 kMaxChecksumBytes = 64ll << 10;  // a checksum file is a few lines
constexpr qint64 kMaxUnknownSize = 4ll << 30;     // a download whose size GitHub did not say

/// GitHub's own hosts: the API, the release pages and where release files are really served from.
bool allowedUrl(const QUrl& url) {
  static const QStringList hosts{QStringLiteral("api.github.com"), QStringLiteral("github.com"),
                                 QStringLiteral("objects.githubusercontent.com"),
                                 QStringLiteral("release-assets.githubusercontent.com")};
  return url.scheme() == QLatin1String("https") && hosts.contains(url.host().toLower());
}

/// The real files in a folder and up to kMaxProgramDepth folders below it, relative, '/' between parts (UTF-8).
/// Links are never followed.
std::vector<std::string> programCandidates(const fs::path& folder) {
  std::vector<std::string> files;
  std::error_code ec;
  fs::recursive_directory_iterator it(folder, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    if (it.depth() >= rancha::kMaxProgramDepth) it.disable_recursion_pending();
    std::error_code sec;
    if (!fs::is_regular_file(it->symlink_status(sec))) continue;
    const std::u8string rel = fs::relative(it->path(), folder, sec).generic_u8string();
    if (!sec) files.emplace_back(rel.begin(), rel.end());
  }
  return files;
}

/// The emulator a folder from before belongs to ("<id>-<tag>"). The longest id wins.
const rancha::EmulatorDownload* emulatorOfFolder(const QString& name) {
  const rancha::EmulatorDownload* match = nullptr;
  for (const auto& emu : rancha::emulatorDownloads()) {
    const QString id = s(emu.id);
    if ((name == id || name.startsWith(id + QLatin1Char('-'))) &&
        (!match || std::strlen(emu.id) > std::strlen(match->id)))
      match = &emu;
  }
  return match;
}

/// One downloaded version of an emulator. Each lives in "<id>/<version>" (the layout Irori uses); a download from
/// before lives in "<id>-<tag>" and its version comes from the tag, or from the folder's day for a rolling tag.
struct Installation {
  std::string version;
  QString folder;  // relative to the emulators folder: "<id>/<version>" or "<id>-<tag>"
  fs::path path;
};

std::string versionOfTag(const std::string& tag) {
  const std::size_t start = tag.find_first_not_of("vV");
  return start == std::string::npos ? std::string() : tag.substr(start);
}

/// Every downloaded version of `emu`, newest first.
std::vector<Installation> installationsOf(const QString& root, const rancha::EmulatorDownload& emu) {
  std::vector<Installation> out;
  const QString id = s(emu.id);
  const QDir base(root);
  for (const QString& name : QDir(root + QLatin1Char('/') + id).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    if (!rancha::isSafeToolFolder(name.toStdString())) continue;
    const QString folder = id + QLatin1Char('/') + name;
    out.push_back({name.toStdString(), folder, fsPath(root + QLatin1Char('/') + folder)});
  }
  for (const QString& name : base.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    if (name == id || !name.startsWith(id + QLatin1Char('-')) || emulatorOfFolder(name) != &emu ||
        !rancha::isSafeToolFolder(name.toStdString()))
      continue;
    std::string version = versionOfTag(name.mid(static_cast<int>(id.size()) + 1).toStdString());
    if (std::none_of(version.begin(), version.end(), [](char c) { return c >= '0' && c <= '9'; }))
      version = QFileInfo(root + QLatin1Char('/') + name).lastModified().toString(QStringLiteral("yyyy-MM-dd")).toStdString();
    out.push_back({version, name, fsPath(root + QLatin1Char('/') + name)});
  }
  std::stable_sort(out.begin(), out.end(), [](const Installation& a, const Installation& b) {
    return rancha::compareEmulatorVersions(a.version, b.version) > 0;
  });
  return out;
}

std::uint64_t folderSize(const fs::path& folder) {
  std::uint64_t total = 0;
  std::error_code ec;
  fs::recursive_directory_iterator it(folder, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    std::error_code sec;
    if (fs::is_regular_file(it->symlink_status(sec))) total += fs::file_size(it->path(), sec);
  }
  return total;
}

void makeRunnable(const fs::path& program) {
#ifndef _WIN32
  std::error_code ec;
  fs::permissions(program, fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec,
                  fs::perm_options::add, ec);
#else
  (void)program;
#endif
}

}  // namespace

struct EmulatorDownloadsBridge::Work {
  std::atomic<bool> cancel{false};
  std::atomic<bool> unpacking{false};
  std::atomic<std::uint64_t> done{0};  // bytes checked, then bytes unpacked
  std::uint64_t fileSize = 0;
  QString error;    // read only after the thread finished
  QString program;  // the same
  QString replaces;  // the program of the version that was current before, at the place it was
  bool cancelled = false;
};

EmulatorDownloadsBridge::EmulatorDownloadsBridge(QObject* parent)
    : QObject(parent), host_(rancha::currentEmuHost()) {
  folder_ = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().tools() / "emulators"));
  tick_.setInterval(250);
  connect(&tick_, &QTimer::timeout, this, [this] {
    if (!work_) return;
    job_.stage = work_->unpacking ? Stage::Unpacking : Stage::Checking;
    job_.received = static_cast<qint64>(work_->done.load());
    job_.total = job_.stage == Stage::Checking ? static_cast<qint64>(work_->fileSize) : 0;
    emit jobChanged();
  });
  rescanInstalled();
}

EmulatorDownloadsBridge::~EmulatorDownloadsBridge() {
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

const char* EmulatorDownloadsBridge::stageId(Stage stage) {
  switch (stage) {
    case Stage::Downloading: return "downloading";
    case Stage::Checking: return "checking";
    case Stage::Unpacking: return "unpacking";
    case Stage::Done: return "done";
    case Stage::Failed: return "failed";
    case Stage::Cancelled: return "cancelled";
    case Stage::None: break;
  }
  return "";
}

bool EmulatorDownloadsBridge::busy() const {
  return job_.stage == Stage::Downloading || job_.stage == Stage::Checking || job_.stage == Stage::Unpacking;
}

std::string EmulatorDownloadsBridge::currentVersion(const rancha::EmulatorDownload& emu) const {
  // The newest downloaded version is the one in use; an older copy kept aside is not what the user plays.
  const auto all = installationsOf(folder_, emu);
  return all.empty() ? std::string() : all.front().version;
}

bool EmulatorDownloadsBridge::isInstalled(const rancha::EmulatorDownload& emu, const std::string& version) const {
  const std::string have = currentVersion(emu);
  return !version.empty() && !have.empty() && rancha::compareEmulatorVersions(have, version) >= 0;
}

QString EmulatorDownloadsBridge::partPath() const { return partPathOf(job_.release); }

QString EmulatorDownloadsBridge::partPathOf(const rancha::EmulatorRelease& release) const {
  // The name is made from the safe folder name only, never from what GitHub calls the file.
  const auto package = rancha::emulatorPackageOf(release.fileName);
  const char* ext = !package                                        ? ".part"
                    : *package == rancha::EmulatorPackage::AppImage ? ".AppImage.part"
                    : *package == rancha::EmulatorPackage::Zip      ? ".zip.part"
                                                                    : ".7z.part";
  // Some emulators publish every build under the same tag ("latest"), so the name also carries a short
  // fingerprint of the file GitHub lists (link, size, date): an unfinished download only goes on into the
  // very same file, never into a newer build.
  const QByteArray print = QByteArray::fromStdString(release.download + '\n' + std::to_string(release.size) +
                                                     '\n' + release.date);
  const QString mark = QString::fromLatin1(QCryptographicHash::hash(print, QCryptographicHash::Sha256).toHex().left(12));
  return folder_ + QStringLiteral("/.downloads/") + qt(release.folder) + QLatin1Char('-') + mark + QLatin1String(ext);
}

void EmulatorDownloadsBridge::bump() {
  ++revision_;
  emit revisionChanged();
}

QVariantList EmulatorDownloadsBridge::emulators() const {
  QVariantList out;
  for (const auto& emu : rancha::emulatorDownloads()) {
    if (!rancha::emulatorOffered(emu, host_)) continue;
    out.push_back(QVariantMap{{QStringLiteral("id"), s(emu.id)},
                              {QStringLiteral("name"), s(emu.name)},
                              {QStringLiteral("preset"), s(emu.preset)},
                              {QStringLiteral("license"), s(emu.license)},
                              {QStringLiteral("repo"), qt(rancha::emulatorRepo(emu, host_))}});
  }
  return out;
}

QVariantMap EmulatorDownloadsBridge::job() const {
  if (job_.stage == Stage::None || !job_.emu) return {};
  return {{QStringLiteral("id"), job_.id},
          {QStringLiteral("name"), s(job_.emu->name)},
          {QStringLiteral("tag"), qt(job_.release.tag)},
          {QStringLiteral("version"), qt(job_.release.version)},
          {QStringLiteral("stage"), QString::fromLatin1(stageId(job_.stage))},
          {QStringLiteral("received"), static_cast<double>(job_.received)},
          {QStringLiteral("total"), static_cast<double>(job_.total)},
          {QStringLiteral("error"), job_.error}};
}

QVariantMap EmulatorDownloadsBridge::releases(const QString& id) const {
  const auto it = listings_.find(id);
  const bool known = it != listings_.end();
  const rancha::EmulatorDownload* emu = rancha::findEmulatorDownload(id.toStdString());
  // Only the newest stable release is offered (no version list): {} = none found yet.
  QVariantMap latest;
  const std::string have = emu ? currentVersion(*emu) : std::string();
  if (known) {
    if (const auto r = rancha::latestStableEmulatorRelease(it->second.releases)) {
      const bool installed = emu && isInstalled(*emu, r->version);
      latest = QVariantMap{{QStringLiteral("tag"), qt(r->tag)},
                           {QStringLiteral("version"), qt(r->version)},
                           {QStringLiteral("fileName"), qt(r->fileName)},
                           {QStringLiteral("size"), static_cast<double>(r->size)},
                           {QStringLiteral("date"), qt(r->date)},
                           {QStringLiteral("checked"), !r->checksum.empty()},
                           {QStringLiteral("installed"), installed},
                           // A newer version than the one downloaded (only for versions Rancha downloaded itself).
                           {QStringLiteral("update"), !have.empty() && !installed}};
    }
  }
  return {{QStringLiteral("fetched"), known && it->second.fetched},
          {QStringLiteral("loading"), known && it->second.loading},
          {QStringLiteral("error"), known ? it->second.error : QString()},
          {QStringLiteral("latest"), latest}};
}

QNetworkReply* EmulatorDownloadsBridge::get(const QUrl& url, std::shared_ptr<bool> blocked, qint64 from) {
  QNetworkRequest net{url};
  net.setTransferTimeout(kTimeoutMs);
  net.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));  // generic: nothing about the user
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  if (url.host() == QLatin1String("api.github.com")) net.setRawHeader("Accept", "application/vnd.github+json");
  // Going on from where an unfinished download stopped (Qt sends it the same way on every system)
  if (from > 0) net.setRawHeader("Range", QByteArray("bytes=") + QByteArray::number(from) + '-');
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

void EmulatorDownloadsBridge::refresh(const QString& id) {
  const rancha::EmulatorDownload* emu = rancha::findEmulatorDownload(id.toStdString());
  if (!emu || !rancha::emulatorOffered(*emu, host_)) return;
  Listing& listing = listings_[id];
  if (listing.loading) return;
  listing.loading = true;
  listing.error.clear();
  bump();
  auto blocked = std::make_shared<bool>(false);
  QNetworkReply* reply = get(QUrl(qt(rancha::emulatorReleasesUrl(*emu, host_))), blocked);
  connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
    if (received > kMaxListBytes) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, id, emu, blocked] {
    reply->deleteLater();
    Listing& listing = listings_[id];
    listing.loading = false;
    listing.fetched = true;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (*blocked || reply->error() != QNetworkReply::NoError || code < 200 || code > 299) {
      listing.error = code == 403 || code == 429
                          ? QStringLiteral("GitHub is limiting requests right now. Try again in a while.")
                          : QStringLiteral("Could not reach GitHub. Check the connection and try again.");
      return bump();
    }
    const QByteArray body = reply->readAll();
    const auto parsed = rancha::parseEmulatorReleases(
        *emu, host_, std::string_view(body.constData(), static_cast<std::size_t>(body.size())));
    if (!parsed) listing.error = QStringLiteral("GitHub's answer could not be read.");
    else listing.releases = *parsed;
    // Nightly pre-releases (PCSX2) can push every stable release out of the list: then GitHub's "latest" release,
    // which is always the newest stable one, is asked for too (the idea comes from Irori).
    if (parsed && !rancha::latestStableEmulatorRelease(*parsed)) {
      listing.loading = true;
      auto latestBlocked = std::make_shared<bool>(false);
      QNetworkReply* latest = get(QUrl(qt(rancha::emulatorLatestReleaseUrl(*emu, host_))), latestBlocked);
      connect(latest, &QNetworkReply::downloadProgress, this, [latest](qint64 received, qint64) {
        if (received > kMaxListBytes) latest->abort();
      });
      connect(latest, &QNetworkReply::finished, this, [this, latest, id, emu, latestBlocked] {
        latest->deleteLater();
        Listing& listing = listings_[id];
        listing.loading = false;
        const int code = latest->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (*latestBlocked || latest->error() != QNetworkReply::NoError || code < 200 || code > 299) {
          // 404 = the project has no stable release at all: nothing to offer, and that is not an error.
          if (code != 404)
            listing.error = code == 403 || code == 429
                                ? QStringLiteral("GitHub is limiting requests right now. Try again in a while.")
                                : QStringLiteral("Could not reach GitHub. Check the connection and try again.");
          return bump();
        }
        const QByteArray one = "[" + latest->readAll() + "]";
        const auto found = rancha::parseEmulatorReleases(
            *emu, host_, std::string_view(one.constData(), static_cast<std::size_t>(one.size())));
        if (!found) listing.error = QStringLiteral("GitHub's answer could not be read.");
        else
          for (const rancha::EmulatorRelease& r : *found) {
            const bool known = std::any_of(listing.releases.begin(), listing.releases.end(),
                                           [&](const rancha::EmulatorRelease& old) { return old.tag == r.tag; });
            if (!known) listing.releases.push_back(r);
          }
        bump();
      });
      return;
    }
    bump();
  });
}

double EmulatorDownloadsBridge::unfinished(const QString& id, const QString& tag) const {
  const auto it = listings_.find(id);
  if (it == listings_.end()) return 0;
  const std::string wanted = tag.toStdString();
  for (const rancha::EmulatorRelease& r : it->second.releases) {
    if (r.tag != wanted) continue;
    if (busy() && job_.id == id && job_.release.tag == r.tag) return 0;  // the one going on now
    const QFileInfo left(partPathOf(r));
    if (!left.isFile() || left.isSymLink() || r.size == 0 || left.size() > static_cast<qint64>(r.size)) return 0;
    return static_cast<double>(left.size());
  }
  return 0;
}

QString EmulatorDownloadsBridge::install(const QString& id, const QString& tag) {
  if (busy()) return QStringLiteral("Another emulator is being downloaded. Wait for it or cancel it.");
  const rancha::EmulatorDownload* emu = rancha::findEmulatorDownload(id.toStdString());
  const auto it = listings_.find(id);
  if (!emu || it == listings_.end()) return QStringLiteral("Look for the versions first.");
  const auto& list = it->second.releases;
  const std::string wanted = tag.toStdString();
  const auto found = std::find_if(list.begin(), list.end(), [&](const rancha::EmulatorRelease& r) { return r.tag == wanted; });
  if (found == list.end()) return QStringLiteral("This version is not in the list any more. Look again.");
  if (isInstalled(*emu, found->version)) return QStringLiteral("This version is already downloaded.");
  job_ = Job{};
  job_.id = id;
  job_.emu = emu;
  job_.release = *found;
  job_.stage = Stage::Downloading;
  job_.total = static_cast<qint64>(found->size);
  emit jobChanged();
  startDownload();
  return {};
}

void EmulatorDownloadsBridge::startDownload() {
  QDir().mkpath(folder_ + QStringLiteral("/.downloads"));
  const QString part = partPath();
  // What an earlier download of this same file left when it was cancelled or cut off (the part's name comes
  // from the version, so it is never another file). Only when GitHub gave the size: else it starts again.
  const qint64 expected = static_cast<qint64>(job_.release.size);
  const QFileInfo left(part);
  qint64 from = left.isFile() && !left.isSymLink() ? left.size() : 0;
  if (expected > 0 && from == expected) {  // all of it is there already: checked like a new download
    job_.received = from;
    emit jobChanged();
    if (job_.release.checksum.empty()) return startWork(std::nullopt);
    return fetchChecksum();
  }
  if (expected <= 0 || from > expected) from = 0;
  file_ = std::make_unique<QFile>(part);
  if (!file_->open(from > 0 ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate)) {
    file_.reset();
    return endJob(Stage::Failed, QStringLiteral("Could not write the download."));
  }
  job_.received = from;
  emit jobChanged();
  struct State {
    bool tooBig = false;
    bool writeFailed = false;
    bool badRange = false;
    bool started = false;  // the first part of the answer was looked at
  };
  auto state = std::make_shared<State>();
  auto blocked = std::make_shared<bool>(false);
  const qint64 limit = expected > 0 ? expected : kMaxUnknownSize;
  QNetworkReply* reply = get(QUrl(qt(job_.release.download)), blocked, from);
  reply_ = reply;
  lastEmit_.start();
  const auto drain = [this, reply, state, limit, from] {
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (status.isValid() && (status.toInt() < 200 || status.toInt() > 299)) {
      reply->readAll();  // an error page, not the file
      return;
    }
    if (!file_) return;
    if (!state->started && status.isValid()) {
      state->started = true;
      if (from > 0 && status.toInt() == 206) {
        // The rest must start right where the file stops
        const auto start = rancha::contentRangeStart(reply->rawHeader("Content-Range").toStdString());
        if (!start || *start != static_cast<std::uint64_t>(from)) {
          state->badRange = true;
          reply->abort();
          return;
        }
      } else if (from > 0) {
        file_->resize(0);  // the server sent the whole file again: written from the start
      }
    }
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    if (file_->size() + chunk.size() > limit) {
      state->tooBig = true;
      reply->abort();
      return;
    }
    if (file_->write(chunk) != chunk.size()) {
      state->writeFailed = true;
      reply->abort();
      return;
    }
    job_.received = file_->size();
    if (lastEmit_.elapsed() > 200) {
      lastEmit_.restart();
      emit jobChanged();
    }
  };
  connect(reply, &QNetworkReply::readyRead, this, drain);
  connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64, qint64 total) {
    if (total > 0 && job_.release.size == 0) job_.total = total;
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, state, blocked, drain, part] {
    if (!state->tooBig && !state->writeFailed && reply->error() == QNetworkReply::NoError) drain();
    reply->deleteLater();
    reply_ = nullptr;
    if (file_) {
      file_->close();
      file_.reset();
    }
    if (job_.cancelRequested) return endJob(Stage::Cancelled, {}, true);  // kept: Download goes on from here
    if (state->badRange) return endJob(Stage::Failed, QStringLiteral("GitHub sent the wrong part of the file. Press Download to start again."));
    if (state->tooBig) return endJob(Stage::Failed, QStringLiteral("The download is bigger than GitHub said, so it was stopped."));
    if (state->writeFailed) return endJob(Stage::Failed, QStringLiteral("Could not write the download (is the disk full?)."), true);
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (*blocked || reply->error() != QNetworkReply::NoError || code < 200 || code > 299)
      return endJob(Stage::Failed, QStringLiteral("The download stopped. Press Download to go on from where it stopped."),
                    !*blocked && code != 416);  // cut off: kept, so the next try goes on
    if (job_.release.size > 0 && QFileInfo(part).size() != static_cast<qint64>(job_.release.size))
      return endJob(Stage::Failed, QStringLiteral("The download is not complete. Press Download to go on from where it stopped."), true);
    if (job_.release.checksum.empty()) return startWork(std::nullopt);
    fetchChecksum();
  });
}

void EmulatorDownloadsBridge::fetchChecksum() {
  const std::optional<rancha::DigestKind> kind = rancha::digestKindOf(job_.release.checksum);
  if (!kind) return endJob(Stage::Failed, QStringLiteral("The checksum file of this version cannot be read."));
  job_.stage = Stage::Checking;
  emit jobChanged();
  auto blocked = std::make_shared<bool>(false);
  QNetworkReply* reply = get(QUrl(qt(job_.release.checksum)), blocked);
  reply_ = reply;
  connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
    if (received > kMaxChecksumBytes) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, blocked, kind] {
    reply->deleteLater();
    reply_ = nullptr;
    if (job_.cancelRequested) return endJob(Stage::Cancelled, {}, true);
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int code = status.toInt();
    if (*blocked || reply->error() != QNetworkReply::NoError || code < 200 || code > 299)
      return endJob(Stage::Failed, QStringLiteral("Could not get the checksum to check the download. Try again."), true);
    const QByteArray text = reply->readAll();
    const std::optional<std::string> digest = rancha::parseChecksumFile(
        std::string_view(text.constData(), static_cast<std::size_t>(text.size())), job_.release.fileName, *kind);
    if (!digest) return endJob(Stage::Failed, QStringLiteral("The checksum file does not list this download."));
    startWork(std::make_pair(*kind, *digest));
  });
}

void EmulatorDownloadsBridge::startWork(std::optional<std::pair<rancha::DigestKind, std::string>> digest) {
  const QString partQ = partPath();
  const fs::path part = fsPath(partQ);
  const fs::path staging = fsPath(folder_) / ".staging" / job_.release.folder;
  // Each version lives in "<id>/<version>", as Irori keeps them.
  const fs::path target = fsPath(folder_) / fromU8(job_.emu->id) / fromU8(job_.release.version);
  // The newest one downloaded so far stays as the older copy; any version before it is removed.
  std::vector<fs::path> before;
  for (const Installation& i : installationsOf(folder_, *job_.emu)) before.push_back(i.path);
  const std::string fileName = job_.release.fileName;
  const rancha::EmulatorDownload emu = *job_.emu;  // only pointers to fixed text
  const rancha::EmuHost host = host_;
  const std::optional<rancha::EmulatorPackage> package = rancha::emulatorPackageOf(fileName);

  job_.stage = Stage::Checking;
  emit jobChanged();
  work_ = std::make_shared<Work>();
  work_->fileSize = static_cast<std::uint64_t>(QFileInfo(partQ).size());
  const std::shared_ptr<Work> work = work_;
  worker_ = QThread::create([work, digest, partQ, part, staging, target, before, fileName, emu, host, package] {
    std::error_code ec;
    if (digest) {
      QFile file(partQ);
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
        work->error = QStringLiteral("The download does not match its published checksum, so it was thrown away. Try again.");
        return;
      }
    }

    work->done = 0;
    work->unpacking = true;
    fs::remove_all(staging, ec);  // a try that stopped half way
    fs::create_directories(staging.parent_path(), ec);
    if (!package) {
      work->error = QStringLiteral("Rancha cannot install this kind of file.");
      return;
    }
    if (*package == rancha::EmulatorPackage::AppImage) {
      if (!rancha::isSafeToolFolder(fileName)) {
        work->error = QStringLiteral("The download has a name Rancha does not trust.");
        return;
      }
      fs::create_directories(staging, ec);
      fs::rename(part, staging / fileName, ec);
      if (ec) {
        fs::remove_all(staging, ec);
        work->error = QStringLiteral("Could not move the download into place.");
        return;
      }
    } else {
      rancha::UnpackLimits limits;
      limits.zipAnd7z = true;
      limits.maxBytes = 8ull << 30;
      const rancha::UnpackResult result = rancha::unpackToolArchive(part, staging, 0, [work](std::uint64_t written) {
        work->done = written;
        return !work->cancel;
      }, limits);
      if (result.cancelled) {
        work->cancelled = true;
        return;
      }
      if (!result.ok) {
        work->error = QString::fromStdString(result.error);
        return;
      }
    }
    const std::string program = rancha::pickEmulatorProgram(emu, host, programCandidates(staging));
    if (program.empty()) {
      fs::remove_all(staging, ec);
      work->error = QStringLiteral("The download does not hold the emulator's program.");
      return;
    }
    makeRunnable(staging / fromU8(program));
    fs::create_directories(target.parent_path(), ec);
    fs::remove_all(target, ec);  // the same version again: the new copy replaces it
    fs::rename(staging, target, ec);
    if (ec) {
      fs::remove_all(staging, ec);
      work->error = QStringLiteral("Could not move the emulator into place.");
      return;
    }
    work->program = nativePath(target / fromU8(program));
    // The version used until now stays as the older copy, in case the new one has a problem; its settings entry
    // moves to the new program. Any version before it is removed, so only one older copy is ever kept.
    bool keptOne = false;
    for (const fs::path& folder : before) {
      if (folder == target) continue;
      if (!keptOne) {
        keptOne = true;
        const std::string oldProgram = rancha::pickEmulatorProgram(emu, host, programCandidates(folder));
        if (!oldProgram.empty()) work->replaces = nativePath(folder / fromU8(oldProgram));
        continue;
      }
      fs::remove_all(folder, ec);
    }
  });
  QThread* thread = worker_;
  connect(thread, &QThread::finished, this, [this, thread, work] {
    thread->deleteLater();
    if (worker_ == thread) worker_ = nullptr;
    if (work_ == work) work_.reset();
    tick_.stop();
    if (work->cancelled || job_.cancelRequested) return endJob(Stage::Cancelled, {}, true);  // the whole file is kept: checked again next time
    if (!work->error.isEmpty()) return endJob(Stage::Failed, work->error);
    endJob(Stage::Done);
    rescanInstalled();
    if (job_.emu) emit programReady(job_.id, s(job_.emu->name), s(job_.emu->preset), work->program, work->replaces);
  });
  tick_.start();
  thread->start();
}

void EmulatorDownloadsBridge::endJob(Stage stage, const QString& error, bool keepPart) {
  job_.stage = stage;
  job_.error = error;
  if (stage == Stage::Done) job_.received = job_.total;
  // A cancelled or cut-off download is kept so Download goes on from there (Settings > Storage can remove it);
  // a bad or finished one is not.
  if (!keepPart) QFile::remove(partPath());
  emit jobChanged();
}

void EmulatorDownloadsBridge::cancel() {
  if (!busy()) return;
  job_.cancelRequested = true;
  if (reply_) reply_->abort();
  if (work_) work_->cancel = true;
}

void EmulatorDownloadsBridge::dismiss() {
  if (busy()) return;
  job_ = Job{};
  emit jobChanged();
}

void EmulatorDownloadsBridge::rescanInstalled() {
  QVariantList list;
  for (const auto& emu : rancha::emulatorDownloads()) {
    bool first = true;
    for (const Installation& i : installationsOf(folder_, emu)) {
      const std::string program = rancha::pickEmulatorProgram(emu, host_, programCandidates(i.path));
      list.push_back(QVariantMap{
          {QStringLiteral("id"), s(emu.id)},
          {QStringLiteral("name"), s(emu.name)},
          {QStringLiteral("preset"), s(emu.preset)},
          {QStringLiteral("folder"), i.folder},
          {QStringLiteral("version"), qt(i.version)},
          {QStringLiteral("size"), static_cast<double>(folderSize(i.path))},
          {QStringLiteral("older"), !first},
          {QStringLiteral("program"), program.empty() ? QString() : nativePath(i.path / fromU8(program))}});
      first = false;
    }
  }
  installed_ = list;
  bump();
}

QString EmulatorDownloadsBridge::remove(const QString& folder) {
  // "<id>/<version>" or, from before, "<id>-<tag>": every part a safe name, and the folder one Rancha lists.
  const QStringList parts = folder.split(QLatin1Char('/'));
  const bool safe = !parts.isEmpty() && parts.size() <= 2 &&
                    std::all_of(parts.begin(), parts.end(), [](const QString& p) { return rancha::isSafeToolFolder(p.toStdString()); });
  const auto listed = std::find_if(installed_.begin(), installed_.end(), [&](const QVariant& v) {
    return v.toMap().value(QStringLiteral("folder")).toString() == folder;
  });
  if (!safe || listed == installed_.end()) return QStringLiteral("This is not a downloaded emulator.");
  if (busy() && job_.emu && listed->toMap().value(QStringLiteral("id")).toString() == s(job_.emu->id))
    return QStringLiteral("This emulator is being installed.");
  std::error_code ec;
  fs::remove_all(fsPath(folder_ + QLatin1Char('/') + folder), ec);  // never follows links
  if (parts.size() == 2) QDir(folder_).rmdir(parts.front());     // only when nothing else is left in it
  rescanInstalled();
  return ec ? QStringLiteral("Could not remove it all (is the emulator still running?).") : QString();
}

void EmulatorDownloadsBridge::openFolder() const {
  QDir().mkpath(folder_);
  QDesktopServices::openUrl(QUrl::fromLocalFile(folder_));
}
