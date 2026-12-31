#include "RetroArchDownloadsBridge.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "rancha/bios.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/download_cache.h"
#include "BiosFolders.h"
#include "rancha/retroarch_systems.h"
#include "rancha/tool_unpack.h"

namespace fs = std::filesystem;

namespace {

QString qt(const std::string& text) { return QString::fromStdString(text); }
fs::path fsPath(const QString& path) { return fs::path(path.toStdU16String()); }
fs::path fromU8(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }
QString nativePath(const fs::path& path) {
  return QDir::toNativeSeparators(QString::fromStdU16String(path.generic_u16string()));
}

constexpr int kTimeoutMs = 30000;                  // a request with no data for this long gives up
constexpr qint64 kMaxPageBytes = 2ll << 20;        // the stable index page
constexpr qint64 kMaxIndexBytes = 4ll << 20;       // the cores list
constexpr qint64 kMaxRetroArchBytes = 2ll << 30;   // RetroArch.7z is a few hundred MB
constexpr qint64 kMaxCoreBytes = 512ll << 20;      // the biggest cores are well under this

bool allowedUrl(const QUrl& url) { return rancha::isLibretroUrl(url.toString(QUrl::FullyEncoded).toStdString()); }

/// The real files in a folder and up to kMaxProgramDepth folders below it, relative, '/' between parts (UTF-8).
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

void makeRunnable(const fs::path& program) {
#ifndef _WIN32
  std::error_code ec;
  fs::permissions(program, fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec,
                  fs::perm_options::add, ec);
#else
  (void)program;
#endif
}

struct WorkState {
  std::atomic<bool> cancel{false};
  std::atomic<bool> unpacking{false};
  std::atomic<std::uint64_t> done{0};  // bytes checked, then bytes unpacked
  std::uint64_t fileSize = 0;
  QString error;    // read only after the thread finished
  QString program;  // the same
  bool cancelled = false;
};

rancha::UnpackResult unpack(WorkState& work, const fs::path& archive, const fs::path& dest) {
  rancha::UnpackLimits limits;
  limits.zipAnd7z = true;
  limits.maxBytes = 4ull << 30;
  std::error_code ec;
  fs::remove_all(dest, ec);  // a left-over from an earlier try; never follows links
  work.unpacking = true;
  work.done = 0;
  return rancha::unpackToolArchive(
      archive, dest, 0,
      [&work](std::uint64_t written) {
        work.done = written;
        return !work.cancel.load();
      },
      limits);
}

/// The CRC-32 of a file; false = it could not be read.
bool fileCrc32(const fs::path& path, std::uint32_t& sum) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::vector<char> buffer(1 << 16);
  sum = 0;
  while (in) {
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const std::streamsize n = in.gcount();
    if (n <= 0) break;
    sum = rancha::crc32Update(sum, buffer.data(), static_cast<std::size_t>(n));
  }
  return !in.bad();
}

/// Unpacks the core's zip, checks the core against the buildbot's CRC-32 and puts it in `coresDir`.
void installCoreFiles(WorkState& work, const fs::path& part, std::uint32_t crc, const fs::path& root,
                      const std::string& coreFile, const fs::path& coresDir) {
  const fs::path tmp = root / ".core-unpack";
  const auto result = unpack(work, part, tmp);
  if (result.cancelled) {
    work.cancelled = true;
    return;
  }
  if (!result.ok) {
    work.error = qt(result.error);
    return;
  }
  std::error_code ec;
  const fs::path file = tmp / fromU8(coreFile);
  if (!fs::is_regular_file(fs::symlink_status(file, ec))) {
    fs::remove_all(tmp, ec);
    work.error = QStringLiteral("The download has no %1 in it.").arg(qt(coreFile));
    return;
  }
  // The buildbot's CRC-32 is that of the core file inside the zip, not of the zip itself.
  std::uint32_t sum = 0;
  if (!fileCrc32(file, sum) || sum != crc) {
    fs::remove_all(tmp, ec);
    work.error = QStringLiteral("The core does not match the checksum the buildbot lists.");
    return;
  }
  ec.clear();
  fs::create_directories(coresDir, ec);
  const fs::path target = coresDir / fromU8(coreFile);
  ec.clear();
  fs::remove(target, ec);
  ec.clear();
  fs::rename(file, target, ec);
  if (ec) {  // another drive
    ec.clear();
    fs::copy_file(file, target, fs::copy_options::overwrite_existing, ec);
  }
  std::error_code ignore;
  fs::remove_all(tmp, ignore);
  if (ec) work.error = QStringLiteral("Could not put the core in its folder.");
}

/// Unpacks RetroArch into root/retroarch-<version> and moves the cores of the one it replaces over.
void installRetroArchFiles(WorkState& work, const fs::path& part, const fs::path& root, const std::string& version,
                           rancha::EmuHost host, const fs::path& oldCores) {
  const std::string folderName = rancha::retroArchFolderName(version);
  if (folderName.empty()) {
    work.error = QStringLiteral("This is not a RetroArch version.");
    return;
  }
  const fs::path tmp = root / fromU8(".unpack-" + folderName);
  const fs::path dest = root / fromU8(folderName);
  const auto result = unpack(work, part, tmp);
  if (result.cancelled) {
    work.cancelled = true;
    return;
  }
  if (!result.ok) {
    work.error = qt(result.error);
    return;
  }
  std::error_code ec;
  const std::string program = rancha::pickRetroArchProgram(host, programCandidates(tmp));
  if (program.empty()) {
    fs::remove_all(tmp, ec);
    work.error = QStringLiteral("No RetroArch program was found in the download.");
    return;
  }
  fs::remove_all(dest, ec);
  ec.clear();
  fs::rename(tmp, dest, ec);
  if (ec) {
    std::error_code ignore;
    fs::remove_all(tmp, ignore);
    work.error = QStringLiteral("Could not put RetroArch in its folder.");
    return;
  }
  const fs::path programPath = dest / fromU8(program);
  makeRunnable(programPath);
  work.program = nativePath(programPath);
  // Keep the cores that were downloaded for the version this one replaces.
  const fs::path newCores = programPath.parent_path() / "cores";
  if (!oldCores.empty() && fs::is_directory(fs::symlink_status(oldCores, ec))) {
    fs::create_directories(newCores, ec);
    for (fs::directory_iterator it(oldCores, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code sec;
      if (!fs::is_regular_file(it->symlink_status(sec))) continue;
      const fs::path target = newCores / it->path().filename();
      if (!fs::exists(fs::symlink_status(target, sec))) fs::rename(it->path(), target, sec);
    }
  }
}

}  // namespace

struct RetroArchDownloadsBridge::Work : WorkState {};

RetroArchDownloadsBridge::RetroArchDownloadsBridge(QObject* parent)
    : QObject(parent), host_(rancha::currentEmuHost()) {
  folder_ = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().tools() / "retroarch"));
  tick_.setInterval(250);
  connect(&tick_, &QTimer::timeout, this, [this] {
    if (!work_) return;
    job_.stage = work_->unpacking ? Stage::Unpacking : Stage::Checking;
    job_.received = static_cast<qint64>(work_->done.load());
    job_.total = job_.stage == Stage::Checking ? static_cast<qint64>(work_->fileSize) : 0;
    emit jobChanged();
  });
  rescan();
}

RetroArchDownloadsBridge::~RetroArchDownloadsBridge() {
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

const char* RetroArchDownloadsBridge::stageId(Stage stage) {
  switch (stage) {
    case Stage::None: return "";
    case Stage::Downloading: return "downloading";
    case Stage::Checking: return "checking";
    case Stage::Unpacking: return "unpacking";
    case Stage::Done: return "done";
    case Stage::Failed: return "failed";
    case Stage::Cancelled: return "cancelled";
  }
  return "";
}

bool RetroArchDownloadsBridge::busy() const {
  return job_.stage == Stage::Downloading || job_.stage == Stage::Checking || job_.stage == Stage::Unpacking;
}

QVariantList RetroArchDownloadsBridge::cores() const {
  QVariantList list;
  std::set<QString> listed;
  for (const auto& core : index_) {
    const QString id = qt(core.id);
    listed.insert(id);
    list.push_back(QVariantMap{{QStringLiteral("id"), id},
                               {QStringLiteral("date"), qt(core.date)},
                               {QStringLiteral("installed"), installedCores_.count(id) > 0}});
  }
  for (const QString& id : installedCores_) {
    if (listed.count(id)) continue;
    list.push_back(QVariantMap{{QStringLiteral("id"), id},
                               {QStringLiteral("date"), QString()},
                               {QStringLiteral("installed"), true}});
  }
  return list;
}

// The core Rancha downloads for a console: its first core the buildbot has for this platform (the
// recommended one when the list is not known yet).
static QString coreForSystem(const rancha::RetroArchSystem& system, const std::vector<rancha::LibretroCore>& index) {
  for (const std::string& core : system.cores) {
    for (const auto& offered : index) {
      if (offered.id == core) return QString::fromStdString(core);
    }
  }
  return system.cores.empty() ? QString() : QString::fromStdString(system.cores.front());
}

QVariantList RetroArchDownloadsBridge::systems() const {
  QVariantList list;
  for (const rancha::RetroArchSystem& s : rancha::retroArchSystems()) {
    bool installed = false;
    for (const std::string& core : s.cores) {
      if (installedCores_.count(qt(core)) > 0) installed = true;
    }
    list.push_back(QVariantMap{{QStringLiteral("id"), qt(s.id)},
                               {QStringLiteral("name"), qt(s.name)},
                               {QStringLiteral("maker"), qt(s.maker)},
                               {QStringLiteral("core"), coreForSystem(s, index_)},
                               {QStringLiteral("emulators"), [&s] {
                                  QStringList presets;
                                  for (const std::string& e : s.emulators) presets.push_back(QString::fromStdString(e));
                                  return presets;
                                }()},
                               {QStringLiteral("installed"), installed}});
  }
  return list;
}

QString RetroArchDownloadsBridge::installSystem(const QString& id) {
  const rancha::RetroArchSystem* system = rancha::findRetroArchSystem(id.toStdString());
  if (!system) return QStringLiteral("Rancha does not know this console.");
  const QString core = coreForSystem(*system, index_);
  if (core.isEmpty()) return QStringLiteral("No core is known for this console.");
  if (program_.isEmpty()) {  // no RetroArch yet: RetroArch first, then this console's core right after it
    const QString error = installRetroArch();
    if (error.isEmpty()) pendingSystem_ = id;
    return error;
  }
  return installCore(core);
}

QVariantMap RetroArchDownloadsBridge::job() const {
  if (job_.stage == Stage::None) return {};
  return {{QStringLiteral("kind"), job_.kind},
          {QStringLiteral("id"), job_.id},
          {QStringLiteral("name"), job_.name},
          {QStringLiteral("stage"), QString::fromUtf8(stageId(job_.stage))},
          {QStringLiteral("received"), static_cast<double>(job_.received)},
          {QStringLiteral("total"), static_cast<double>(job_.total)},
          {QStringLiteral("error"), job_.error}};
}

QNetworkReply* RetroArchDownloadsBridge::get(const QUrl& url, qint64 from) {
  QNetworkRequest net{url};
  net.setTransferTimeout(kTimeoutMs);
  net.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));  // generic: nothing about the user
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  // Going on from where an unfinished download stopped (Qt sends it the same way on every system)
  if (from > 0) net.setRawHeader("Range", QByteArray("bytes=") + QByteArray::number(from) + '-');
  QNetworkReply* reply = network_.get(net);
  connect(reply, &QNetworkReply::redirected, this, [reply](const QUrl& next) {
    if (allowedUrl(next)) {
      emit reply->redirectAllowed();
    } else {
      reply->setProperty("blocked", true);
      reply->abort();
    }
  });
  return reply;
}

void RetroArchDownloadsBridge::fetchText(const QUrl& url, qint64 maxBytes,
                                         std::function<void(const QByteArray&, const QString&)> done) {
  QNetworkReply* reply = get(url);
  auto data = std::make_shared<QByteArray>();
  connect(reply, &QIODevice::readyRead, this, [reply, data, maxBytes] {
    data->append(reply->readAll());
    if (data->size() > maxBytes) {
      reply->setProperty("tooBig", true);
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [reply, data, done] {
    reply->deleteLater();
    if (reply->property("tooBig").toBool()) return done({}, QStringLiteral("The libretro buildbot sent too much."));
    if (reply->property("blocked").toBool())
      return done({}, QStringLiteral("The libretro buildbot sent Rancha somewhere else."));
    if (reply->error() != QNetworkReply::NoError)
      return done({}, QStringLiteral("Could not reach the libretro buildbot."));
    data->append(reply->readAll());
    done(*data, {});
  });
}

void RetroArchDownloadsBridge::refresh() {
  if (pending_ > 0) return;
  pending_ = 2;
  listError_.clear();
  emit changed();
  auto finish = [this] {
    if (--pending_ == 0) fetched_ = true;
    emit changed();
  };
  fetchText(QUrl(QString::fromUtf8(rancha::kRetroArchStableIndex)), kMaxPageBytes,
            [this, finish](const QByteArray& data, const QString& error) {
              if (error.isEmpty()) {
                const auto version = rancha::latestRetroArchVersion(std::string_view(data.constData(), data.size()));
                if (version)
                  latest_ = qt(*version);
                else
                  listError_ = QStringLiteral("The libretro buildbot lists no RetroArch version.");
              } else {
                listError_ = error;
              }
              finish();
            });
  fetchText(QUrl(qt(rancha::libretroCoresIndexUrl(host_))), kMaxIndexBytes,
            [this, finish](const QByteArray& data, const QString& error) {
              if (error.isEmpty())
                index_ = rancha::parseLibretroIndex(std::string_view(data.constData(), data.size()), host_);
              else if (listError_.isEmpty())
                listError_ = error;
              finish();
            });
}

QString RetroArchDownloadsBridge::installRetroArch() {
  if (busy()) return QStringLiteral("Another download is running.");
  if (latest_.isEmpty()) return QStringLiteral("The newest RetroArch version is not known yet.");
  const std::string url = rancha::retroArchDownloadUrl(latest_.toStdString(), host_);
  if (url.empty()) return QStringLiteral("This is not a RetroArch version.");
  Job job;
  job.kind = QStringLiteral("retroarch");
  job.id = latest_;
  job.name = QStringLiteral("RetroArch ") + latest_;
  return startDownload(std::move(job), QUrl(qt(url)), kMaxRetroArchBytes);
}

QString RetroArchDownloadsBridge::installCore(const QString& id) {
  if (busy()) return QStringLiteral("Another download is running.");
  if (coresFolder_.isEmpty()) return QStringLiteral("Download RetroArch first.");
  const std::string want = id.toStdString();
  for (const auto& core : index_) {
    if (core.id != want) continue;
    Job job;
    job.kind = QStringLiteral("core");
    job.id = id;
    job.name = id;
    job.crc = core.crc32;
    return startDownload(std::move(job), QUrl(qt(rancha::libretroCoresBase(host_) + core.zipName)), kMaxCoreBytes);
  }
  return QStringLiteral("The libretro buildbot has no such core for this computer.");
}

QString RetroArchDownloadsBridge::startDownload(Job job, const QUrl& url, qint64 maxBytes) {
  if (!allowedUrl(url)) return QStringLiteral("Rancha only downloads from the libretro buildbot.");
  const QString downloads = folder_ + QStringLiteral("/.downloads");
  QDir().mkpath(downloads);
  // The part's name is fixed by what is downloaded: a core by its CRC from the buildbot's index, RetroArch by its
  // version. So what a cancelled or cut-off try left is only ever gone on with for the very same file.
  job.part = downloads + QLatin1Char('/') +
             (job.kind == QLatin1String("core")
                  ? job.id + QLatin1Char('-') + QString::number(job.crc, 16).rightJustified(8, QLatin1Char('0')) +
                        QStringLiteral(".zip")
                  : QStringLiteral("RetroArch-") + job.id + QStringLiteral(".7z"));
  const QFileInfo left(job.part);
  if (left.isSymLink()) QFile::remove(job.part);  // never written through a link
  qint64 from = left.isFile() && !left.isSymLink() ? left.size() : 0;
  if (from > maxBytes) from = 0;
  file_ = std::make_unique<QFile>(job.part);
  if (!file_->open(from > 0 ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate)) {
    file_.reset();
    return QStringLiteral("Could not write the download.");
  }
  job.stage = Stage::Downloading;
  job.received = from;
  job_ = std::move(job);
  cancelRequested_ = false;
  lastEmit_.start();
  struct State {
    qint64 from = 0;        // where this answer starts in the file
    bool started = false;   // the first part of the answer was looked at
    bool badRange = false;
  };
  auto state = std::make_shared<State>();
  state->from = from;
  QNetworkReply* reply = get(url, from);
  reply_ = reply;
  // Only a good answer is written: an error page must never be added to a kept part.
  const auto drain = [this, reply, state, maxBytes] {
    if (!file_) return;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (status.isValid() && (status.toInt() < 200 || status.toInt() > 299)) {
      reply->readAll();
      return;
    }
    if (!state->started && status.isValid()) {
      state->started = true;
      if (state->from > 0 && status.toInt() == 206) {
        // The rest must start right where the file stops
        const auto start = rancha::contentRangeStart(reply->rawHeader("Content-Range").toStdString());
        if (!start || *start != static_cast<std::uint64_t>(state->from)) {
          state->badRange = true;
          reply->abort();
          return;
        }
      } else if (state->from > 0) {
        file_->resize(0);  // the whole file came again: written from the start
        file_->seek(0);
        state->from = 0;
      }
    }
    file_->write(reply->readAll());
    if (file_->size() > maxBytes) {
      reply->setProperty("tooBig", true);
      reply->abort();
    }
  };
  connect(reply, &QIODevice::readyRead, this, drain);
  connect(reply, &QNetworkReply::downloadProgress, this, [this, state](qint64 received, qint64 total) {
    job_.received = state->from + received;
    job_.total = total > 0 ? state->from + total : 0;
    if (lastEmit_.elapsed() >= 200) {
      lastEmit_.restart();
      emit jobChanged();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, state, drain] {
    reply->deleteLater();
    reply_ = nullptr;
    if (file_) {
      if (reply->error() == QNetworkReply::NoError) drain();
      if (file_) file_->close();
    }
    const bool written = file_ && file_->error() == QFileDevice::NoError;
    file_.reset();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (cancelRequested_) return endJob(Stage::Cancelled, {}, true);  // kept: the next try goes on from here
    if (reply->property("tooBig").toBool()) return endJob(Stage::Failed, QStringLiteral("The download is too big."));
    if (reply->property("blocked").toBool())
      return endJob(Stage::Failed, QStringLiteral("The libretro buildbot sent Rancha somewhere else."));
    if (state->badRange)
      return endJob(Stage::Failed,
                    QStringLiteral("The libretro buildbot sent the wrong part of the file. Try again to start over."));
    // The rest was asked for, but all of it is there already: checked (a core by its CRC) like a new download.
    if (state->from > 0 && code == 416) return startWork();
    if (reply->error() != QNetworkReply::NoError)
      return endJob(Stage::Failed,
                    QStringLiteral("The download stopped: ") + reply->errorString() +
                        QStringLiteral(". Try again to go on from where it stopped."),
                    true);
    if (!written) return endJob(Stage::Failed, QStringLiteral("Could not write the download (is the disk full?)."), true);
    startWork();
  });
  emit jobChanged();
  return {};
}

void RetroArchDownloadsBridge::startWork() {
  auto work = std::make_shared<Work>();
  work_ = work;
  work->fileSize = static_cast<std::uint64_t>(QFileInfo(job_.part).size());
  const bool core = job_.kind == QLatin1String("core");
  job_.stage = core ? Stage::Checking : Stage::Unpacking;
  const fs::path part = fsPath(job_.part);
  const fs::path root = fsPath(folder_);
  const std::uint32_t crc = job_.crc;
  const std::string coreFile = rancha::libretroCoreFile(job_.id.toStdString(), host_);
  const fs::path coresDir = fsPath(coresFolder_);
  const std::string version = job_.id.toStdString();
  // Only cores in Rancha's own RetroArch move over; a system RetroArch's are left alone.
  const fs::path oldCores = installFolder_.isEmpty() ? fs::path() : fsPath(coresFolder_);
  const rancha::EmuHost host = host_;
  worker_ = QThread::create([work, core, part, root, crc, coreFile, coresDir, version, host, oldCores] {
    if (core)
      installCoreFiles(*work, part, crc, root, coreFile, coresDir);
    else
      installRetroArchFiles(*work, part, root, version, host, oldCores);
  });
  connect(worker_, &QThread::finished, this, [this, work] {
    worker_->deleteLater();
    worker_ = nullptr;
    work_.reset();
    tick_.stop();
    if (work->cancelled || cancelRequested_ || !work->error.isEmpty()) pendingSystem_.clear();
    if (work->cancelled || cancelRequested_) return endJob(Stage::Cancelled, {}, true);  // the whole file is kept
    if (!work->error.isEmpty()) return endJob(Stage::Failed, work->error);
    const bool retroArch = job_.kind == QLatin1String("retroarch");
    if (retroArch) {  // only the newest version is kept
      const QString keep = qt(rancha::retroArchFolderName(job_.id.toStdString()));
      const QStringList names = QDir(folder_).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
      for (const QString& name : names) {
        if (name == keep || !name.startsWith(QLatin1String("retroarch-"))) continue;
        std::error_code ec;
        fs::remove_all(fsPath(folder_) / fsPath(name), ec);
      }
    }
    rescan();
    endJob(Stage::Done);
    if (retroArch && !program_.isEmpty()) emit retroArchReady(program_);
    const QString next = pendingSystem_;
    pendingSystem_.clear();
    if (retroArch && !next.isEmpty()) {
      // After this job is fully over, so the core download is not "another download is running".
      QTimer::singleShot(0, this, [this, next] {
        const QString error = installSystem(next);
        if (!error.isEmpty()) qWarning("Could not start the core download: %s", qPrintable(error));
      });
    }
  });
  tick_.start();
  worker_->start();
  emit jobChanged();
}

void RetroArchDownloadsBridge::endJob(Stage stage, const QString& error, bool keepPart) {
  // A cancelled or cut-off download is kept so the next try goes on from there (Settings > Downloads can
  // remove it); a bad or finished one is not.
  if (!keepPart && !job_.part.isEmpty()) QFile::remove(job_.part);
  job_.stage = stage;
  job_.error = error;
  emit jobChanged();
}

void RetroArchDownloadsBridge::cancel() {
  if (!busy()) return;
  cancelRequested_ = true;
  if (reply_) reply_->abort();
  if (work_) work_->cancel = true;
}

void RetroArchDownloadsBridge::dismiss() {
  if (busy()) return;
  job_ = Job{};
  emit jobChanged();
}

QString RetroArchDownloadsBridge::removeCore(const QString& id) {
  const std::string file = rancha::libretroCoreFile(id.toStdString(), host_);
  if (file.empty() || coresFolder_.isEmpty()) return QStringLiteral("This is not a downloaded core.");
  if (busy() && job_.kind == QLatin1String("core") && job_.id == id) return QStringLiteral("This core is being installed.");
  std::error_code ec;
  fs::remove(fsPath(coresFolder_) / fromU8(file), ec);
  rescan();
  return ec ? QStringLiteral("Could not remove it (is RetroArch still running?).") : QString();
}

QString RetroArchDownloadsBridge::removeRetroArch() {
  if (installFolder_.isEmpty()) return QStringLiteral("RetroArch was not downloaded by Rancha.");
  if (busy()) return QStringLiteral("A download is running.");
  std::error_code ec;
  fs::remove_all(fsPath(folder_) / fsPath(installFolder_), ec);  // never follows links
  rescan();
  return ec ? QStringLiteral("Could not remove it all (is RetroArch still running?).") : QString();
}

void RetroArchDownloadsBridge::rescan() {
  installedVersion_.clear();
  installFolder_.clear();
  program_.clear();
  coresFolder_.clear();
  installedCores_.clear();
  const QStringList names = QDir(folder_).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
  for (const QString& name : names) {
    if (!name.startsWith(QLatin1String("retroarch-"))) continue;
    const std::string version = name.mid(10).toStdString();
    if (qt(rancha::retroArchFolderName(version)) != name) continue;
    if (!installedVersion_.isEmpty() && rancha::compareDottedVersions(version, installedVersion_.toStdString()) <= 0)
      continue;
    const fs::path folder = fsPath(folder_) / fsPath(name);
    const std::string program = rancha::pickRetroArchProgram(host_, programCandidates(folder));
    if (program.empty()) continue;
    const fs::path programPath = folder / fromU8(program);
    installedVersion_ = qt(version);
    installFolder_ = name;
    program_ = nativePath(programPath);
    coresFolder_ = nativePath(programPath.parent_path() / "cores");
  }
  // Without Rancha's own RetroArch, cores go where a system RetroArch keeps them (Rancha looks there too).
  if (coresFolder_.isEmpty() && host_ == rancha::EmuHost::Linux)
    coresFolder_ = QDir::homePath() + QStringLiteral("/.config/retroarch/cores");
  const QString suffix = host_ == rancha::EmuHost::Windows ? QStringLiteral("_libretro.dll")
                                                           : QStringLiteral("_libretro.so");
  const QStringList files = QDir(coresFolder_).entryList(QDir::Files);
  for (const QString& file : files) {
    if (!file.endsWith(suffix)) continue;
    const QString id = file.chopped(suffix.size());
    if (rancha::isSafeCoreId(id.toStdString())) installedCores_.insert(id);
  }
  emit changed();
}

void RetroArchDownloadsBridge::openFolder() const {
  const QString folder = installFolder_.isEmpty() ? folder_ : coresFolder_;
  QDir().mkpath(folder);
  QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

QString RetroArchDownloadsBridge::biosFolder() const {
  if (!program_.isEmpty()) {
    const QFileInfo program(program_);
    // The AppImage keeps its settings in "<AppImage>.home" (its HOME), the Windows build next to retroarch.exe.
    const QString home = program_ + QStringLiteral(".home");
    if (host_ == rancha::EmuHost::Linux && QFileInfo(home).isDir())
      return QDir::toNativeSeparators(home + QStringLiteral("/.config/retroarch/system"));
    if (host_ == rancha::EmuHost::Windows)
      return QDir::toNativeSeparators(program.absolutePath() + QStringLiteral("/system"));
  }
  if (host_ == rancha::EmuHost::Linux) return QDir::homePath() + QStringLiteral("/.config/retroarch/system");
  return {};
}

QString RetroArchDownloadsBridge::firmwareGuide(const QString& system) const {
  return QString::fromStdString(rancha::firmwareGuide(system.toStdString()));
}

QVariantMap RetroArchDownloadsBridge::biosOf(const QString& system) const {
  QVariantMap out;
  const rancha::BiosSpec* spec = rancha::findBiosSpec(system.toStdString());
  if (!spec) return out;  // {} = the console needs no BIOS
  // Rancha's folder for this console (R10h): copied into each emulator's BIOS folder when a game starts.
  const QString folder = ranchabios::consoleFolder(system);
  const rancha::ListFolder list = ranchabios::listFiles();
  // Files added before R10h went into RetroArch's system folder: the ones this folder does not have are copied here
  // (nothing is replaced, and nothing is taken away from RetroArch's folder).
  const QString old = QDir::fromNativeSeparators(biosFolder());
  if (!old.isEmpty() && !folder.isEmpty()) {
    for (const auto& copy : rancha::biosSyncPlan(spec->system, old.toStdString(), folder.toStdString(), list)) {
      QDir().mkpath(folder);
      if (!QFileInfo::exists(qt(copy.target))) QFile::copy(qt(copy.source), qt(copy.target));
    }
  }
  // The MD5 of each file that is there (BIOS files are small; anything bigger is not read).
  const rancha::FileMd5 md5 = [](const std::string& path) -> std::string {
    QFile file(QString::fromStdString(path));
    if (file.size() > 128LL * 1024 * 1024 || !file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Md5);
    if (!hash.addData(&file)) return {};
    return hash.result().toHex().toStdString();
  };
  const rancha::BiosStatus status = rancha::biosStatus(spec->system, folder.toStdString(), list, md5);
  static const char* states[] = {"none", "ready", "partial", "missing", "unverified"};
  static const char* rules[] = {"optional", "anyOf", "all"};
  out[QStringLiteral("state")] = QLatin1String(states[static_cast<int>(status.state)]);
  out[QStringLiteral("rule")] = QLatin1String(rules[static_cast<int>(spec->rule)]);
  out[QStringLiteral("folder")] = folder;
  QVariantList files;
  for (const auto& file : spec->files) {
    bool found = false;
    bool bad = false;
    for (const auto& name : status.found) found = found || name == file.name;
    for (const auto& name : status.bad) bad = bad || name == file.name;
    files.append(QVariantMap{{QStringLiteral("name"), qt(file.name)},
                             {QStringLiteral("region"), qt(file.region)},
                             {QStringLiteral("found"), found},
                             {QStringLiteral("bad"), bad}});  // there, but not a known good copy
  }
  out[QStringLiteral("files")] = files;
  return out;
}

QString RetroArchDownloadsBridge::addBios(const QString& system, const QList<QUrl>& files) {
  const QString folder = ranchabios::consoleFolder(system);
  if (folder.isEmpty() || !rancha::findBiosSpec(system.toStdString())) return tr("This console needs no BIOS.");
  if (!QDir().mkpath(folder)) return tr("Could not make the folder %1.").arg(folder);
  constexpr qint64 kMaxBios = 128LL * 1024 * 1024;  // the biggest BIOS sets are a few MB
  QStringList skipped;
  int copied = 0;
  for (const QUrl& url : files) {
    const QFileInfo source(url.toLocalFile());
    const std::string target = rancha::biosTargetName(system.toStdString(), source.fileName().toStdString());
    if (target.empty() || !source.isFile() || source.size() > kMaxBios) {
      skipped.append(source.fileName());
      continue;
    }
    const QString destination = folder + QLatin1Char('/') + qt(target);
    if (QFileInfo(destination).canonicalFilePath() == source.canonicalFilePath()) {
      ++copied;  // already in place
      continue;
    }
    QFile::remove(destination);
    if (!QFile::copy(source.absoluteFilePath(), destination)) return tr("Could not copy %1.").arg(source.fileName());
    ++copied;
  }
  emit changed();
  if (!skipped.isEmpty())
    return tr("Not a BIOS file of this console: %1").arg(skipped.join(QStringLiteral(", ")));
  if (copied == 0) return tr("No file was chosen.");
  return {};
}

void RetroArchDownloadsBridge::openBiosFolder(const QString& system) const {
  const QString folder = ranchabios::consoleFolder(system);
  if (folder.isEmpty()) return;
  QDir().mkpath(folder);
  QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

namespace {

// The MD5 of a file as lowercase hex, "" when it cannot be read or is too big for a BIOS file.
std::string fileMd5Hex(const std::string& path) {
  QFile file(QString::fromStdString(path));
  if (file.size() > qint64(rancha::kBiosHashLimit) || !file.open(QIODevice::ReadOnly)) return {};
  QCryptographicHash hash(QCryptographicHash::Md5);
  if (!hash.addData(&file)) return {};
  return hash.result().toHex().toStdString();
}

// Runs on the scan thread: finds the BIOS files under `root` and copies each into its console's folder inside
// `folder` (Rancha's BIOS folder, R10h).
QVariantMap scanBiosFolder(const QString& root, const QString& folder) {
  constexpr size_t kMaxFiles = 50000;  // a whole drive is not what the user meant
  std::vector<rancha::BiosScanFile> files;
  // Links are not followed, so a link back up the tree cannot loop.
  QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
  while (it.hasNext() && files.size() < kMaxFiles) {
    const QFileInfo info = it.nextFileInfo();
    files.push_back({info.absoluteFilePath().toStdString(), static_cast<unsigned long long>(info.size())});
  }
  const auto tr = [](const char* text) { return QCoreApplication::translate("RetroArchDownloadsBridge", text); };

  QVariantMap result;
  result["looked"] = int(files.size());
  result["tooMany"] = files.size() >= kMaxFiles;
  QVariantList copied;
  int kept = 0;
  QStringList failed;
  for (const auto& find : rancha::biosScan(files, fileMd5Hex)) {
    const QFileInfo source(QString::fromStdString(find.source));
    const QString console = qt(rancha::consoleBiosFolder(folder.toStdString(), find.system));
    if (console.isEmpty()) continue;
    const QString destination = console + QLatin1Char('/') + qt(find.target);
    const QFileInfo there(destination);
    if (there.exists()) {
      // Never put a copy that cannot be checked over a file the user already has, nor replace a good one.
      if (there.canonicalFilePath() == source.canonicalFilePath() || !find.checked ||
          rancha::biosMd5Known(find.system, find.target, fileMd5Hex(destination.toStdString()))) {
        ++kept;
        continue;
      }
    }
    QDir().mkpath(there.absolutePath());  // some BIOS files live in a subfolder
    QFile::remove(destination);
    if (!QFile::copy(source.absoluteFilePath(), destination)) {
      failed.append(qt(find.target));
      continue;
    }
    copied.append(QVariantMap{{"name", qt(find.target)}, {"system", qt(find.system)}, {"checked", find.checked}});
  }
  result["copied"] = copied;
  result["kept"] = kept;
  if (!failed.isEmpty()) result["error"] = tr("Could not copy %1.").arg(failed.join(QStringLiteral(", ")));
  return result;
}

}  // namespace

bool RetroArchDownloadsBridge::scanBios(const QUrl& url) {
  if (biosScanning_) return false;
  const QString root = url.toLocalFile();
  const QString folder = ranchabios::root();
  QString error;
  if (root.isEmpty() || !QFileInfo(root).isDir()) error = tr("Pick a folder to look in.");
  else if (!QDir().mkpath(folder)) error = tr("Could not make the folder %1.").arg(folder);
  if (!error.isEmpty()) {
    emit biosScanned(QVariantMap{{"error", error}});
    return true;
  }

  biosScanning_ = true;
  emit biosScanningChanged();
  auto result = std::make_shared<QVariantMap>();
  QThread* thread = QThread::create([root, folder, result]() { *result = scanBiosFolder(root, folder); });
  // `this` as the context: nothing is told when the bridge is gone before the scan ends.
  connect(thread, &QThread::finished, this, [this, result]() {
    biosScanning_ = false;
    emit biosScanningChanged();
    emit changed();  // the BIOS state of the consoles
    emit biosScanned(*result);
  });
  connect(thread, &QThread::finished, thread, &QObject::deleteLater);
  thread->start(QThread::LowPriority);
  return true;
}

QString RetroArchDownloadsBridge::openEmulator(const QString& program) {
  // RetroArch's own menu is where its settings and each core's options are changed.
  const QString path = program.isEmpty() ? program_ : program;
  if (path.isEmpty()) return tr("Download RetroArch first.");
  if (!QFileInfo(path).isFile()) return tr("%1 is not there any more.").arg(path);
  rancha::EmulatorProfile profile;  // the console BIOS files RetroArch does not have yet (R10h)
  profile.retroarch = true;
  profile.exe = path.toStdString();
  ranchabios::copyBeforeStart(profile);
  if (!QProcess::startDetached(path, {}, QFileInfo(path).absolutePath())) return tr("Could not open %1.").arg(path);
  return {};
}
