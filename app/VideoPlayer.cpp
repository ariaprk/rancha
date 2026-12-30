#include "VideoPlayer.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#include "MusicPlayer.h"
#include "VideoPreview.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"

#if RANCHA_HAVE_MPV
#include <mpv/client.h>
#endif

namespace {

QString fromStd(const std::string& s) { return QString::fromStdString(s); }

QString fileTitle(const QString& path) {
  const QFileInfo info(path);
  const QString name = info.completeBaseName();
  return name.isEmpty() ? info.fileName() : name;
}

QString localPathOf(const QVariant& value) {
  if (value.typeId() == QMetaType::QUrl) return value.toUrl().toLocalFile();
  QString text = value.toString();
  if (text.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) text = QUrl(text).toLocalFile();
  return text;
}

QString localPathOf(const QString& text) {
  QString path = text;
  if (path.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) path = QUrl(path).toLocalFile();
  return path;
}

/// 0 = off/no; a track id for a number; `fallback` for "auto" or anything else.
int parseTrackId(const QString& text, int fallback) {
  const QString clean = text.trimmed();
  if (clean.isEmpty() || clean.compare(QLatin1String("no"), Qt::CaseInsensitive) == 0) return 0;
  bool ok = false;
  const int id = clean.toInt(&ok);
  return ok && id > 0 ? id : fallback;
}

QString mpvErrorText(int code) {
#if RANCHA_HAVE_MPV
  const char* text = mpv_error_string(code);
  return text ? QString::fromUtf8(text) : QString::number(code);
#else
  return QString::number(code);
#endif
}

QString normalizeHexColor(const QString& value) {
  const QString text = value.trimmed();
  if (text.size() != 7 || text.front() != QLatin1Char('#')) return {};
  for (int i = 1; i < text.size(); ++i) {
    const QChar c = text.at(i);
    const bool hex = (c >= QLatin1Char('0') && c <= QLatin1Char('9')) ||
                     (c >= QLatin1Char('a') && c <= QLatin1Char('f')) ||
                     (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
    if (!hex) return {};
  }
  return text.toUpper();
}

QString formatSize(qint64 bytes) {
  if (bytes <= 0) return {};
  if (bytes >= 1024LL * 1024 * 1024)
    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 2) + QStringLiteral(" GB");
  if (bytes >= 1024LL * 1024)
    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 1) + QStringLiteral(" MB");
  if (bytes >= 1024) return QString::number(static_cast<double>(bytes) / 1024.0, 'f', 0) + QStringLiteral(" KB");
  return QString::number(bytes) + QStringLiteral(" B");
}

QString formatRate(qint64 bitsPerSecond) {
  if (bitsPerSecond <= 0) return {};
  if (bitsPerSecond >= 1000000)
    return QString::number(static_cast<double>(bitsPerSecond) / 1000000.0, 'f', 1) + QStringLiteral(" Mbps");
  if (bitsPerSecond >= 1000)
    return QString::number(static_cast<double>(bitsPerSecond) / 1000.0, 'f', 0) + QStringLiteral(" kbps");
  return QString::number(bitsPerSecond) + QStringLiteral(" bps");
}

QString stateFilePath(const std::filesystem::path& path) { return QString::fromStdU16String(path.u16string()); }

bool isAllowedAspect(const QString& value) {
  return value == QLatin1String("auto") || value == QLatin1String("16:9") || value == QLatin1String("4:3") ||
         value == QLatin1String("21:9") || value == QLatin1String("1:1") || value == QLatin1String("9:16");
}

bool isAutoHwdec(const QString& mode) {
  return mode == QLatin1String("auto-safe") || mode == QLatin1String("auto");
}

// The hardware decoders worth trying, best first. Auto modes are resolved to explicit APIs instead of handing
// libmpv "auto-safe": some libmpv builds try Vulkan video decoding first with the libmpv render API, which can
// leave the built-in player on a black frame. On Linux VA-API (or NVDEC on NVIDIA) is the reliable path.
QStringList autoHwdecCandidates() {
#if defined(Q_OS_LINUX)
  bool renderNode = false;
  QDir dri(QStringLiteral("/dev/dri"));
  if (dri.exists()) {
    renderNode = !dri.entryList(QStringList{QStringLiteral("renderD*")}, QDir::System | QDir::Files).isEmpty();
  }
  if (!renderNode) return {QStringLiteral("no")};
  bool nvidia = false;
  QDir drm(QStringLiteral("/sys/class/drm"));
  if (drm.exists()) {
    for (const QString& card : drm.entryList(QStringList{QStringLiteral("card*")}, QDir::Dirs | QDir::System)) {
      if (card.contains(QLatin1Char('-'))) continue;
      QFile vendor(QStringLiteral("/sys/class/drm/%1/device/vendor").arg(card));
      if (!vendor.open(QIODevice::ReadOnly)) continue;
      if (QString::fromLatin1(vendor.readAll()).trimmed().compare(QLatin1String("0x10de"), Qt::CaseInsensitive) == 0) {
        nvidia = true;
        break;
      }
    }
  }
  if (nvidia) return {QStringLiteral("nvdec"), QStringLiteral("vaapi")};
  return {QStringLiteral("vaapi")};
#elif defined(Q_OS_WIN)
  return {QStringLiteral("d3d11va"), QStringLiteral("dxva2")};
#elif defined(Q_OS_MACOS)
  return {QStringLiteral("videotoolbox")};
#else
  return {};
#endif
}

QStringList hwdecCandidates(const std::string& setting, bool fallback) {
  const QString mode = QString::fromStdString(setting);
  if (mode == QLatin1String("no")) return {QStringLiteral("no")};
  QStringList out;
  if (isAutoHwdec(mode)) {
    out = autoHwdecCandidates();
    // Auto always ends in software so a broken GPU driver cannot leave the player without a picture.
    if (!out.contains(QStringLiteral("no"))) out << QStringLiteral("no");
    return out;
  }
  out << mode;
  if (fallback) out << QStringLiteral("no");
  return out;
}

std::mutex g_frameMutex;
std::atomic<bool> g_frameQueued{false};
constexpr std::uint64_t kScreenshotReplyId = 0x52414e4348415348ULL;

// Property readers for the snapshot worker (libmpv calls are thread-safe; these never touch QObject state).
QString mpvGetString(mpv_handle* handle, const QString& name) {
#if RANCHA_HAVE_MPV
  if (!handle) return {};
  char* text = mpv_get_property_string(handle, name.toUtf8().constData());
  if (!text) return {};
  const QString out = QString::fromUtf8(text);
  mpv_free(text);
  return out;
#else
  (void)handle;
  (void)name;
  return {};
#endif
}

QString mpvGetString(mpv_handle* handle, const char* name) { return mpvGetString(handle, QString::fromLatin1(name)); }

double mpvGetDouble(mpv_handle* handle, const char* name, double fallback = 0.0) {
#if RANCHA_HAVE_MPV
  if (!handle) return fallback;
  double value = 0.0;
  if (mpv_get_property(handle, name, MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) return value;
  const QString text = mpvGetString(handle, name);
  if (text.isEmpty()) return fallback;
  bool ok = false;
  const double parsed = text.toDouble(&ok);
  return ok && std::isfinite(parsed) ? parsed : fallback;
#else
  (void)handle;
  (void)name;
  return fallback;
#endif
}

double mpvGetDouble(mpv_handle* handle, const QString& name, double fallback = 0.0) {
  return mpvGetDouble(handle, name.toUtf8().constData(), fallback);
}

int mpvGetInt(mpv_handle* handle, const char* name, int fallback = 0) {
#if RANCHA_HAVE_MPV
  if (!handle) return fallback;
  int64_t value = 0;
  if (mpv_get_property(handle, name, MPV_FORMAT_INT64, &value) >= 0) return static_cast<int>(value);
  const QString text = mpvGetString(handle, name);
  if (text.isEmpty()) return fallback;
  bool ok = false;
  const int parsed = text.toInt(&ok);
  return ok ? parsed : fallback;
#else
  (void)handle;
  (void)name;
  return fallback;
#endif
}

int mpvGetInt(mpv_handle* handle, const QString& name, int fallback = 0) {
  return mpvGetInt(handle, name.toUtf8().constData(), fallback);
}

std::int64_t mpvGetInt64(mpv_handle* handle, const char* name, std::int64_t fallback = 0) {
#if RANCHA_HAVE_MPV
  if (!handle) return fallback;
  int64_t value = 0;
  if (mpv_get_property(handle, name, MPV_FORMAT_INT64, &value) >= 0) return static_cast<std::int64_t>(value);
  const QString text = mpvGetString(handle, name);
  bool ok = false;
  const qlonglong parsed = text.toLongLong(&ok);
  return ok ? static_cast<std::int64_t>(parsed) : fallback;
#else
  (void)handle;
  (void)name;
  return fallback;
#endif
}

bool mpvGetFlag(mpv_handle* handle, const char* name, bool fallback = false) {
#if RANCHA_HAVE_MPV
  if (!handle) return fallback;
  int value = 0;
  if (mpv_get_property(handle, name, MPV_FORMAT_FLAG, &value) >= 0) return value != 0;
  const QString text = mpvGetString(handle, name);
  if (text.isEmpty()) return fallback;
  if (text.compare(QLatin1String("yes"), Qt::CaseInsensitive) == 0 || text == QLatin1String("1") ||
      text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
    return true;
  if (text.compare(QLatin1String("no"), Qt::CaseInsensitive) == 0 || text == QLatin1String("0") ||
      text.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
    return false;
  return fallback;
#else
  (void)handle;
  (void)name;
  return fallback;
#endif
}

bool mpvGetFlag(mpv_handle* handle, const QString& name, bool fallback = false) {
  return mpvGetFlag(handle, name.toUtf8().constData(), fallback);
}

QString translated(const char* text) { return QCoreApplication::translate("VideoPlayer", text); }

bool chapterTitleIsIntro(const QString& title) {
  const QString t = title.trimmed().toLower();
  if (t.isEmpty()) return false;
  static const QRegularExpression re(QStringLiteral(R"(\b(intro|opening|op\b|opening credits)\b)"));
  return re.match(t).hasMatch();
}

bool chapterTitleIsOutro(const QString& title) {
  const QString t = title.trimmed().toLower();
  if (t.isEmpty()) return false;
  static const QRegularExpression re(QStringLiteral(R"(\b(outro|ending|end credits|credits|ed\b)\b)"));
  return re.match(t).hasMatch();
}

QString skipRangeKey(const QString& kind) {
  if (kind == QLatin1String("introStart")) return QStringLiteral("introStart");
  if (kind == QLatin1String("introEnd")) return QStringLiteral("introEnd");
  if (kind == QLatin1String("outroStart")) return QStringLiteral("outroStart");
  if (kind == QLatin1String("outroEnd")) return QStringLiteral("outroEnd");
  return {};
}

}  // namespace

VideoPlayer* VideoPlayer::instance() { return s_instance; }

void VideoPlayer::renderContextAlive() { ++s_renderContexts; }
void VideoPlayer::renderContextDead() { --s_renderContexts; }
bool VideoPlayer::renderContextReady() { return s_renderContexts.load() > 0; }

void VideoPlayer::requestFrame() {
  if (g_frameQueued.exchange(true)) return;
  std::lock_guard<std::mutex> lock(g_frameMutex);
  VideoPlayer* player = s_instance;
  if (!player) {
    g_frameQueued.store(false);
    return;
  }
  const bool posted = QMetaObject::invokeMethod(
      player,
      [] {
        g_frameQueued.store(false);
        if (s_instance) emit s_instance->frameReady();
      },
      Qt::QueuedConnection);
  if (!posted) g_frameQueued.store(false);
}

VideoPlayer::VideoPlayer(QObject* parent) : QObject(parent) {
  {
    std::lock_guard<std::mutex> lock(g_frameMutex);
    s_instance = this;
  }
  loadSettings();
  loadProgress();
  loadProfiles();
#if RANCHA_HAVE_MPV
  handle_ = createHandle();
#endif
  preview_ = new VideoPreview(this);
  connect(preview_, &VideoPreview::ready, this, [this](double seconds, const QString& fileUrl) {
    // Drop a thumbnail that belongs to a file the user already left.
    if (previewRequestPath_.isEmpty() || previewRequestPath_ != currentPath()) return;
    emit previewReady(seconds, fileUrl);
  });
  if (!handle_) {
    error_ = tr("The video player could not start (libmpv is missing or failed).");
  } else {
    applySettingsToMpv();
  }
  settingsSave_.setSingleShot(true);
  settingsSave_.setInterval(350);
  connect(&settingsSave_, &QTimer::timeout, this, &VideoPlayer::saveSettingsNow);
  progressTick_.setInterval(5000);
  connect(&progressTick_, &QTimer::timeout, this, [this] {
    if (active_ && loaded_ && !paused_ && !ended_ && !loading_ && settings_.resumePlayback) saveCurrentProgress();
  });
  // mpv drops the video track when a file is loaded while vo=libmpv has no render context yet (the video
  // surface is created one frame after the player becomes active). Wait briefly for VideoSurface to make it.
  loadWait_.setInterval(20);
  connect(&loadWait_, &QTimer::timeout, this, [this] {
    if (!loading_ || !active_) {
      loadWait_.stop();
      return;
    }
    if (!renderContextReady() && loadWaitTries_ < 60) {
      ++loadWaitTries_;
      return;
    }
    loadWait_.stop();
    loadCurrent();
  });
}

VideoPlayer::~VideoPlayer() {
  {
    std::lock_guard<std::mutex> lock(g_frameMutex);
    if (s_instance == this) s_instance = nullptr;
  }
  if (settingsSave_.isActive()) saveSettingsNow();
  if (loaded_ && !loading_ && settings_.resumePlayback) {
    saveCurrentProgress();
    saveProgressNow();
  }
#if RANCHA_HAVE_MPV
  if (handle_) {
    mpv_set_wakeup_callback(handle_, nullptr, nullptr);
    // The renderer belongs to the scene graph and may be destroyed after the QML engine, and a snapshot
    // worker may still be reading properties. Never free the mpv handle underneath either one; the process
    // is ending anyway.
    if (s_renderContexts.load() == 0 && s_snapshotReaders.load() == 0) mpv_terminate_destroy(handle_);
    else qWarning("VideoPlayer: video output or a property reader is still alive at shutdown; leaving libmpv to the OS");
    handle_ = nullptr;
  }
#endif
}

// ---- settings and resume points -------------------------------------------------------------------------------

void VideoPlayer::loadSettings() {
  try {
    const QString path = stateFilePath(rancha::dataPaths().videoSettings());
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QByteArray data = file.readAll();
    settings_ = rancha::sanitizeVideoSettings(nlohmann::json::parse(data.constData(), data.constData() + data.size()));
  } catch (const std::exception& error) {
    qWarning("Could not read the video settings, using defaults: %s", error.what());
  }
}

void VideoPlayer::saveSettingsNow() {
  try {
    const QString path = stateFilePath(rancha::dataPaths().videoSettings());
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    const std::string text = rancha::videoSettingsToJson(settings_).dump(2);
    file.write(text.data(), static_cast<qint64>(text.size()));
    file.commit();
  } catch (const std::exception& error) {
    qWarning("Could not save the video settings: %s", error.what());
  }
}

void VideoPlayer::scheduleSettingsSave() { settingsSave_.start(); }

void VideoPlayer::loadProgress() {
  try {
    const QString path = stateFilePath(rancha::dataPaths().videoProgress());
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QByteArray data = file.readAll();
    positions_ = rancha::sanitizeVideoPositions(nlohmann::json::parse(data.constData(), data.constData() + data.size()));
  } catch (const std::exception& error) {
    qWarning("Could not read the video progress, starting fresh: %s", error.what());
  }
}

void VideoPlayer::saveProgressNow() {
  try {
    const QString path = stateFilePath(rancha::dataPaths().videoProgress());
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    const std::string text = rancha::videoPositionsToJson(positions_).dump(2);
    file.write(text.data(), static_cast<qint64>(text.size()));
    file.commit();
  } catch (const std::exception& error) {
    qWarning("Could not save the video progress: %s", error.what());
  }
}

void VideoPlayer::saveCurrentProgress() {
  if (!loaded_ || loading_ || currentIndex_ < 0 || currentIndex_ >= static_cast<int>(playlist_.size())) return;
  if (!settings_.resumePlayback) return;
  const QString path = currentPath();
  if (path.isEmpty()) return;
  if (duration_ <= 0 && position_ < rancha::kVideoResumeStartSeconds) return;
  rancha::rememberVideoPosition(positions_, path.toStdString(), position_, duration_,
                                QDateTime::currentMSecsSinceEpoch());
  saveProgressNow();
}

// ---- libmpv ---------------------------------------------------------------------------------------------------

mpv_handle* VideoPlayer::createHandle() {
#if RANCHA_HAVE_MPV
  std::setlocale(LC_NUMERIC, "C");  // libmpv refuses to start under a locale with a decimal comma
  mpv_handle* h = mpv_create();
  if (!h) return nullptr;
  static constexpr std::pair<const char*, const char*> kOptions[] = {
      {"vo", "libmpv"},          {"gpu-api", "opengl"},     {"audio-client-name", "Rancha"},
      {"terminal", "no"},        {"config", "no"},          {"load-scripts", "no"},
      {"ytdl", "no"},            {"idle", "yes"},           {"keep-open", "yes"},
      {"osd-level", "0"},        {"input-default-bindings", "no"}, {"input-vo-keyboard", "no"},
      {"input-cursor", "no"},    {"input-terminal", "no"},  {"volume-max", "100"},
      {"embeddedfonts", "yes"},  {"framedrop", "vo"},       {"audio-pitch-correction", "yes"},
  };
  for (const auto& [key, value] : kOptions) mpv_set_option_string(h, key, value);
  if (mpv_initialize(h) < 0) {
    mpv_terminate_destroy(h);
    return nullptr;
  }
  if (settings_.mpvLog) mpv_request_log_messages(h, "info");
  static constexpr const char* kObserved[] = {
      "time-pos", "duration", "pause", "paused-for-cache", "eof-reached",
      "track-list", "chapter-list", "chapter", "sid", "aid", "secondary-sid", "secondary-sub-text",
      "hwdec-current", "path",
  };
  for (const char* name : kObserved) {
    const bool text = std::string_view(name) == "sid" || std::string_view(name) == "aid" ||
                      std::string_view(name) == "secondary-sid" || std::string_view(name) == "hwdec-current" ||
                      std::string_view(name) == "secondary-sub-text" || std::string_view(name) == "path";
    const bool none = std::string_view(name) == "track-list" || std::string_view(name) == "chapter-list";
    const bool flag = std::string_view(name) == "pause" || std::string_view(name) == "paused-for-cache" ||
                      std::string_view(name) == "eof-reached";
    const bool number = std::string_view(name) == "time-pos" || std::string_view(name) == "duration";
    mpv_observe_property(h, 0, name,
                         none ? MPV_FORMAT_NONE
                              : flag ? MPV_FORMAT_FLAG
                                     : number ? MPV_FORMAT_DOUBLE
                                              : text ? MPV_FORMAT_STRING : MPV_FORMAT_INT64);
  }
  mpv_set_wakeup_callback(
      h,
      [](void* ctx) {
        auto* self = static_cast<VideoPlayer*>(ctx);
        QMetaObject::invokeMethod(self, [self] { self->drain(); }, Qt::QueuedConnection);
      },
      this);
  return h;
#else
  return nullptr;
#endif
}

void VideoPlayer::setString(const char* name, const QString& value) {
#if RANCHA_HAVE_MPV
  if (!handle_) return;
  mpv_set_property_string(handle_, name, value.toUtf8().constData());
#else
  (void)name;
  (void)value;
#endif
}

void VideoPlayer::setDouble(const char* name, double value) {
#if RANCHA_HAVE_MPV
  if (!handle_) return;
  mpv_set_property(handle_, name, MPV_FORMAT_DOUBLE, &value);
#else
  (void)name;
  (void)value;
#endif
}

void VideoPlayer::setFlag(const char* name, bool value) {
#if RANCHA_HAVE_MPV
  if (!handle_) return;
  int flag = value ? 1 : 0;
  mpv_set_property(handle_, name, MPV_FORMAT_FLAG, &flag);
#else
  (void)name;
  (void)value;
#endif
}

int VideoPlayer::command(const QStringList& args) {
#if RANCHA_HAVE_MPV
  if (!handle_ || args.isEmpty()) return -1;
  QList<QByteArray> bytes;
  bytes.reserve(args.size());
  for (const QString& arg : args) bytes.append(arg.toUtf8());
  std::vector<const char*> argv;
  argv.reserve(static_cast<std::size_t>(bytes.size()) + 1);
  for (const QByteArray& arg : bytes) argv.push_back(arg.constData());
  argv.push_back(nullptr);
  return mpv_command(handle_, argv.data());
#else
  (void)args;
  return -1;
#endif
}

void VideoPlayer::applyVolume() {
  if (!handle_) return;
  setDouble("volume", static_cast<double>(settings_.volume));
  setFlag("mute", settings_.muted);
}

void VideoPlayer::applySubtitleStyle() {
  if (!handle_) return;
  const QString color = normalizeHexColor(fromStd(settings_.subColor));
  setString("sub-color", color.isEmpty() ? QStringLiteral("#FFFFFF") : color);
  const int alpha = std::clamp(static_cast<int>(std::lround(settings_.subBackground * 2.55)), 0, 255);
  const QString background = (QStringLiteral("#%1").arg(alpha, 2, 16, QLatin1Char('0')) + QStringLiteral("000000")).toUpper();
  setString("sub-back-color", background);
  setString("sub-border-style", settings_.subBackground > 0 ? QStringLiteral("background-box")
                                                             : QStringLiteral("outline-and-shadow"));
  setString("sub-outline-color", QStringLiteral("#FF000000"));
  setDouble("sub-outline-size", settings_.subOutline);
  setDouble("sub-font-size", settings_.subFontSize);
  setDouble("sub-scale", settings_.subScale);
  setDouble("sub-pos", settings_.subPos);
  setFlag("sub-bold", settings_.subBold);
  setString("sub-ass-override", settings_.forceSubStyle ? QStringLiteral("force") : QStringLiteral("scale"));
  // The second subtitle has its own style controls in QML, so mpv only decodes its track and supplies the text.
  setFlag("secondary-sub-visibility", false);
  setString("secondary-sub-ass-override", QStringLiteral("no"));
}

void VideoPlayer::applySubtitleTiming() {
  if (!handle_) return;
  setDouble("sub-delay", subDelay_);
  setDouble("secondary-sub-delay", sub2Delay_);
  setDouble("audio-delay", audioDelay_);
}

void VideoPlayer::applyVideoAdjustments() {
  if (!handle_) return;
  setDouble("video-zoom", zoom_);
  setDouble("video-pan-x", panX_);
  setDouble("video-pan-y", panY_);
  setString("video-rotate", QString::number(rotation_));
  setString("video-aspect-override", aspect_ == QLatin1String("auto") ? QStringLiteral("no") : aspect_);
  setString("deinterlace", deinterlace_);
  setDouble("brightness", brightness_);
  setDouble("contrast", contrast_);
  setDouble("saturation", saturation_);
  setDouble("gamma", gamma_);
  setDouble("hue", hue_);
}

void VideoPlayer::applySettingsToMpv() {
  if (!handle_) return;
  applyVolume();
  setDouble("speed", settings_.speed);
  if (hwdecQueue_.isEmpty()) {
    hwdecQueue_ = hwdecCandidates(settings_.hwdec, settings_.hwdecFallback);
    hwdecQueueIndex_ = 0;
  }
  setString("hwdec", hwdecQueue_.value(hwdecQueueIndex_, QStringLiteral("no")).toUtf8().constData());
  setString("sub-auto", settings_.autoLoadSubs ? QStringLiteral("fuzzy") : QStringLiteral("no"));
  applySubtitleStyle();
  applySubtitleTiming();
  applyVideoAdjustments();
  applyHdrAndToneMapping();
  applyAudioOutput();
  applyAudioOnly();
}

void VideoPlayer::applyHdrAndToneMapping() {
  if (!handle_) return;
  static const QStringList allowed{QStringLiteral("auto"),    QStringLiteral("clip"),   QStringLiteral("mobius"),
                                   QStringLiteral("reinhard"), QStringLiteral("hable"), QStringLiteral("gamma"),
                                   QStringLiteral("linear"),   QStringLiteral("spline"), QStringLiteral("bt.2390"),
                                   QStringLiteral("bt.2446a"), QStringLiteral("st2094-40"), QStringLiteral("st2094-10")};
  QString curve = fromStd(settings_.toneMapping);
  if (!allowed.contains(curve)) curve = QStringLiteral("auto");
  setString("tone-mapping", curve);
  setString("target-peak", settings_.targetPeak > 0 ? QString::number(settings_.targetPeak) : QStringLiteral("auto"));
  setFlag("hdr-compute-peak", settings_.hdrComputePeak);
}

void VideoPlayer::applyAudioOutput() {
  if (!handle_) return;
  const QString device = fromStd(settings_.audioDevice);
  setString("audio-device", device.isEmpty() ? QStringLiteral("auto") : device);
  applyAudioFilters();
}

void VideoPlayer::applyAudioFilters() {
  if (!handle_) return;
  QStringList filters;
  if (settings_.equalizerOn) {
    static constexpr int kFreqs[10] = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    for (int i = 0; i < 10; ++i) {
      const int gain = i < static_cast<int>(settings_.equalizer.size()) ? settings_.equalizer[i] : 0;
      if (gain == 0) continue;
      filters << QStringLiteral("equalizer=f=%1:t=o:w=1:g=%2").arg(kFreqs[i]).arg(gain);
    }
  }
  const QString effect = fromStd(settings_.audioEffect);
  if (effect == QLatin1String("night"))
    filters << QStringLiteral("acompressor=threshold=0.125:ratio=4:attack=5:release=80");
  else if (effect == QLatin1String("normalize"))
    filters << QStringLiteral("dynaudnorm=f=150:g=15");
  else if (effect == QLatin1String("loudnorm"))
    filters << QStringLiteral("loudnorm");
  setString("af", filters.join(QLatin1Char(',')));
}

void VideoPlayer::applyAudioOnly() {
  if (!handle_) return;
  setString("vid", settings_.audioOnly ? QStringLiteral("no") : QStringLiteral("auto"));
}

void VideoPlayer::setError(const QString& text) {
  if (text == error_) return;
  error_ = text;
  emit errorChanged();
}

void VideoPlayer::reportRenderError(const QString& message) {
  qWarning("VideoPlayer: %s", message.toUtf8().constData());
  if (!message.isEmpty() && loaded_) {
    setError(message);
    emit stateChanged();
  }
}

// ---- mpv events and properties --------------------------------------------------------------------------------

void VideoPlayer::drain() {
#if RANCHA_HAVE_MPV
  if (!handle_) return;
  for (;;) {
    mpv_event* ev = mpv_wait_event(handle_, 0);
    if (!ev || ev->event_id == MPV_EVENT_NONE) break;
    switch (ev->event_id) {
      case MPV_EVENT_PROPERTY_CHANGE: {
        auto* property = static_cast<mpv_event_property*>(ev->data);
        if (property && property->name) handleProperty(property->name, property->format, property->data);
        break;
      }
      case MPV_EVENT_COMMAND_REPLY: {
        if (ev->reply_userdata != kScreenshotReplyId || !screenshotPending_) break;
        screenshotPending_ = false;
        const QString path = screenshotPath_;
        screenshotPath_.clear();
        if (ev->error < 0) {
          emit screenshotFailed(tr("Could not save the screenshot: %1").arg(mpvErrorText(ev->error)));
          break;
        }
        auto* reply = static_cast<mpv_event_command*>(ev->data);
        mpv_node* result = reply ? &reply->result : nullptr;
        int width = 0;
        int height = 0;
        int stride = 0;
        QByteArray pixels;
        QByteArray format;
        if (result && result->format == MPV_FORMAT_NODE_MAP && result->u.list) {
          const mpv_node_list* list = result->u.list;
          for (int i = 0; i < list->num; ++i) {
            const char* key = list->keys ? list->keys[i] : nullptr;
            if (!key) continue;
            const mpv_node& value = list->values[i];
            if (std::string_view(key) == "w" && value.format == MPV_FORMAT_INT64)
              width = static_cast<int>(value.u.int64);
            else if (std::string_view(key) == "h" && value.format == MPV_FORMAT_INT64)
              height = static_cast<int>(value.u.int64);
            else if (std::string_view(key) == "stride" && value.format == MPV_FORMAT_INT64)
              stride = static_cast<int>(value.u.int64);
            else if (std::string_view(key) == "format" && value.format == MPV_FORMAT_STRING && value.u.string)
              format = QByteArray(value.u.string);
            else if (std::string_view(key) == "data" && value.format == MPV_FORMAT_BYTE_ARRAY && value.u.ba)
              pixels = QByteArray(static_cast<const char*>(value.u.ba->data),
                                  static_cast<qsizetype>(value.u.ba->size));
          }
        }
        if (result) mpv_free_node_contents(result);
        if (width <= 0 || height <= 0 || stride == 0 || format != "rgba" ||
            pixels.size() < std::abs(stride) * height || std::abs(stride) < width * 4) {
          emit screenshotFailed(tr("The screenshot came back in an unexpected format."));
          break;
        }
        QImage image(width, height, QImage::Format_RGBA8888);
        if (image.isNull()) {
          emit screenshotFailed(tr("Could not allocate the screenshot image."));
          break;
        }
        const char* base = pixels.constData();
        const int rowBytes = width * 4;
        for (int y = 0; y < height; ++y) {
          const char* row = stride > 0 ? base + static_cast<qint64>(y) * stride
                                       : base + static_cast<qint64>(height - 1 - y) * (-stride);
          std::memcpy(image.scanLine(y), row, static_cast<std::size_t>(rowBytes));
        }
        if (!image.save(path, "PNG")) {
          emit screenshotFailed(tr("Could not save the screenshot to %1.").arg(path));
          break;
        }
        emit screenshotSaved(path);
        break;
      }
      case MPV_EVENT_LOG_MESSAGE: {
        if (!settings_.mpvLog) break;
        auto* log = static_cast<mpv_event_log_message*>(ev->data);
        if (!log) break;
        const QString prefix = log->prefix ? QString::fromUtf8(log->prefix) : QString();
        const QString level = log->level ? QString::fromUtf8(log->level) : QString();
        const QString text = log->text ? QString::fromUtf8(log->text) : QString();
        appendMpvLog(QStringLiteral("[%1] %2: %3").arg(level, prefix, text.trimmed()), log->level);
        break;
      }
      case MPV_EVENT_FILE_LOADED:
        if (loading_) handleFileLoaded();
        break;
      case MPV_EVENT_END_FILE: {
        auto* end = static_cast<mpv_event_end_file*>(ev->data);
        if (!end) break;
        if (end->reason == MPV_END_FILE_REASON_ERROR) {
          if (loading_ || loaded_) {
            // Hardware decoding can fail on a codec the GPU or driver does not really support. Move to the
            // next decoder in the queue (another GPU API, then software) instead of failing the file.
            if (hwdecQueueIndex_ + 1 < hwdecQueue_.size() &&
                currentIndex_ >= 0 && currentIndex_ < static_cast<int>(playlist_.size())) {
              ++hwdecQueueIndex_;
              const QString next = hwdecQueue_.at(hwdecQueueIndex_);
              loading_ = true;
              loaded_ = false;
              paused_ = false;
              ended_ = false;
              buffering_ = false;
              eofHandled_ = false;
              if (next == QLatin1String("no"))
                emit notice(tr("Hardware decoding failed for this video; continuing in software."));
              else
                emit notice(tr("Hardware decoding failed for this video; trying %1.").arg(next));
              loadCurrent();
              break;
            }
            loading_ = false;
            loaded_ = false;
            paused_ = false;
            ended_ = false;
            buffering_ = false;
            setError(tr("Could not play “%1”: %2").arg(title(), mpvErrorText(end->error)));
            emit stateChanged();
            emit positionChanged();
          }
        } else if (end->reason == MPV_END_FILE_REASON_EOF && !loading_ && loaded_) {
          handleEof();
        }
        break;
      }
      default:
        break;
    }
  }
#else
#endif
}

void VideoPlayer::handleProperty(const char* name, int format, void* data) {
  const std::string_view n(name);
  if (n == "path") {
    const char* text = format == MPV_FORMAT_STRING && data ? *static_cast<char* const*>(data) : nullptr;
    mpvPath_ = text ? QString::fromUtf8(text) : QString();
  } else if (n == "time-pos") {
    if (!loaded_ || loading_) return;
    const double v = (format == MPV_FORMAT_DOUBLE && data) ? *static_cast<double*>(data) : 0.0;
    if (!std::isfinite(v)) return;
    const double clean = std::max(0.0, v);
    if (paused_ && std::abs(clean - position_) < 0.0005) return;
    position_ = clean;
    emit positionChanged();
    maybeAutoSkip();
    updateSkipState();
  } else if (n == "duration") {
    const double v = (format == MPV_FORMAT_DOUBLE && data) ? *static_cast<double*>(data) : 0.0;
    if (!std::isfinite(v) || (v <= 0.0 && loading_)) return;
    const double clean = std::max(0.0, v);
    if (std::abs(clean - duration_) < 0.0005) return;
    duration_ = clean;
    emit positionChanged();
  } else if (n == "pause") {
    const bool value = format == MPV_FORMAT_FLAG && data && *static_cast<int*>(data) != 0;
    if (!loaded_ || loading_) return;
    if (value == paused_) return;
    paused_ = value;
    if (!paused_ && ended_) {
      ended_ = false;
      eofHandled_ = false;
    }
    emit stateChanged();
  } else if (n == "paused-for-cache") {
    const bool value = format == MPV_FORMAT_FLAG && data && *static_cast<int*>(data) != 0;
    if (value == buffering_) return;
    buffering_ = value;
    emit stateChanged();
  } else if (n == "eof-reached") {
    const bool value = format == MPV_FORMAT_FLAG && data && *static_cast<int*>(data) != 0;
    if (value) {
      if (loaded_ && !loading_ && !eofHandled_) handleEof();
    } else if (ended_) {
      ended_ = false;
      emit stateChanged();
    }
  } else if (n == "track-list") {
    if (!loaded_ || loading_) return;
    requestSnapshot();
  } else if (n == "chapter-list") {
    if (!loaded_ || loading_) return;
    requestSnapshot();
  } else if (n == "chapter") {
    if (!loaded_ || loading_) return;
    if (format != MPV_FORMAT_INT64 || !data) return;
    const int value = static_cast<int>(*static_cast<int64_t*>(data));
    if (value == currentChapter_) return;
    currentChapter_ = value;
    emit chapterChanged();
    maybeAutoSkip();
    updateSkipState();
  } else if (n == "sid") {
    if (!loaded_ || loading_) return;
    const char* text = format == MPV_FORMAT_STRING && data ? *static_cast<char* const*>(data) : nullptr;
    const int value = parseTrackId(text ? QString::fromUtf8(text) : QString(), subtitleTrack_);
    if (value == subtitleTrack_) return;
    subtitleTrack_ = value;
    if (value > 0) lastSubtitleTrack_ = value;
    for (QVariant& entry : subtitleTracks_) {
      QVariantMap map = entry.toMap();
      map[QStringLiteral("selected")] = map.value(QStringLiteral("id")).toInt() == value;
      entry = map;
    }
    emit tracksChanged();
  } else if (n == "aid") {
    if (!loaded_ || loading_) return;
    const char* text = format == MPV_FORMAT_STRING && data ? *static_cast<char* const*>(data) : nullptr;
    const int value = parseTrackId(text ? QString::fromUtf8(text) : QString(), audioTrack_);
    if (value == audioTrack_) return;
    audioTrack_ = value;
    for (QVariant& entry : audioTracks_) {
      QVariantMap map = entry.toMap();
      map[QStringLiteral("selected")] = map.value(QStringLiteral("id")).toInt() == value;
      entry = map;
    }
    emit tracksChanged();
  } else if (n == "secondary-sid") {
    if (!loaded_ || loading_) return;
    const char* text = format == MPV_FORMAT_STRING && data ? *static_cast<char* const*>(data) : nullptr;
    const int value = parseTrackId(text ? QString::fromUtf8(text) : QString(), 0);
    if (value == secondaryTrack_) return;
    secondaryTrack_ = value;
    emit tracksChanged();
  } else if (n == "secondary-sub-text") {
    if (!loaded_ || loading_) return;
    const char* text = format == MPV_FORMAT_STRING && data ? *static_cast<char* const*>(data) : nullptr;
    const QString value = QString::fromUtf8(text ? text : "");
    if (value == secondarySubtitleText_) return;
    secondarySubtitleText_ = value;
    emit secondarySubtitleTextChanged();
  } else if (n == "hwdec-current") {
    if (!loaded_) return;
    requestSnapshot();
  }
}

VideoPlayer::Snapshot VideoPlayer::buildSnapshot(mpv_handle* h) {
  Snapshot snap;
#if RANCHA_HAVE_MPV
  if (!h) return snap;
  snap.paused = mpvGetFlag(h, "pause", false);
  snap.duration = std::max(0.0, mpvGetDouble(h, "duration", 0.0));
  snap.position = std::max(0.0, mpvGetDouble(h, "time-pos", 0.0));

  int selectedSub = 0;
  int selectedAudio = 0;
  const int trackCount = mpvGetInt(h, "track-list/count", 0);
  for (int i = 0; i < trackCount; ++i) {
    const QString prefix = QStringLiteral("track-list/%1/").arg(i);
    const QString type = mpvGetString(h, prefix + QStringLiteral("type"));
    const int id = mpvGetInt(h, prefix + QStringLiteral("id"), 0);
    if (id <= 0) continue;
    QString title = mpvGetString(h, prefix + QStringLiteral("title"));
    const QString lang = mpvGetString(h, prefix + QStringLiteral("lang"));
    const QString codec = mpvGetString(h, prefix + QStringLiteral("codec"));
    const bool selected = mpvGetFlag(h, prefix + QStringLiteral("selected"), false);
    const bool external = mpvGetFlag(h, prefix + QStringLiteral("external"), false);
    const bool isDefault = mpvGetFlag(h, prefix + QStringLiteral("default"), false);
    const bool forced = mpvGetFlag(h, prefix + QStringLiteral("forced"), false);
    const QString externalFile = mpvGetString(h, prefix + QStringLiteral("external-filename"));
    if (title.isEmpty() && external && !externalFile.isEmpty()) title = QFileInfo(externalFile).fileName();
    QStringList parts;
    if (!title.isEmpty()) parts << title;
    if (!lang.isEmpty()) parts << lang.toUpper();
    if (!codec.isEmpty()) parts << codec;
    if (external) parts << translated("external");
    QString label = parts.join(QStringLiteral(" · "));
    if (label.isEmpty()) label = translated("Track %1").arg(id);
    QVariantMap track;
    track[QStringLiteral("id")] = id;
    track[QStringLiteral("label")] = label;
    track[QStringLiteral("title")] = title;
    track[QStringLiteral("lang")] = lang;
    track[QStringLiteral("codec")] = codec;
    track[QStringLiteral("selected")] = selected;
    track[QStringLiteral("external")] = external;
    track[QStringLiteral("externalFile")] = externalFile;
    track[QStringLiteral("default")] = isDefault;
    track[QStringLiteral("forced")] = forced;
    if (type == QLatin1String("sub")) {
      snap.subtitleTracks.append(track);
      if (selected) selectedSub = id;
    } else if (type == QLatin1String("audio")) {
      snap.audioTracks.append(track);
      if (selected) selectedAudio = id;
    } else if (type == QLatin1String("video")) {
      snap.videoTracks.append(track);
    }
  }
  snap.subtitleTrack = parseTrackId(mpvGetString(h, "sid"), selectedSub);
  snap.audioTrack = parseTrackId(mpvGetString(h, "aid"), selectedAudio);
  snap.secondaryTrack = parseTrackId(mpvGetString(h, "secondary-sid"), 0);
  for (QVariant& entry : snap.subtitleTracks) {
    QVariantMap map = entry.toMap();
    map[QStringLiteral("selected")] = map.value(QStringLiteral("id")).toInt() == snap.subtitleTrack;
    entry = map;
  }
  for (QVariant& entry : snap.audioTracks) {
    QVariantMap map = entry.toMap();
    map[QStringLiteral("selected")] = map.value(QStringLiteral("id")).toInt() == snap.audioTrack;
    entry = map;
  }

  const int chapterCount = mpvGetInt(h, "chapter-list/count", 0);
  for (int i = 0; i < chapterCount; ++i) {
    const QString prefix = QStringLiteral("chapter-list/%1/").arg(i);
    const double time = std::max(0.0, mpvGetDouble(h, prefix + QStringLiteral("time"), 0.0));
    QString title = mpvGetString(h, prefix + QStringLiteral("title"));
    if (title.trimmed().isEmpty()) title = translated("Chapter %1").arg(i + 1);
    QVariantMap chapter;
    chapter[QStringLiteral("time")] = time;
    chapter[QStringLiteral("title")] = title;
    snap.chapters.append(chapter);
  }
  snap.currentChapter = mpvGetInt(h, "chapter", 0);

  QVariantMap info;
  const QString hw = mpvGetString(h, "hwdec-current");
  const bool hardware = !hw.isEmpty() && hw.compare(QLatin1String("no"), Qt::CaseInsensitive) != 0;
  int width = mpvGetInt(h, "width", 0);
  int height = mpvGetInt(h, "height", 0);
  if (width <= 0) width = mpvGetInt(h, "dwidth", 0);
  if (height <= 0) height = mpvGetInt(h, "dheight", 0);
  double fps = mpvGetDouble(h, "estimated-vf-fps", 0.0);
  if (fps <= 0) fps = mpvGetDouble(h, "container-fps", 0.0);
  if (fps <= 0) fps = mpvGetDouble(h, "video-params/fps", 0.0);
  const int channels = mpvGetInt(h, "audio-params/channel-count", 0);
  const double sampleRate = mpvGetDouble(h, "audio-params/samplerate", 0.0);
  const std::int64_t fileSize = mpvGetInt64(h, "file-size", 0);
  const std::int64_t videoRate = mpvGetInt64(h, "video-bitrate", 0);
  const std::int64_t audioRate = mpvGetInt64(h, "audio-bitrate", 0);
  info[QStringLiteral("container")] = mpvGetString(h, "file-format");
  info[QStringLiteral("videoCodec")] = mpvGetString(h, "video-codec");
  info[QStringLiteral("audioCodec")] = mpvGetString(h, "audio-codec");
  info[QStringLiteral("width")] = width;
  info[QStringLiteral("height")] = height;
  info[QStringLiteral("fps")] = fps;
  info[QStringLiteral("hwdecActive")] = hardware;
  info[QStringLiteral("hwdec")] = hardware ? hw : translated("Software");
  info[QStringLiteral("channels")] = channels;
  info[QStringLiteral("sampleRate")] = sampleRate;
  info[QStringLiteral("pixelFormat")] = mpvGetString(h, "video-params/pixelformat");
  info[QStringLiteral("fileSize")] = static_cast<double>(fileSize);
  info[QStringLiteral("fileSizeText")] = formatSize(fileSize);
  info[QStringLiteral("videoBitrate")] = static_cast<double>(videoRate);
  info[QStringLiteral("videoBitrateText")] = formatRate(videoRate);
  info[QStringLiteral("audioBitrate")] = static_cast<double>(audioRate);
  info[QStringLiteral("audioBitrateText")] = formatRate(audioRate);
  info[QStringLiteral("duration")] = snap.duration;
  info[QStringLiteral("vo")] = mpvGetString(h, "current-vo");

  // HDR / 10-bit details for the Media info rows and badges.
  const QString pix = mpvGetString(h, "video-params/pixelformat");
  const QString primaries = mpvGetString(h, "video-params/primaries");
  const QString gamma = mpvGetString(h, "video-params/gamma");
  const double sigPeak = mpvGetDouble(h, "video-params/sig-peak", 0.0);
  int bits = 8;
  const QString pixLower = pix.toLower();
  if (pixLower.contains(QLatin1String("p010"))) bits = 10;
  else if (pixLower.contains(QLatin1String("p016"))) bits = 16;
  else {
    static const QRegularExpression depthRe(QStringLiteral(R"((?:p|gbrp)(10|12|14|16)(?:le|be)?$)"));
    const auto match = depthRe.match(pixLower);
    if (match.hasMatch()) bits = match.captured(1).toInt();
  }
  const QString gammaLower = gamma.toLower();
  const QString primariesLower = primaries.toLower();
  const bool pq = gammaLower.contains(QLatin1String("pq")) || gammaLower.contains(QLatin1String("2084")) ||
                  gammaLower.contains(QLatin1String("smpte"));
  const bool hlg = gammaLower.contains(QLatin1String("hlg"));
  const bool wide = primariesLower.contains(QLatin1String("2020")) || primariesLower.contains(QLatin1String("2100"));
  QString hdrText;
  if (pq) hdrText = QStringLiteral("HDR10 / PQ");
  else if (hlg) hdrText = QStringLiteral("HLG");
  else if (wide && bits >= 10) hdrText = QStringLiteral("Wide color (BT.2020)");
  info[QStringLiteral("bitDepth")] = bits;
  info[QStringLiteral("hdr")] = !hdrText.isEmpty();
  info[QStringLiteral("hdrText")] = hdrText;
  info[QStringLiteral("colorPrimaries")] = primaries;
  info[QStringLiteral("transfer")] = gamma;
  info[QStringLiteral("sigPeak")] = sigPeak;
  QString colorSpace;
  if (!primaries.isEmpty()) colorSpace = primaries;
  if (!gamma.isEmpty()) colorSpace += (colorSpace.isEmpty() ? QString() : QStringLiteral(" · ")) + gamma;
  info[QStringLiteral("colorSpace")] = colorSpace;
  snap.mediaInfo = info;

  // Audio output devices mpv can see on this PC (for the Audio panel and Settings).
  mpv_node deviceNode{};
  if (mpv_get_property(h, "audio-device-list", MPV_FORMAT_NODE, &deviceNode) >= 0 &&
      deviceNode.format == MPV_FORMAT_NODE_ARRAY && deviceNode.u.list) {
    const mpv_node_list* list = deviceNode.u.list;
    for (int i = 0; i < list->num; ++i) {
      const mpv_node& entry = list->values[i];
      if (entry.format != MPV_FORMAT_NODE_MAP || !entry.u.list) continue;
      QString id;
      QString description;
      for (int j = 0; j < entry.u.list->num; ++j) {
        const char* key = entry.u.list->keys ? entry.u.list->keys[j] : nullptr;
        if (!key) continue;
        const mpv_node& value = entry.u.list->values[j];
        if (value.format != MPV_FORMAT_STRING || !value.u.string) continue;
        if (std::string_view(key) == "name") id = QString::fromUtf8(value.u.string);
        else if (std::string_view(key) == "description") description = QString::fromUtf8(value.u.string);
      }
      if (id.isEmpty()) continue;
      QString label = description.isEmpty() ? id : description;
      if (description.isEmpty() && id == QLatin1String("auto")) label = translated("System default");
      QVariantMap device;
      device[QStringLiteral("id")] = id;
      device[QStringLiteral("label")] = label;
      snap.audioDevices.append(device);
    }
    mpv_free_node_contents(&deviceNode);
  }
  snap.audioDevice = mpvGetString(h, "audio-device");
#else
  (void)h;
#endif
  return snap;
}

void VideoPlayer::invalidateSnapshot() {
  ++snapshotGen_;
  snapshotPending_ = false;
  snapshotDirty_ = false;
  snapshotResume_ = false;
}

void VideoPlayer::requestSnapshot(bool resumeAfterLoad) {
#if RANCHA_HAVE_MPV
  if (!handle_ || !loaded_ || loading_) return;
  snapshotResume_ = snapshotResume_ || resumeAfterLoad;
  if (snapshotPending_) {
    snapshotDirty_ = true;
    return;
  }
  snapshotPending_ = true;
  snapshotDirty_ = false;
  const int gen = snapshotGen_;
  const bool resume = snapshotResume_;
  snapshotResume_ = false;
  mpv_handle* h = handle_;
  ++s_snapshotReaders;
  QThreadPool::globalInstance()->start([this, h, gen, resume] {
    Snapshot snap = buildSnapshot(h);
    --s_snapshotReaders;
    std::lock_guard<std::mutex> lock(g_frameMutex);
    if (s_instance != this) return;
    QMetaObject::invokeMethod(
        this,
        [this, snap, resume, gen] {
          if (gen != snapshotGen_) return;
          snapshotPending_ = false;
          applySnapshot(snap, resume);
          if (snapshotDirty_) {
            snapshotDirty_ = false;
            requestSnapshot(false);
          }
        },
        Qt::QueuedConnection);
  });
#else
  (void)resumeAfterLoad;
#endif
}

void VideoPlayer::applySnapshot(const Snapshot& snap, bool resumeAfterLoad) {
  if (!loaded_ || loading_) return;

  bool stateDirty = false;
  if (snap.paused != paused_) {
    paused_ = snap.paused;
    if (!paused_ && ended_) {
      ended_ = false;
      eofHandled_ = false;
    }
    stateDirty = true;
  }
  bool positionDirty = false;
  if (std::abs(snap.duration - duration_) >= 0.0005) {
    duration_ = std::max(0.0, snap.duration);
    positionDirty = true;
  }
  bool resumedNow = false;
  if (resumeAfterLoad && settings_.resumePlayback && loadedResumeAt_ <= 0.0) {
    const double resume = rancha::videoResumeAt(positions_, currentPath().toStdString(), duration_);
    if (resume > 0 && (!(duration_ > 0) || resume < duration_ - 0.5)) {
      position_ = resume;
      setDouble("time-pos", resume);
      emit resumed(resume);
      positionDirty = true;
      resumedNow = true;
    }
  }
  if (!resumedNow && std::abs(snap.position - position_) >= 0.0005) {
    position_ = std::max(0.0, snap.position);
    positionDirty = true;
  }

  const bool tracksDirty = subtitleTracks_ != snap.subtitleTracks || audioTracks_ != snap.audioTracks ||
                           videoTracks_ != snap.videoTracks || subtitleTrack_ != snap.subtitleTrack ||
                           audioTrack_ != snap.audioTrack || secondaryTrack_ != snap.secondaryTrack;
  if (tracksDirty) {
    subtitleTracks_ = snap.subtitleTracks;
    audioTracks_ = snap.audioTracks;
    videoTracks_ = snap.videoTracks;
    subtitleTrack_ = snap.subtitleTrack;
    audioTrack_ = snap.audioTrack;
    secondaryTrack_ = snap.secondaryTrack;
    if (subtitleTrack_ > 0) lastSubtitleTrack_ = subtitleTrack_;
    emit tracksChanged();
  }
  if (chapters_ != snap.chapters) {
    chapters_ = snap.chapters;
    emit chaptersChanged();
  }
  if (currentChapter_ != snap.currentChapter) {
    currentChapter_ = snap.currentChapter;
    emit chapterChanged();
  }
  if (mediaInfo_ != snap.mediaInfo) {
    mediaInfo_ = snap.mediaInfo;
    emit mediaInfoChanged();
  }
  if (!snap.audioDevices.isEmpty() && audioDevices_ != snap.audioDevices) {
    audioDevices_ = snap.audioDevices;
    emit audioDevicesChanged();
  }
  if (resumeAfterLoad) applyRememberedTracks();
  if (!pendingMainPath_.isEmpty()) {
    for (const QVariant& entry : subtitleTracks_) {
      const QVariantMap map = entry.toMap();
      if (map.value(QStringLiteral("externalFile")).toString() == pendingMainPath_) {
        pendingMainPath_.clear();
        break;
      }
    }
  }
  // A downloaded second subtitle was added without selecting it; now that its track id is known, hook it up.
  if (!pendingSecondaryPath_.isEmpty()) {
    for (const QVariant& entry : subtitleTracks_) {
      const QVariantMap map = entry.toMap();
      if (map.value(QStringLiteral("externalFile")).toString() == pendingSecondaryPath_) {
        const int id = map.value(QStringLiteral("id")).toInt();
        pendingSecondaryPath_.clear();
        if (id > 0) setSecondarySubtitleTrack(id);
        break;
      }
    }
  }
  updateSkipState();
  if (positionDirty) emit positionChanged();
  if (stateDirty) emit stateChanged();
}

void VideoPlayer::resetPerFileState() {
  invalidateSnapshot();
  loadedResumeAt_ = 0.0;
  previewRequestPath_.clear();
  pendingSecondaryPath_.clear();
  pendingMainPath_.clear();
  if (!secondarySubtitleText_.isEmpty()) {
    secondarySubtitleText_.clear();
    emit secondarySubtitleTextChanged();
  }
  autoSkippedIntro_ = false;
  autoSkippedOutro_ = false;
  hwdecQueue_.clear();
  hwdecQueueIndex_ = 0;
  skipIntroAvailable_ = false;
  skipOutroAvailable_ = false;
  emit skipChanged();
  subDelay_ = 0.0;
  sub2Delay_ = 0.0;
  audioDelay_ = 0.0;
  subtitleTrack_ = 0;
  secondaryTrack_ = 0;
  audioTrack_ = 0;
  lastSubtitleTrack_ = 0;
  subtitleTracks_.clear();
  audioTracks_.clear();
  videoTracks_.clear();
  zoom_ = 0.0;
  panX_ = 0.0;
  panY_ = 0.0;
  rotation_ = 0;
  aspect_ = QStringLiteral("auto");
  deinterlace_ = QStringLiteral("no");
  brightness_ = 0.0;
  contrast_ = 0.0;
  saturation_ = 0.0;
  gamma_ = 0.0;
  hue_ = 0.0;
  loopActive_ = false;
  loopA_ = -1.0;
  loopB_ = -1.0;
  chapters_.clear();
  currentChapter_ = 0;
  mediaInfo_.clear();
  if (handle_) {
    applySubtitleTiming();
    setString("secondary-sid", QStringLiteral("no"));
    setString("sid", QStringLiteral("auto"));
    setString("aid", QStringLiteral("auto"));
    setString("ab-loop-a", QStringLiteral("no"));
    setString("ab-loop-b", QStringLiteral("no"));
    applyVideoAdjustments();
  }
  emit delayChanged();
  emit adjustmentsChanged();
  emit loopChanged();
  emit tracksChanged();
  emit chaptersChanged();
  emit chapterChanged();
  emit mediaInfoChanged();
}

void VideoPlayer::handleFileLoaded() {
  // A FILE_LOADED left over from the previous file (for example right after removing the current item)
  // must not mark the new file as loaded: mpv reports which file it actually loaded.
  if (!mpvPath_.isEmpty() && QDir::cleanPath(mpvPath_) != QDir::cleanPath(currentPath())) return;
  loading_ = false;
  eofHandled_ = false;
  ended_ = false;
  buffering_ = false;
  paused_ = false;
  duration_ = 0.0;
  position_ = loadedResumeAt_ > 0.0 ? loadedResumeAt_ : 0.0;
  loaded_ = true;
  autoSkippedIntro_ = false;
  autoSkippedOutro_ = false;
  applyAudioOnly();
  if (!error_.isEmpty()) {
    error_.clear();
    emit errorChanged();
  }
  emit stateChanged();
  emit positionChanged();
  emit tracksChanged();
  emit chaptersChanged();
  emit chapterChanged();
  emit mediaInfoChanged();
  emit frameReady();
  if (loadedResumeAt_ > 0.0 && settings_.resumePlayback) {
    emit resumed(loadedResumeAt_);
    emit positionChanged();
  }
  requestSnapshot(true);
}

void VideoPlayer::handleEof() {
  if (eofHandled_ || !loaded_ || loading_) return;
  eofHandled_ = true;
  auto finish = [this] {
    const QString path = currentPath();
    if (!path.isEmpty() && settings_.resumePlayback) {
      rancha::finishVideoPosition(positions_, path.toStdString());
      saveProgressNow();
    }
  };
  auto startOver = [this, &finish] {
    finish();
    ended_ = false;
    eofHandled_ = false;
    paused_ = false;
    position_ = 0.0;
    invalidateSnapshot();
    setDouble("time-pos", 0.0);
    setFlag("pause", false);
    emit positionChanged();
    emit stateChanged();
  };
  if (settings_.repeat == "one") {
    startOver();
    return;
  }
  int next = -1;
  const int count = static_cast<int>(playlist_.size());
  // "Repeat all" keeps the playlist going even when auto-play next is off.
  const bool advance = settings_.autoPlayNext || settings_.repeat == "all";
  if (advance && count > 0) {
    if (settings_.shuffle && count > 1) {
      next = QRandomGenerator::global()->bounded(count - 1);
      if (next >= currentIndex_) ++next;
    } else if (currentIndex_ + 1 < count) {
      next = currentIndex_ + 1;
    } else if (settings_.repeat == "all") {
      next = 0;
    }
  }
  if (next >= 0 && next != currentIndex_) {
    finish();
    playAt(next);
    return;
  }
  if (next == currentIndex_) {
    startOver();
    return;
  }
  finish();
  ended_ = true;
  paused_ = true;
  emit stateChanged();
}

// ---- open / playlist / transport ------------------------------------------------------------------------------

void VideoPlayer::show() {
  if (active_ && (loaded_ || loading_)) return;
  if (!handle_) {
    if (active_) return;
    active_ = true;
    emit activeChanged();
    return;
  }
  if (!active_) {
    active_ = true;
    emit activeChanged();
  }
  if (!playlist_.empty() && currentIndex_ >= 0 && currentIndex_ < static_cast<int>(playlist_.size())) playAt(currentIndex_);
}

void VideoPlayer::close() {
  if (!active_ && !loaded_ && !loading_) return;
  if (preview_) preview_->unload();
  loadWait_.stop();
  invalidateSnapshot();
  loadedResumeAt_ = 0.0;
  previewRequestPath_.clear();
  if (loaded_ && !loading_) saveCurrentProgress();
  if (handle_) command({QStringLiteral("stop")});
  const bool hadError = !error_.isEmpty();
  loaded_ = false;
  loading_ = false;
  paused_ = false;
  ended_ = false;
  buffering_ = false;
  eofHandled_ = false;
  position_ = 0.0;
  duration_ = 0.0;
  subtitleTracks_.clear();
  audioTracks_.clear();
  videoTracks_.clear();
  chapters_.clear();
  mediaInfo_.clear();
  subtitleTrack_ = 0;
  secondaryTrack_ = 0;
  audioTrack_ = 0;
  currentChapter_ = 0;
  if (hadError) {
    error_.clear();
    emit errorChanged();
  }
  const bool wasActive = active_;
  active_ = false;
  if (wasActive) emit activeChanged();
  emit stateChanged();
  emit positionChanged();
  emit tracksChanged();
  emit chaptersChanged();
  emit chapterChanged();
  emit mediaInfoChanged();
}

void VideoPlayer::stop() {
  if (!loaded_ && !loading_) return;
  if (preview_) preview_->unload();
  loadWait_.stop();
  invalidateSnapshot();
  loadedResumeAt_ = 0.0;
  previewRequestPath_.clear();
  if (loaded_ && !loading_) saveCurrentProgress();
  if (handle_) command({QStringLiteral("stop")});
  const bool hadError = !error_.isEmpty();
  loaded_ = false;
  loading_ = false;
  paused_ = false;
  ended_ = false;
  buffering_ = false;
  eofHandled_ = false;
  position_ = 0.0;
  duration_ = 0.0;
  subtitleTracks_.clear();
  audioTracks_.clear();
  videoTracks_.clear();
  chapters_.clear();
  mediaInfo_.clear();
  subtitleTrack_ = 0;
  secondaryTrack_ = 0;
  audioTrack_ = 0;
  currentChapter_ = 0;
  if (hadError) {
    error_.clear();
    emit errorChanged();
  }
  emit stateChanged();
  emit positionChanged();
  emit tracksChanged();
  emit chaptersChanged();
  emit chapterChanged();
  emit mediaInfoChanged();
}

std::vector<VideoPlayer::Entry> VideoPlayer::makeEntries(const QVariantList& files) const {
  std::vector<Entry> out;
  out.reserve(static_cast<std::size_t>(files.size()));
  for (const QVariant& value : files) {
    QString path;
    QString title;
    QString itemId;
    if (value.typeId() == QMetaType::QString || value.typeId() == QMetaType::QUrl) {
      path = localPathOf(value);
    } else {
      const QVariantMap map = value.toMap();
      path = localPathOf(map.value(QStringLiteral("path")));
      title = map.value(QStringLiteral("title")).toString();
      itemId = map.value(QStringLiteral("itemId")).toString();
    }
    if (path.isEmpty()) continue;
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) continue;
    if (title.isEmpty()) title = fileTitle(path);
    out.push_back(Entry{info.absoluteFilePath(), title, itemId});
  }
  return out;
}

bool VideoPlayer::openList(const QVariantList& files, int start) {
  const std::vector<Entry> entries = makeEntries(files);
  if (entries.empty()) return false;
  if (!handle_) {
    error_ = tr("The video player could not start (libmpv is missing or failed).");
    emit errorChanged();
    if (!active_) {
      active_ = true;
      emit activeChanged();
    }
    return false;
  }
  if (loaded_ && !loading_) saveCurrentProgress();
  if (MusicPlayer* music = MusicPlayer::instance()) {
    if (music->playing()) music->pause();
  }
  loaded_ = false;
  loading_ = false;
  paused_ = false;
  ended_ = false;
  buffering_ = false;
  eofHandled_ = false;
  position_ = 0.0;
  duration_ = 0.0;
  playlist_ = entries;
  currentIndex_ = std::clamp(start, 0, static_cast<int>(playlist_.size()) - 1);
  if (!error_.isEmpty()) {
    error_.clear();
    emit errorChanged();
  }
  emit playlistChanged();
  if (!active_) {
    active_ = true;
    emit activeChanged();
  }
  playAt(currentIndex_);
  return true;
}

bool VideoPlayer::openFile(const QString& pathOrUrl) { return openList(QVariantList{localPathOf(pathOrUrl)}, 0); }

void VideoPlayer::addToPlaylist(const QVariantList& files) {
  std::vector<Entry> entries = makeEntries(files);
  if (entries.empty()) return;
  const bool wasEmpty = playlist_.empty();
  const int first = static_cast<int>(playlist_.size());
  for (Entry& entry : entries) playlist_.push_back(std::move(entry));
  emit playlistChanged();
  if (wasEmpty && currentIndex_ < 0 && active_) playAt(first);
}

void VideoPlayer::openFolder(const QString& folderOrUrl) {
  const QString folderPath = localPathOf(folderOrUrl);
  const QFileInfo folderInfo(folderPath);
  if (!folderInfo.isDir()) {
    emit notice(tr("That folder could not be opened."));
    return;
  }
  QStringList paths;
  QDirIterator it(folderInfo.absoluteFilePath(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    const QString file = it.next();
    try {
      const auto kind = rancha::detectKind(file.toStdString());
      if (kind && *kind == rancha::ItemKind::Video) paths.append(QFileInfo(file).absoluteFilePath());
    } catch (const std::exception&) {
    }
  }
  if (paths.isEmpty()) {
    emit notice(tr("No video files were found in this folder."));
    return;
  }
  QCollator collator;
  collator.setNumericMode(true);
  collator.setCaseSensitivity(Qt::CaseInsensitive);
  std::sort(paths.begin(), paths.end(), [&collator](const QString& a, const QString& b) {
    return collator.compare(a, b) < 0;
  });
  QVariantList list;
  list.reserve(paths.size());
  for (const QString& path : paths) list.append(path);
  if (!openList(list, 0)) emit notice(tr("Could not play the videos in this folder."));
}

void VideoPlayer::playAt(int index) {
  if (index < 0 || index >= static_cast<int>(playlist_.size())) return;
  if (!handle_) {
    setError(tr("The video player could not start (libmpv is missing or failed)."));
    return;
  }
  if (loaded_ && !loading_) saveCurrentProgress();
  currentIndex_ = index;
  if (preview_) preview_->unload();
  resetPerFileState();
  loaded_ = false;
  loading_ = true;
  paused_ = false;
  ended_ = false;
  buffering_ = false;
  eofHandled_ = false;
  position_ = 0.0;
  duration_ = 0.0;
  if (!error_.isEmpty()) {
    error_.clear();
    emit errorChanged();
  }
  if (!active_) {
    active_ = true;
    emit activeChanged();
  }
  emit currentChanged();
  emit positionChanged();
  emit stateChanged();
  requestLoad();
}

void VideoPlayer::requestLoad() {
  loadWait_.stop();
  loadWaitTries_ = 0;
  if (!renderContextReady()) {
    loadWait_.start();
    return;
  }
  loadCurrent();
}

void VideoPlayer::loadCurrent() {
  if (!handle_ || currentIndex_ < 0 || currentIndex_ >= static_cast<int>(playlist_.size())) return;
  const Entry entry = playlist_[currentIndex_];
  applySettingsToMpv();
  setFlag("pause", false);
  setString("sid", QStringLiteral("auto"));
  setString("aid", QStringLiteral("auto"));
  setString("secondary-sid", QStringLiteral("no"));
  // Resume through mpv's own `start=` load option so playback never starts at 0 for a moment and
  // then jumps (no audio blip / flash of the opening frame).
  double startAt = 0.0;
  if (settings_.resumePlayback) startAt = rancha::videoResumeAt(positions_, entry.path.toStdString(), 0.0);
  loadedResumeAt_ = startAt;
  previewRequestPath_.clear();
  QStringList args{QStringLiteral("loadfile"), entry.path, QStringLiteral("replace")};
  if (startAt > 0.0) {
    args << QStringLiteral("-1") << QStringLiteral("start=%1").arg(startAt, 0, 'f', 3);
  }
  const int rc = command(args);
  if (rc < 0) {
    loading_ = false;
    loaded_ = false;
    loadedResumeAt_ = 0.0;
    setError(tr("Could not open “%1”: %2").arg(entry.title, mpvErrorText(rc)));
    emit stateChanged();
    emit positionChanged();
  }
}

void VideoPlayer::removeAt(int index) {
  if (index < 0 || index >= static_cast<int>(playlist_.size())) return;
  const int oldCount = static_cast<int>(playlist_.size());
  if (index == currentIndex_ && (loaded_ || loading_)) {
    loadWait_.stop();
    invalidateSnapshot();
    saveCurrentProgress();
    loaded_ = false;
    loading_ = false;
    paused_ = false;
    ended_ = false;
    buffering_ = false;
    eofHandled_ = false;
    playlist_.erase(playlist_.begin() + index);
    if (playlist_.empty()) {
      currentIndex_ = -1;
      if (handle_) command({QStringLiteral("stop")});
      position_ = 0.0;
      duration_ = 0.0;
      subtitleTracks_.clear();
      audioTracks_.clear();
      videoTracks_.clear();
      chapters_.clear();
      mediaInfo_.clear();
      emit playlistChanged();
      emit currentChanged();
      emit positionChanged();
      emit tracksChanged();
      emit chaptersChanged();
      emit mediaInfoChanged();
      emit stateChanged();
      return;
    }
    currentIndex_ = std::min(index, static_cast<int>(playlist_.size()) - 1);
    emit playlistChanged();
    emit currentChanged();
    playAt(currentIndex_);
    return;
  }
  playlist_.erase(playlist_.begin() + index);
  if (index < currentIndex_) {
    --currentIndex_;
    emit currentChanged();
  } else if (index == currentIndex_ && currentIndex_ >= static_cast<int>(playlist_.size())) {
    currentIndex_ = static_cast<int>(playlist_.size()) - 1;
    emit currentChanged();
  }
  emit playlistChanged();
  (void)oldCount;
}

void VideoPlayer::moveEntry(int from, int to) {
  const int count = static_cast<int>(playlist_.size());
  if (from < 0 || from >= count || to < 0 || to >= count || from == to) return;
  Entry entry = std::move(playlist_[from]);
  playlist_.erase(playlist_.begin() + from);
  playlist_.insert(playlist_.begin() + to, std::move(entry));
  if (currentIndex_ == from) {
    currentIndex_ = to;
  } else if (from < currentIndex_ && to >= currentIndex_) {
    --currentIndex_;
  } else if (from > currentIndex_ && to <= currentIndex_) {
    ++currentIndex_;
  }
  emit playlistChanged();
  emit currentChanged();
}

void VideoPlayer::clearPlaylist() {
  if (loaded_ || loading_ || !playlist_.empty()) stop();
  playlist_.clear();
  currentIndex_ = -1;
  emit playlistChanged();
  emit currentChanged();
}

void VideoPlayer::togglePause() {
  if (loading_) return;
  if (!loaded_) {
    if (!playlist_.empty()) {
      int index = currentIndex_;
      if (index < 0 || index >= static_cast<int>(playlist_.size())) index = 0;
      if (active_) playAt(index);
      else show();
    }
    return;
  }
  if (ended_) {
    play();
    return;
  }
  if (paused_) play();
  else pause();
}

void VideoPlayer::play() {
  if (!handle_) return;
  if (!loaded_) {
    if (active_ && !playlist_.empty() && !loading_) {
      int index = currentIndex_;
      if (index < 0 || index >= static_cast<int>(playlist_.size())) index = 0;
      playAt(index);
    }
    return;
  }
  if (loading_) return;
  if (ended_ || eofHandled_) {
    invalidateSnapshot();
    ended_ = false;
    eofHandled_ = false;
    paused_ = false;
    position_ = 0.0;
    setDouble("time-pos", 0.0);
    setFlag("pause", false);
    emit positionChanged();
    emit stateChanged();
    return;
  }
  if (paused_) {
    invalidateSnapshot();
    paused_ = false;
    setFlag("pause", false);
    emit stateChanged();
  }
}

void VideoPlayer::pause() {
  if (!loaded_ || loading_ || paused_ || ended_) return;
  invalidateSnapshot();
  paused_ = true;
  setFlag("pause", true);
  emit stateChanged();
}

void VideoPlayer::restart() {
  if (!loaded_ || loading_) return;
  invalidateSnapshot();
  ended_ = false;
  eofHandled_ = false;
  paused_ = false;
  position_ = 0.0;
  setDouble("time-pos", 0.0);
  setFlag("pause", false);
  emit positionChanged();
  emit stateChanged();
}

bool VideoPlayer::canNext() const {
  const int count = static_cast<int>(playlist_.size());
  if (count <= 0) return false;
  if (settings_.shuffle && count > 1) return true;
  if (currentIndex_ + 1 < count) return true;
  if (settings_.repeat == QLatin1String("all") && count > 1) return true;
  return count == 1 && loaded_;
}

QString VideoPlayer::nextTitle() const {
  const int count = static_cast<int>(playlist_.size());
  if (count <= 0 || (settings_.shuffle && count > 1)) return {};
  int target = -1;
  if (currentIndex_ + 1 < count) target = currentIndex_ + 1;
  else if (settings_.repeat == QLatin1String("all")) target = 0;
  if (target < 0 || target == currentIndex_) return {};
  return playlist_[static_cast<std::size_t>(target)].title;
}

void VideoPlayer::next() {
  const int count = static_cast<int>(playlist_.size());
  if (count <= 0) return;
  int target = -1;
  if (settings_.shuffle && count > 1) {
    target = QRandomGenerator::global()->bounded(count - 1);
    if (target >= currentIndex_) ++target;
  } else if (currentIndex_ + 1 < count) {
    target = currentIndex_ + 1;
  } else if (settings_.repeat == QLatin1String("all") && count > 1) {
    target = 0;
  }
  if (target >= 0) playAt(target);
  else if (count == 1 && loaded_) restart();
}

void VideoPlayer::previous() {
  const int count = static_cast<int>(playlist_.size());
  if (count <= 0) return;
  if (loaded_ && position_ > 5.0) {
    seek(0.0);
    return;
  }
  int target = -1;
  if (settings_.shuffle && count > 1) {
    target = QRandomGenerator::global()->bounded(count - 1);
    if (target >= currentIndex_) ++target;
  } else if (currentIndex_ > 0) {
    target = currentIndex_ - 1;
  } else if (settings_.repeat == QLatin1String("all")) {
    target = count - 1;
  }
  if (target >= 0) playAt(target);
  else if (loaded_) seek(0.0);
}

void VideoPlayer::seek(double seconds) {
  if (!loaded_ || loading_ || !std::isfinite(seconds)) return;
  invalidateSnapshot();
  double target = std::max(0.0, seconds);
  if (duration_ > 0) target = std::min(target, duration_);
  if (ended_ && (duration_ <= 0 || target < duration_ - 0.25)) {
    ended_ = false;
    eofHandled_ = false;
    emit stateChanged();
  }
  position_ = target;
  setDouble("time-pos", target);
  emit positionChanged();
}

void VideoPlayer::seekBy(double delta) {
  if (!loaded_ || loading_ || !std::isfinite(delta)) return;
  seek(position_ + delta);
}

void VideoPlayer::frameStep() {
  if (!loaded_ || loading_) return;
  command({QStringLiteral("frame-step")});
}

void VideoPlayer::frameBackStep() {
  if (!loaded_ || loading_) return;
  command({QStringLiteral("frame-back-step")});
}

// ---- tracks, subtitles, loop, screenshot ----------------------------------------------------------------------

void VideoPlayer::setSubtitleTrack(int id) {
  if (id < 0) id = 0;
  invalidateSnapshot();
  if (loaded_ && !loading_) setString("sid", id <= 0 ? QStringLiteral("no") : QString::number(id));
  subtitleTrack_ = id;
  if (id > 0) lastSubtitleTrack_ = id;
  if (!applyingPrefs_) rememberTrackLanguage(QStringLiteral("subLang"), id, subtitleTracks_);
  for (QVariant& entry : subtitleTracks_) {
    QVariantMap map = entry.toMap();
    map[QStringLiteral("selected")] = map.value(QStringLiteral("id")).toInt() == id;
    entry = map;
  }
  emit tracksChanged();
}

void VideoPlayer::setSecondarySubtitleTrack(int id) {
  if (id < 0) id = 0;
  invalidateSnapshot();
  if (loaded_ && !loading_) setString("secondary-sid", id <= 0 ? QStringLiteral("no") : QString::number(id));
  secondaryTrack_ = id;
  if (!secondarySubtitleText_.isEmpty()) {
    secondarySubtitleText_.clear();
    emit secondarySubtitleTextChanged();
  }
  if (!applyingPrefs_) rememberTrackLanguage(QStringLiteral("secondLang"), id, subtitleTracks_);
  emit tracksChanged();
}

void VideoPlayer::setAudioTrack(int id) {
  if (id < 0) id = 0;
  invalidateSnapshot();
  if (loaded_ && !loading_) setString("aid", id <= 0 ? QStringLiteral("no") : QString::number(id));
  audioTrack_ = id;
  if (!applyingPrefs_) rememberTrackLanguage(QStringLiteral("audioLang"), id, audioTracks_);
  for (QVariant& entry : audioTracks_) {
    QVariantMap map = entry.toMap();
    map[QStringLiteral("selected")] = map.value(QStringLiteral("id")).toInt() == id;
    entry = map;
  }
  emit tracksChanged();
}

bool VideoPlayer::addSubtitleFile(const QString& pathOrUrl, bool secondary) {
  const QString path = localPathOf(pathOrUrl);
  const QFileInfo info(path);
  if (!info.exists() || !info.isFile()) {
    emit notice(tr("That subtitle file does not exist."));
    return false;
  }
  if (!loaded_ || loading_) {
    emit notice(tr("Open a video first, then load its subtitle."));
    return false;
  }
  // Reuse the existing track when this file was already loaded, so the track list does not grow duplicates.
  const QString wanted = QDir::cleanPath(info.absoluteFilePath());
  for (const QVariant& entry : subtitleTracks_) {
    const QVariantMap map = entry.toMap();
    const QString file = map.value(QStringLiteral("externalFile")).toString();
    if (file.isEmpty()) continue;
    if (QDir::cleanPath(QFileInfo(file).absoluteFilePath()) != wanted) continue;
    const int id = map.value(QStringLiteral("id")).toInt();
    if (id <= 0) continue;
    if (secondary) {
      pendingSecondaryPath_.clear();
      setSecondarySubtitleTrack(id);
      emit notice(tr("Using existing second subtitle track: %1").arg(info.fileName()));
    } else {
      setSubtitleTrack(id);
      emit notice(tr("Using existing subtitle track: %1").arg(info.fileName()));
    }
    return true;
  }
  if (secondary && !pendingSecondaryPath_.isEmpty() &&
      QDir::cleanPath(QFileInfo(pendingSecondaryPath_).absoluteFilePath()) == wanted) {
    return true;  // Already adding this file as the second subtitle.
  }
  if (!secondary && !pendingMainPath_.isEmpty() &&
      QDir::cleanPath(QFileInfo(pendingMainPath_).absoluteFilePath()) == wanted) {
    return true;  // Already adding this file as the main subtitle.
  }
  if (secondary) {
    // Added without selecting it, then hooked up as the second subtitle once the snapshot reports its track id.
    const int rc = command({QStringLiteral("sub-add"), info.absoluteFilePath(), QStringLiteral("cached")});
    if (rc < 0) {
      emit notice(tr("Could not load the subtitle: %1").arg(mpvErrorText(rc)));
      return false;
    }
    pendingSecondaryPath_ = info.absoluteFilePath();
    requestSnapshot();
    emit notice(tr("Second subtitle loaded: %1").arg(info.fileName()));
    return true;
  }
  const int rc = command({QStringLiteral("sub-add"), info.absoluteFilePath(), QStringLiteral("select")});
  if (rc < 0) {
    emit notice(tr("Could not load the subtitle: %1").arg(mpvErrorText(rc)));
    return false;
  }
  pendingMainPath_ = info.absoluteFilePath();
  requestSnapshot();
  emit notice(tr("Subtitle loaded: %1").arg(info.fileName()));
  return true;
}

bool VideoPlayer::removeSubtitleTrack(int id) {
  if (id <= 0) return false;
  if (!loaded_ || loading_) return false;
  bool external = false;
  QString externalFile;
  for (const QVariant& entry : subtitleTracks_) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("id")).toInt() != id) continue;
    external = map.value(QStringLiteral("external")).toBool();
    externalFile = map.value(QStringLiteral("externalFile")).toString();
    break;
  }
  if (!external) {
    emit notice(tr("Embedded subtitle tracks cannot be removed."));
    return false;
  }
  const int rc = command({QStringLiteral("sub-remove"), QString::number(id)});
  if (rc < 0) {
    emit notice(tr("Could not remove the subtitle track: %1").arg(mpvErrorText(rc)));
    return false;
  }
  if (!externalFile.isEmpty()) {
    const QString removedFile = QDir::cleanPath(QFileInfo(externalFile).absoluteFilePath());
    if (!pendingSecondaryPath_.isEmpty() &&
        removedFile == QDir::cleanPath(QFileInfo(pendingSecondaryPath_).absoluteFilePath()))
      pendingSecondaryPath_.clear();
    if (!pendingMainPath_.isEmpty() &&
        removedFile == QDir::cleanPath(QFileInfo(pendingMainPath_).absoluteFilePath()))
      pendingMainPath_.clear();
  }
  if (subtitleTrack_ == id) {
    subtitleTrack_ = 0;
    if (lastSubtitleTrack_ == id) lastSubtitleTrack_ = 0;
    emit tracksChanged();
  }
  if (secondaryTrack_ == id) {
    secondaryTrack_ = 0;
    if (!secondarySubtitleText_.isEmpty()) {
      secondarySubtitleText_.clear();
      emit secondarySubtitleTextChanged();
    }
    emit tracksChanged();
  }
  invalidateSnapshot();
  requestSnapshot();
  emit notice(tr("Subtitle track removed."));
  return true;
}

void VideoPlayer::nudgeSubDelay(int milliseconds) { setSubDelay(subDelay_ + static_cast<double>(milliseconds) / 1000.0); }
void VideoPlayer::nudgeSub2Delay(int milliseconds) { setSub2Delay(sub2Delay_ + static_cast<double>(milliseconds) / 1000.0); }
void VideoPlayer::nudgeAudioDelay(int milliseconds) { setAudioDelay(audioDelay_ + static_cast<double>(milliseconds) / 1000.0); }

void VideoPlayer::toggleSubtitles() {
  if (subtitleTrack_ > 0) {
    lastSubtitleTrack_ = subtitleTrack_;
    setSubtitleTrack(0);
    return;
  }
  if (lastSubtitleTrack_ > 0) {
    setSubtitleTrack(lastSubtitleTrack_);
    return;
  }
  if (subtitleTracks_.isEmpty()) {
    emit notice(tr("This video has no subtitles."));
    return;
  }
  int preferred = 0;
  for (const QVariant& entry : subtitleTracks_) {
    const QVariantMap map = entry.toMap();
    if (preferred == 0 || map.value(QStringLiteral("default")).toBool())
      preferred = map.value(QStringLiteral("id")).toInt();
    if (map.value(QStringLiteral("default")).toBool()) break;
  }
  if (preferred > 0) setSubtitleTrack(preferred);
}

void VideoPlayer::cycleSubtitleTrack() {
  if (subtitleTracks_.isEmpty()) {
    emit notice(tr("This video has no subtitles."));
    return;
  }
  int first = subtitleTracks_.first().toMap().value(QStringLiteral("id")).toInt();
  if (subtitleTrack_ == 0) {
    setSubtitleTrack(first);
    return;
  }
  for (int i = 0; i < subtitleTracks_.size(); ++i) {
    const int id = subtitleTracks_.at(i).toMap().value(QStringLiteral("id")).toInt();
    if (id != subtitleTrack_) continue;
    if (i + 1 < subtitleTracks_.size())
      setSubtitleTrack(subtitleTracks_.at(i + 1).toMap().value(QStringLiteral("id")).toInt());
    else
      setSubtitleTrack(0);
    return;
  }
  setSubtitleTrack(first);
}

void VideoPlayer::setSubDelay(double value) {
  if (!std::isfinite(value)) return;
  value = std::round(std::clamp(value, -60.0, 60.0) * 100.0) / 100.0;
  if (std::abs(value - subDelay_) < 0.0005) return;
  subDelay_ = value;
  setDouble("sub-delay", subDelay_);
  emit delayChanged();
}

void VideoPlayer::setSub2Delay(double value) {
  if (!std::isfinite(value)) return;
  value = std::round(std::clamp(value, -60.0, 60.0) * 100.0) / 100.0;
  if (std::abs(value - sub2Delay_) < 0.0005) return;
  sub2Delay_ = value;
  setDouble("secondary-sub-delay", sub2Delay_);
  emit delayChanged();
}

void VideoPlayer::setAudioDelay(double value) {
  if (!std::isfinite(value)) return;
  value = std::round(std::clamp(value, -30.0, 30.0) * 100.0) / 100.0;
  if (std::abs(value - audioDelay_) < 0.0005) return;
  audioDelay_ = value;
  setDouble("audio-delay", audioDelay_);
  emit delayChanged();
}

void VideoPlayer::setLoopA() {
  if (!loaded_ || loading_) return;
  loopA_ = position_;
  loopB_ = -1.0;
  loopActive_ = false;
  setString("ab-loop-a", QStringLiteral("no"));
  setString("ab-loop-b", QStringLiteral("no"));
  emit loopChanged();
}

void VideoPlayer::setLoopB() {
  if (!loaded_ || loading_) return;
  if (loopA_ < 0) loopA_ = 0.0;
  const double point = position_;
  if (point <= loopA_ + 0.4) {
    emit notice(tr("Move forward before setting loop point B."));
    return;
  }
  loopB_ = point;
  loopActive_ = true;
  setString("ab-loop-a", QString::number(loopA_, 'f', 3));
  setString("ab-loop-b", QString::number(loopB_, 'f', 3));
  if (position_ < loopA_ || position_ >= loopB_) {
    position_ = loopA_;
    setDouble("time-pos", loopA_);
    emit positionChanged();
  }
  emit loopChanged();
  emit notice(tr("A-B loop: %1 – %2").arg(formatTime(loopA_), formatTime(loopB_)));
}

void VideoPlayer::clearLoopAB() {
  if (!loopActive_ && loopA_ < 0 && loopB_ < 0) return;
  loopActive_ = false;
  loopA_ = -1.0;
  loopB_ = -1.0;
  setString("ab-loop-a", QStringLiteral("no"));
  setString("ab-loop-b", QStringLiteral("no"));
  emit loopChanged();
}

void VideoPlayer::seekToChapter(int index) {
  if (index < 0 || index >= chapters_.size()) return;
  const double time = chapters_.at(index).toMap().value(QStringLiteral("time")).toDouble();
  seek(time);
}

void VideoPlayer::takeScreenshot() {
  if (!loaded_ || loading_) {
    emit screenshotFailed(tr("Nothing is playing."));
    return;
  }
  if (screenshotPending_) {
    emit notice(tr("A screenshot is already being saved."));
    return;
  }
  QString directory = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  if (directory.isEmpty()) directory = QFileInfo(currentPath()).absolutePath();
  if (directory.isEmpty()) directory = QDir::homePath();
  directory = QDir(directory).filePath(QStringLiteral("Rancha"));
  if (!QDir().mkpath(directory)) {
    emit screenshotFailed(tr("Could not create the screenshots folder: %1").arg(directory));
    return;
  }
  QString base = title();
  base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|%\\x00-\\x1f]")), QStringLiteral("_"));
  base = base.trimmed();
  while (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' '))) base.chop(1);
  if (base.isEmpty()) base = QStringLiteral("Rancha video");
  if (base.size() > 80) base.truncate(80);
  const QString positionText = formatTime(position_).replace(QLatin1Char(':'), QLatin1Char('-'));
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
  QString filePath = QDir(directory).filePath(QStringLiteral("%1-%2-%3.png").arg(base, positionText, stamp));
  for (int n = 2; QFileInfo::exists(filePath) && n < 1000; ++n)
    filePath = QDir(directory).filePath(QStringLiteral("%1-%2-%3-%4.png").arg(base, positionText, stamp).arg(n));
#if RANCHA_HAVE_MPV
  if (!handle_) {
    emit screenshotFailed(tr("Nothing is playing."));
    return;
  }
  QByteArray cmd("screenshot-raw");
  QByteArray flag("subtitles");
  QByteArray fmt("rgba");
  mpv_node argValues[3]{};
  argValues[0].format = MPV_FORMAT_STRING;
  argValues[0].u.string = cmd.data();
  argValues[1].format = MPV_FORMAT_STRING;
  argValues[1].u.string = flag.data();
  argValues[2].format = MPV_FORMAT_STRING;
  argValues[2].u.string = fmt.data();
  mpv_node_list argList{};
  argList.num = 3;
  argList.values = argValues;
  mpv_node args{};
  args.format = MPV_FORMAT_NODE_ARRAY;
  args.u.list = &argList;
  const int rc = mpv_command_node_async(handle_, kScreenshotReplyId, &args);
  if (rc < 0) {
    emit screenshotFailed(tr("Could not save the screenshot: %1").arg(mpvErrorText(rc)));
    return;
  }
  screenshotPending_ = true;
  screenshotPath_ = filePath;
#else
  emit screenshotFailed(tr("The video player could not start (libmpv is missing or failed)."));
#endif
}

void VideoPlayer::requestPreview(double seconds) {
  if (!loaded_ || loading_ || settings_.audioOnly || currentIndex_ < 0 ||
      currentIndex_ >= static_cast<int>(playlist_.size()))
    return;
  if (!preview_) return;
  double target = std::max(0.0, seconds);
  if (duration_ > 0) target = std::min(target, std::max(0.0, duration_ - 0.05));
  previewRequestPath_ = playlist_[currentIndex_].path;
  preview_->request(previewRequestPath_, target);
}

void VideoPlayer::resetVideoAdjustments() {
  zoom_ = 0.0;
  panX_ = 0.0;
  panY_ = 0.0;
  rotation_ = 0;
  aspect_ = QStringLiteral("auto");
  deinterlace_ = QStringLiteral("no");
  brightness_ = 0.0;
  contrast_ = 0.0;
  saturation_ = 0.0;
  gamma_ = 0.0;
  hue_ = 0.0;
  applyVideoAdjustments();
  emit adjustmentsChanged();
}

QString VideoPlayer::formatTime(double seconds) const {
  if (!std::isfinite(seconds) || seconds < 0) seconds = 0;
  const qint64 total = static_cast<qint64>(std::floor(seconds));
  const qint64 h = total / 3600;
  const qint64 m = (total % 3600) / 60;
  const qint64 s = total % 60;
  if (h > 0)
    return QStringLiteral("%1:%2:%3")
        .arg(h)
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'));
  return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

// ---- settings setters -----------------------------------------------------------------------------------------

void VideoPlayer::setVolume(int value) {
  const int clean = std::clamp(value, 0, 100);
  if (clean == settings_.volume) return;
  settings_.volume = clean;
  applyVolume();
  scheduleSettingsSave();
  emit volumeChanged();
}

void VideoPlayer::setMuted(bool value) {
  if (value == settings_.muted) return;
  settings_.muted = value;
  applyVolume();
  scheduleSettingsSave();
  emit volumeChanged();
}

void VideoPlayer::setSpeed(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 0.25, 4.0) * 100.0) / 100.0;
  if (std::abs(clean - settings_.speed) < 0.0005) return;
  settings_.speed = clean;
  setDouble("speed", settings_.speed);
  scheduleSettingsSave();
  emit speedChanged();
}

void VideoPlayer::setRepeat(const QString& value) {
  const QString clean = value == QLatin1String("all") || value == QLatin1String("one") ? value : QStringLiteral("off");
  const std::string next = clean.toStdString();
  if (next == settings_.repeat) return;
  settings_.repeat = next;
  scheduleSettingsSave();
  emit modeChanged();
}

void VideoPlayer::setShuffle(bool value) {
  if (value == settings_.shuffle) return;
  settings_.shuffle = value;
  scheduleSettingsSave();
  emit modeChanged();
}

void VideoPlayer::setAutoPlayNext(bool value) {
  if (value == settings_.autoPlayNext) return;
  settings_.autoPlayNext = value;
  scheduleSettingsSave();
  emit modeChanged();
}

void VideoPlayer::setHwdec(const QString& value) {
  static const QStringList allowed{QStringLiteral("no"),      QStringLiteral("auto-safe"), QStringLiteral("auto"),
                                   QStringLiteral("vaapi"),   QStringLiteral("nvdec"),     QStringLiteral("vdpau"),
                                   QStringLiteral("d3d11va"), QStringLiteral("dxva2"),     QStringLiteral("videotoolbox")};
  const QString clean = allowed.contains(value) ? value : QStringLiteral("auto-safe");
  const std::string next = clean.toStdString();
  if (next == settings_.hwdec) return;
  settings_.hwdec = next;
  hwdecQueue_ = hwdecCandidates(settings_.hwdec, settings_.hwdecFallback);
  hwdecQueueIndex_ = 0;
  setString("hwdec", hwdecQueue_.value(0, QStringLiteral("no")).toUtf8().constData());
  scheduleSettingsSave();
  emit settingsChanged();
  if (loaded_ && !loading_)
    emit notice(tr("Hardware decoding will change the next time this video is opened."));
}

void VideoPlayer::setHwdecFallback(bool value) {
  if (value == settings_.hwdecFallback) return;
  settings_.hwdecFallback = value;
  hwdecQueue_.clear();
  hwdecQueueIndex_ = 0;
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setToneMapping(const QString& value) {
  static const QStringList allowed{QStringLiteral("auto"),    QStringLiteral("clip"),   QStringLiteral("mobius"),
                                   QStringLiteral("reinhard"), QStringLiteral("hable"), QStringLiteral("gamma"),
                                   QStringLiteral("linear"),   QStringLiteral("spline"), QStringLiteral("bt.2390"),
                                   QStringLiteral("bt.2446a"), QStringLiteral("st2094-40"), QStringLiteral("st2094-10")};
  const QString clean = allowed.contains(value) ? value : QStringLiteral("auto");
  if (clean.toStdString() == settings_.toneMapping) return;
  settings_.toneMapping = clean.toStdString();
  applyHdrAndToneMapping();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setTargetPeak(int value) {
  const int clean = value <= 0 ? 0 : std::clamp(value, 100, 4000);
  if (clean == settings_.targetPeak) return;
  settings_.targetPeak = clean;
  applyHdrAndToneMapping();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setHdrComputePeak(bool value) {
  if (value == settings_.hdrComputePeak) return;
  settings_.hdrComputePeak = value;
  applyHdrAndToneMapping();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setAudioDevice(const QString& value) {
  QString clean = value.trimmed();
  if (clean.isEmpty()) clean = QStringLiteral("auto");
  if (clean.toStdString() == settings_.audioDevice) return;
  settings_.audioDevice = clean.toStdString();
  setString("audio-device", clean);
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setAudioEffect(const QString& value) {
  static const QStringList allowed{QStringLiteral("off"), QStringLiteral("night"), QStringLiteral("normalize"),
                                   QStringLiteral("loudnorm")};
  const QString clean = allowed.contains(value) ? value : QStringLiteral("off");
  if (clean.toStdString() == settings_.audioEffect) return;
  settings_.audioEffect = clean.toStdString();
  applyAudioFilters();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setEqualizerOn(bool value) {
  if (value == settings_.equalizerOn) return;
  settings_.equalizerOn = value;
  applyAudioFilters();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setEqualizer(const QVariantList& value) {
  std::vector<int> bands(10, 0);
  for (int i = 0; i < 10 && i < value.size(); ++i) bands[static_cast<std::size_t>(i)] = std::clamp(value.at(i).toInt(), -12, 12);
  if (bands == settings_.equalizer) return;
  settings_.equalizer = bands;
  applyAudioFilters();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setSkipIntroAuto(bool value) {
  if (value == settings_.skipIntroAuto) return;
  settings_.skipIntroAuto = value;
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setSkipOutroAuto(bool value) {
  if (value == settings_.skipOutroAuto) return;
  settings_.skipOutroAuto = value;
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setRememberTracks(bool value) {
  if (value == settings_.rememberTracks) return;
  settings_.rememberTracks = value;
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setAudioOnly(bool value) {
  if (value == settings_.audioOnly) return;
  settings_.audioOnly = value;
  applyAudioOnly();
  scheduleSettingsSave();
  emit displayModeChanged();
  emit stateChanged();
  emit frameReady();
}

void VideoPlayer::setSubSearchLang(const QString& value) {
  static const QStringList allowed{QStringLiteral("en"), QStringLiteral("fa"), QStringLiteral("en,fa"),
                                   QStringLiteral("ar"), QStringLiteral("tr"), QStringLiteral("fr"),
                                   QStringLiteral("es"), QStringLiteral("de"), QStringLiteral("ru"),
                                   QStringLiteral("ja"), QStringLiteral("ko"), QStringLiteral("zh")};
  const QString clean = allowed.contains(value) ? value : QStringLiteral("en");
  if (clean.toStdString() == settings_.subSearchLang) return;
  settings_.subSearchLang = clean.toStdString();
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setMpvLog(bool value) {
  if (value == settings_.mpvLog) return;
  settings_.mpvLog = value;
#if RANCHA_HAVE_MPV
  if (handle_) mpv_request_log_messages(handle_, value ? "info" : "no");
#endif
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setAutoLoadSubs(bool value) {
  if (value == settings_.autoLoadSubs) return;
  settings_.autoLoadSubs = value;
  setString("sub-auto", value ? QStringLiteral("fuzzy") : QStringLiteral("no"));
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setResumePlayback(bool value) {
  if (value == settings_.resumePlayback) return;
  settings_.resumePlayback = value;
  scheduleSettingsSave();
  emit settingsChanged();
}

void VideoPlayer::setSubScale(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 0.5, 2.5) * 100.0) / 100.0;
  if (std::abs(clean - settings_.subScale) < 0.0005) return;
  settings_.subScale = clean;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSubPos(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 0.0, 150.0));
  if (std::abs(clean - settings_.subPos) < 0.0005) return;
  settings_.subPos = clean;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSubFontSize(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 20.0, 90.0));
  if (std::abs(clean - settings_.subFontSize) < 0.0005) return;
  settings_.subFontSize = clean;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSubBold(bool value) {
  if (value == settings_.subBold) return;
  settings_.subBold = value;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSubColor(const QString& value) {
  const QString clean = normalizeHexColor(value);
  if (clean.isEmpty()) return;
  const std::string next = clean.toStdString();
  if (next == settings_.subColor) return;
  settings_.subColor = next;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSubBackground(int value) {
  const int clean = std::clamp(value, 0, 100);
  if (clean == settings_.subBackground) return;
  settings_.subBackground = clean;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSubOutline(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 0.0, 8.0) * 10.0) / 10.0;
  if (std::abs(clean - settings_.subOutline) < 0.0005) return;
  settings_.subOutline = clean;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setForceSubStyle(bool value) {
  if (value == settings_.forceSubStyle) return;
  settings_.forceSubStyle = value;
  applySubtitleStyle();
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSub2Scale(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 0.5, 2.5) * 100.0) / 100.0;
  if (std::abs(clean - settings_.sub2Scale) < 0.0005) return;
  settings_.sub2Scale = clean;
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSub2Pos(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 0.0, 150.0));
  if (std::abs(clean - settings_.sub2Pos) < 0.0005) return;
  settings_.sub2Pos = clean;
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSub2FontSize(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, 20.0, 90.0));
  if (std::abs(clean - settings_.sub2FontSize) < 0.0005) return;
  settings_.sub2FontSize = clean;
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSub2Bold(bool value) {
  if (value == settings_.sub2Bold) return;
  settings_.sub2Bold = value;
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSub2Color(const QString& value) {
  const QString clean = normalizeHexColor(value);
  if (clean.isEmpty()) return;
  const std::string next = clean.toStdString();
  if (next == settings_.sub2Color) return;
  settings_.sub2Color = next;
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setSub2Background(int value) {
  const int clean = std::clamp(value, 0, 100);
  if (clean == settings_.sub2Background) return;
  settings_.sub2Background = clean;
  scheduleSettingsSave();
  emit subtitleStyleChanged();
}

void VideoPlayer::setVideoZoom(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, -2.0, 3.0) * 100.0) / 100.0;
  if (std::abs(clean - zoom_) < 0.0005) return;
  zoom_ = clean;
  setDouble("video-zoom", zoom_);
  emit adjustmentsChanged();
}

void VideoPlayer::setVideoPanX(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, -2.0, 2.0) * 1000.0) / 1000.0;
  if (std::abs(clean - panX_) < 0.0005) return;
  panX_ = clean;
  setDouble("video-pan-x", panX_);
  emit adjustmentsChanged();
}

void VideoPlayer::setVideoPanY(double value) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, -2.0, 2.0) * 1000.0) / 1000.0;
  if (std::abs(clean - panY_) < 0.0005) return;
  panY_ = clean;
  setDouble("video-pan-y", panY_);
  emit adjustmentsChanged();
}

void VideoPlayer::setVideoRotation(int value) {
  const int clean = ((value % 360) + 360) % 360;
  if (clean == rotation_) return;
  rotation_ = clean;
  setString("video-rotate", QString::number(rotation_));
  emit adjustmentsChanged();
}

void VideoPlayer::setAspect(const QString& value) {
  const QString clean = isAllowedAspect(value) ? value : QStringLiteral("auto");
  if (clean == aspect_) return;
  aspect_ = clean;
  setString("video-aspect-override", aspect_ == QLatin1String("auto") ? QStringLiteral("no") : aspect_);
  emit adjustmentsChanged();
}

void VideoPlayer::setDeinterlace(const QString& value) {
  const QString clean = value == QLatin1String("yes") || value == QLatin1String("auto") ? value : QStringLiteral("no");
  if (clean == deinterlace_) return;
  deinterlace_ = clean;
  setString("deinterlace", deinterlace_);
  emit adjustmentsChanged();
}

void VideoPlayer::setBrightness(double value) { setVideoAdjustment(brightness_, value, "brightness"); }
void VideoPlayer::setContrast(double value) { setVideoAdjustment(contrast_, value, "contrast"); }
void VideoPlayer::setSaturation(double value) { setVideoAdjustment(saturation_, value, "saturation"); }
void VideoPlayer::setGamma(double value) { setVideoAdjustment(gamma_, value, "gamma"); }
void VideoPlayer::setHue(double value) { setVideoAdjustment(hue_, value, "hue"); }

void VideoPlayer::setVideoAdjustment(double& field, double value, const char* property) {
  if (!std::isfinite(value)) return;
  const double clean = std::round(std::clamp(value, -100.0, 100.0) * 10.0) / 10.0;
  if (std::abs(clean - field) < 0.0005) return;
  field = clean;
  setDouble(property, field);
  emit adjustmentsChanged();
}

// ---- properties read by QML -----------------------------------------------------------------------------------

// ---- per-show preferences, intro/outro skipping, hardware decoding probe, logs --------------------------------

void VideoPlayer::loadProfiles() {
  try {
    QFile file(stateFilePath(rancha::dataPaths().videoProfiles()));
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (doc.isObject()) profiles_ = doc.object();
  } catch (const std::exception& error) {
    qWarning("Could not read the video profiles: %s", error.what());
  }
}

void VideoPlayer::saveProfilesNow() {
  try {
    const QString path = stateFilePath(rancha::dataPaths().videoProfiles());
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(QJsonDocument(profiles_).toJson(QJsonDocument::Indented));
    file.commit();
  } catch (const std::exception& error) {
    qWarning("Could not save the video profiles: %s", error.what());
  }
}

QString VideoPlayer::showKeyFor(const QString& path) const {
  const QFileInfo info(path);
  QString base = info.completeBaseName().toLower();
  if (base.isEmpty()) base = info.fileName().toLower();
  // Folder-based shows (Season 1/Episode 2) often carry the show name in the parent folder.
  const QString folder = info.dir().dirName().toLower();
  if (base.isEmpty() || base.size() < 2) base = folder;
  QString cleaned = base;
  cleaned.remove(QRegularExpression(QStringLiteral(R"(\[[^\]]*\])")));
  cleaned.remove(QRegularExpression(QStringLiteral(R"(\([^)]*\))")));
  cleaned.remove(QRegularExpression(
      QStringLiteral(R"RE((?i)(?:[._ -]*(?:s\d{1,2}e\d{1,2}|\d{1,2}x\d{1,2}|ep?[ ._-]?\d{1,3}|season[ ._-]?\d+|episode[ ._-]?\d+))(?=$|[._ -]))RE")));
  cleaned.remove(QRegularExpression(QStringLiteral(R"((?:[._ -]+\d{1,3})+$)")));
  cleaned.replace(QRegularExpression(QStringLiteral(R"([._ -]+)")), QStringLiteral(" "));
  cleaned = cleaned.trimmed();
  return cleaned.isEmpty() ? base : cleaned;
}

QString VideoPlayer::currentShowKey() const {
  const QString path = currentPath();
  return path.isEmpty() ? QString() : showKeyFor(path);
}

void VideoPlayer::applyRememberedTracks() {
  if (!settings_.rememberTracks) return;
  const QString show = currentShowKey();
  if (show.isEmpty()) return;
  const QJsonObject shows = profiles_.value(QStringLiteral("shows")).toObject();
  const QJsonObject prefs = shows.value(show).toObject();
  if (prefs.isEmpty()) return;
  auto findTrack = [](const QVariantList& tracks, const QString& lang) -> int {
    if (lang.trimmed().isEmpty()) return 0;
    for (const QVariant& entry : tracks) {
      const QVariantMap map = entry.toMap();
      if (map.value(QStringLiteral("lang")).toString().trimmed().compare(lang, Qt::CaseInsensitive) == 0)
        return map.value(QStringLiteral("id")).toInt();
    }
    return 0;
  };
  const int sub = findTrack(subtitleTracks_, prefs.value(QStringLiteral("subLang")).toString());
  const int second = findTrack(subtitleTracks_, prefs.value(QStringLiteral("secondLang")).toString());
  const int audio = findTrack(audioTracks_, prefs.value(QStringLiteral("audioLang")).toString());
  applyingPrefs_ = true;
  if (sub > 0 && sub != subtitleTrack_) setSubtitleTrack(sub);
  if (second > 0 && second != secondaryTrack_ && second != subtitleTrack_) setSecondarySubtitleTrack(second);
  if (audio > 0 && audio != audioTrack_) setAudioTrack(audio);
  applyingPrefs_ = false;
}

void VideoPlayer::rememberTrackLanguage(const QString& field, int trackId, const QVariantList& tracks) {
  if (!settings_.rememberTracks || applyingPrefs_ || trackId <= 0) return;
  const QString show = currentShowKey();
  if (show.isEmpty()) return;
  QString lang;
  for (const QVariant& entry : tracks) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("id")).toInt() == trackId) {
      lang = map.value(QStringLiteral("lang")).toString().trimmed().toLower();
      break;
    }
  }
  if (lang.isEmpty()) return;
  QJsonObject shows = profiles_.value(QStringLiteral("shows")).toObject();
  QJsonObject prefs = shows.value(show).toObject();
  if (prefs.value(field).toString() == lang) return;
  prefs.insert(field, lang);
  shows.insert(show, prefs);
  profiles_.insert(QStringLiteral("shows"), shows);
  saveProfilesNow();
}

void VideoPlayer::updateSkipState() {
  bool intro = false;
  bool outro = false;
  if (loaded_ && !loading_) {
    double start = 0, end = 0;
    if (currentSkipRange(QStringLiteral("intro"), &start, &end) && position_ >= start && position_ < end - 0.4) intro = true;
    if (currentSkipRange(QStringLiteral("outro"), &start, &end) && position_ >= start && position_ < end - 0.4) outro = true;
    if (currentChapter_ >= 0 && currentChapter_ < chapters_.size()) {
      const QVariantMap chapter = chapters_.at(currentChapter_).toMap();
      const QString title = chapter.value(QStringLiteral("title")).toString();
      const double next = currentChapter_ + 1 < chapters_.size()
                             ? chapters_.at(currentChapter_ + 1).toMap().value(QStringLiteral("time")).toDouble()
                             : duration_;
      if (next > position_ + 0.4) {
        if (chapterTitleIsIntro(title)) intro = true;
        if (chapterTitleIsOutro(title)) outro = true;
      }
    }
  }
  if (intro != skipIntroAvailable_ || outro != skipOutroAvailable_) {
    skipIntroAvailable_ = intro;
    skipOutroAvailable_ = outro;
    emit skipChanged();
  }
}

bool VideoPlayer::currentSkipRange(const QString& which, double* start, double* end) const {
  const QString path = currentPath();
  if (path.isEmpty()) return false;
  const QJsonObject skips = profiles_.value(QStringLiteral("skips")).toObject();
  const QJsonObject entry = skips.value(QFileInfo(path).absoluteFilePath()).toObject();
  if (entry.isEmpty()) return false;
  const QJsonValue a = entry.value(which + QStringLiteral("Start"));
  const QJsonValue b = entry.value(which + QStringLiteral("End"));
  if (!a.isDouble() || !b.isDouble()) return false;
  const double s = a.toDouble();
  const double e = b.toDouble();
  if (s < 0 || e <= s + 0.4) return false;
  if (start) *start = s;
  if (end) *end = e;
  return true;
}

void VideoPlayer::maybeAutoSkip() {
  if (loading_ || !loaded_ || paused_ || ended_) return;
  auto skipRange = [this](const QString& which, double* start, double* end) {
    return currentSkipRange(which, start, end) && position_ >= *start && position_ < *end - 0.5;
  };
  double start = 0, end = 0;
  if (settings_.skipIntroAuto && !autoSkippedIntro_) {
    bool active = skipRange(QStringLiteral("intro"), &start, &end);
    double target = end;
    if (!active && currentChapter_ >= 0 && currentChapter_ < chapters_.size() &&
        chapterTitleIsIntro(chapters_.at(currentChapter_).toMap().value(QStringLiteral("title")).toString())) {
      const double next = currentChapter_ + 1 < chapters_.size()
                              ? chapters_.at(currentChapter_ + 1).toMap().value(QStringLiteral("time")).toDouble()
                              : std::min(duration_ > 0 ? duration_ : position_ + 90.0, position_ + 120.0);
      if (next > position_ + 0.5) {
        active = true;
        target = next;
      }
    }
    if (active && target > position_ + 0.5) {
      autoSkippedIntro_ = true;
      seek(target);
      emit notice(tr("Skipped intro"));
      return;
    }
  }
  if (settings_.skipOutroAuto && !autoSkippedOutro_) {
    bool active = skipRange(QStringLiteral("outro"), &start, &end);
    double target = end;
    if (!active && currentChapter_ >= 0 && currentChapter_ < chapters_.size() &&
        chapterTitleIsOutro(chapters_.at(currentChapter_).toMap().value(QStringLiteral("title")).toString())) {
      const double next = currentChapter_ + 1 < chapters_.size()
                              ? chapters_.at(currentChapter_ + 1).toMap().value(QStringLiteral("time")).toDouble()
                              : (duration_ > 0 ? duration_ : position_ + 90.0);
      if (next > position_ + 0.5) {
        active = true;
        target = next;
      }
    }
    if (active && target > position_ + 0.5) {
      autoSkippedOutro_ = true;
      seek(target);
      emit notice(tr("Skipped outro"));
    }
  }
}

void VideoPlayer::skipIntro() {
  if (!loaded_ || loading_) return;
  double start = 0, end = 0;
  if (currentSkipRange(QStringLiteral("intro"), &start, &end) && position_ >= start && position_ < end) {
    seek(end);
    emit notice(tr("Skipped intro"));
    return;
  }
  if (currentChapter_ >= 0 && currentChapter_ < chapters_.size()) {
    const double next = currentChapter_ + 1 < chapters_.size()
                            ? chapters_.at(currentChapter_ + 1).toMap().value(QStringLiteral("time")).toDouble()
                            : duration_;
    if (next > position_ + 0.4) {
      seek(next);
      emit notice(tr("Skipped intro"));
      return;
    }
  }
  emit notice(tr("This video has no intro chapter or saved intro range."));
}

void VideoPlayer::skipOutro() {
  if (!loaded_ || loading_) return;
  double start = 0, end = 0;
  if (currentSkipRange(QStringLiteral("outro"), &start, &end) && position_ >= start && position_ < end) {
    seek(end);
    emit notice(tr("Skipped outro"));
    return;
  }
  if (currentChapter_ >= 0 && currentChapter_ < chapters_.size()) {
    // Outro chapters are usually the last one: jump to the end of the file.
    if (chapterTitleIsOutro(chapters_.at(currentChapter_).toMap().value(QStringLiteral("title")).toString())) {
      const double next = currentChapter_ + 1 < chapters_.size()
                              ? chapters_.at(currentChapter_ + 1).toMap().value(QStringLiteral("time")).toDouble()
                              : duration_;
      if (next > position_ + 0.4) {
        seek(next);
        emit notice(tr("Skipped outro"));
        return;
      }
    }
  }
  emit notice(tr("This video has no outro chapter or saved outro range."));
}

void VideoPlayer::setSkipPoint(const QString& kind) {
  const QString key = skipRangeKey(kind);
  if (key.isEmpty() || !loaded_ || loading_) return;
  const QString path = QFileInfo(currentPath()).absoluteFilePath();
  if (path.isEmpty()) return;
  QJsonObject skips = profiles_.value(QStringLiteral("skips")).toObject();
  QJsonObject entry = skips.value(path).toObject();
  entry.insert(key, position_);
  skips.insert(path, entry);
  profiles_.insert(QStringLiteral("skips"), skips);
  saveProfilesNow();
  updateSkipState();
  emit notice(tr("Saved %1 at %2").arg(kind, formatTime(position_)));
}

void VideoPlayer::clearSkipRange(const QString& which) {
  if (which != QLatin1String("intro") && which != QLatin1String("outro")) return;
  const QString path = QFileInfo(currentPath()).absoluteFilePath();
  if (path.isEmpty()) return;
  QJsonObject skips = profiles_.value(QStringLiteral("skips")).toObject();
  QJsonObject entry = skips.value(path).toObject();
  entry.remove(which + QStringLiteral("Start"));
  entry.remove(which + QStringLiteral("End"));
  skips.insert(path, entry);
  profiles_.insert(QStringLiteral("skips"), skips);
  saveProfilesNow();
  updateSkipState();
  emit notice(tr("Cleared the saved %1 range.").arg(which));
}

bool VideoPlayer::skipIntroAvailable() const { return skipIntroAvailable_; }

bool VideoPlayer::skipOutroAvailable() const { return skipOutroAvailable_; }

QString VideoPlayer::logPath() const {
  try {
    return stateFilePath(rancha::dataPaths().logs() / "mpv.log");
  } catch (const std::exception&) {
    return {};
  }
}

void VideoPlayer::appendMpvLog(const QString& text, const char* level) {
  if (!settings_.mpvLog || text.isEmpty()) return;
  const QString path = logPath();
  if (path.isEmpty()) return;
  QDir().mkpath(QFileInfo(path).absolutePath());
  const QString line = QStringLiteral("%1 %2\n").arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs), text);
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return;
  if (file.size() > 4 * 1024 * 1024) {
    file.close();
    QFile::remove(path + QStringLiteral(".1"));
    QFile::rename(path, path + QStringLiteral(".1"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return;
  }
  file.write(line.toUtf8());
  (void)level;
}

void VideoPlayer::detectHwdec() {
  QVariantMap report;
  QVariantList apis;
  QStringList details;
#if defined(Q_OS_LINUX)
  report[QStringLiteral("platform")] = QStringLiteral("Linux");
  bool renderNode = false;
  QDir dri(QStringLiteral("/dev/dri"));
  if (dri.exists()) {
    const QStringList nodes = dri.entryList(QStringList{QStringLiteral("renderD*")}, QDir::System | QDir::Files);
    renderNode = !nodes.isEmpty();
  }
  bool nvidia = false, amd = false, intel = false;
  QDir drm(QStringLiteral("/sys/class/drm"));
  if (drm.exists()) {
    for (const QString& card : drm.entryList(QStringList{QStringLiteral("card*")}, QDir::Dirs | QDir::System)) {
      if (card.contains(QLatin1Char('-'))) continue;
      QFile vendor(QStringLiteral("/sys/class/drm/%1/device/vendor").arg(card));
      if (!vendor.open(QIODevice::ReadOnly)) continue;
      const QString id = QString::fromLatin1(vendor.readAll()).trimmed().toLower();
      if (id == QLatin1String("0x10de")) nvidia = true;
      else if (id == QLatin1String("0x1002")) amd = true;
      else if (id == QLatin1String("0x8086")) intel = true;
    }
  }
  if (renderNode) {
    if (amd || intel) apis << QStringLiteral("vaapi");
    if (nvidia) {
      apis << QStringLiteral("nvdec");
      if (QStandardPaths::findExecutable(QStringLiteral("nvidia-smi")).isEmpty() == false)
        details << QStringLiteral("NVIDIA GPU seen; nvdec usually works when the proprietary driver is loaded.");
    }
    if (apis.isEmpty()) apis << QStringLiteral("vaapi");
    if (QStandardPaths::findExecutable(QStringLiteral("vainfo")).isEmpty())
      details << QStringLiteral("vainfo is not installed, so the VAAPI driver could not be listed here.");
    else if (amd || intel)
      details << QStringLiteral("Intel/AMD GPU with a DRM render node; VAAPI is usually the right choice.");
    details << QStringLiteral("Vulkan video decoding may also work when mpv was built with it.");
  } else {
    details << QStringLiteral("No /dev/dri/renderD* GPU render node was found; hardware decoding may not be available.");
  }
  if (apis.isEmpty()) apis << QStringLiteral("no");
  report[QStringLiteral("detail")] = details.join(QLatin1Char(' '));
#elif defined(Q_OS_WIN)
  report[QStringLiteral("platform")] = QStringLiteral("Windows");
  apis << QStringLiteral("d3d11va") << QStringLiteral("dxva2");
  report[QStringLiteral("detail")] = QStringLiteral("Windows offers D3D11VA and DXVA2 hardware decoding on most GPUs. Auto (safe) picks one and falls back to software if it fails.");
#elif defined(Q_OS_MACOS)
  report[QStringLiteral("platform")] = QStringLiteral("macOS");
  apis << QStringLiteral("videotoolbox");
  report[QStringLiteral("detail")] = QStringLiteral("macOS decodes with VideoToolbox.");
#else
  report[QStringLiteral("platform")] = QStringLiteral("Unknown");
  report[QStringLiteral("detail")] = QStringLiteral("Hardware decoding depends on what mpv finds on this system.");
#endif
  report[QStringLiteral("apis")] = apis;
  report[QStringLiteral("recommended")] =
      QStringList(autoHwdecCandidates()).value(0, QStringLiteral("no"));
  if (!mediaInfo_.isEmpty()) {
    report[QStringLiteral("current")] = mediaInfo_.value(QStringLiteral("hwdec")).toString();
    report[QStringLiteral("active")] = mediaInfo_.value(QStringLiteral("hwdecActive")).toBool();
  }
  hwdecReport_ = report;
  emit hwdecReportChanged();
  emit notice(hwdecReport_.value(QStringLiteral("detail")).toString());
}

void VideoPlayer::testHwdec() {
  if (hwdecTestRunning_) return;
  const QString path = currentPath();
  if (path.isEmpty() || !loaded_) {
    emit notice(tr("Open a video first, then test hardware decoding on it."));
    return;
  }
  const QString mode = hwdecCandidates(settings_.hwdec, settings_.hwdecFallback).value(0, QStringLiteral("no"));
  hwdecTestRunning_ = true;
  emit hwdecReportChanged();
  QThreadPool::globalInstance()->start([this, path, mode] {
    bool loaded = false;
    bool failed = false;
    QString active;
    QString error;
#if RANCHA_HAVE_MPV
    mpv_handle* probe = mpv_create();
    if (probe) {
      mpv_set_option_string(probe, "vo", "null");
      mpv_set_option_string(probe, "ao", "null");
      mpv_set_option_string(probe, "hwdec", mode.toUtf8().constData());
      mpv_set_option_string(probe, "audio", "no");
      mpv_set_option_string(probe, "config", "no");
      mpv_set_option_string(probe, "load-scripts", "no");
      mpv_set_option_string(probe, "ytdl", "no");
      mpv_set_option_string(probe, "terminal", "no");
      mpv_set_option_string(probe, "idle", "yes");
      mpv_set_option_string(probe, "pause", "yes");
      if (mpv_initialize(probe) >= 0) {
        const QByteArray file = path.toUtf8();
        const char* args[] = {"loadfile", file.constData(), "replace", nullptr};
        if (mpv_command(probe, args) >= 0) {
          QElapsedTimer timer;
          timer.start();
          while (timer.elapsed() < 9000) {
            mpv_event* ev = mpv_wait_event(probe, 0.25);
            if (!ev) continue;
            if (ev->event_id == MPV_EVENT_FILE_LOADED) {
              loaded = true;
              break;
            }
            if (ev->event_id == MPV_EVENT_END_FILE) {
              auto* end = static_cast<mpv_event_end_file*>(ev->data);
              if (end && end->reason == MPV_END_FILE_REASON_ERROR) {
                failed = true;
                error = mpvErrorText(end->error);
                break;
              }
            }
          }
        } else {
          failed = true;
        }
      } else {
        failed = true;
      }
      if (loaded) active = mpvGetString(probe, "hwdec-current");
      mpv_terminate_destroy(probe);
    } else {
      failed = true;
    }
#else
    failed = true;
#endif
    std::lock_guard<std::mutex> lock(g_frameMutex);
    if (s_instance != this) return;
    QMetaObject::invokeMethod(
        this,
        [this, loaded, failed, active, mode, error] {
          hwdecTestRunning_ = false;
          const bool hardware = loaded && !active.isEmpty() && active.compare(QLatin1String("no"), Qt::CaseInsensitive) != 0;
          QString message;
          if (loaded) {
            if (mode == QLatin1String("no"))
              message = tr("Test finished: playback in software decoding works.");
            else if (hardware)
              message = tr("Hardware decoding works with this video (%1).").arg(active);
            else
              message = tr("This video opened in software decoding (%1 is not used on this PC/codec). Auto (safe) falls back to software automatically.").arg(mode);
          } else if (failed) {
            message = tr("The test could not open this video%1.").arg(error.isEmpty() ? QString() : QStringLiteral(": ") + error);
          } else {
            message = tr("The test timed out before the video opened.");
          }
          QVariantMap report = hwdecReport_;
          report[QStringLiteral("testedMode")] = mode;
          report[QStringLiteral("testActive")] = active;
          report[QStringLiteral("testHardware")] = hardware;
          report[QStringLiteral("testMessage")] = message;
          hwdecReport_ = report;
          emit hwdecReportChanged();
          emit hwdecTested(hardware, active, message);
          emit notice(message);
        },
        Qt::QueuedConnection);
  });
}

QVariantList VideoPlayer::equalizer() const {
  QVariantList list;
  for (int i = 0; i < 10; ++i) list << (i < static_cast<int>(settings_.equalizer.size()) ? settings_.equalizer[i] : 0);
  return list;
}

void VideoPlayer::setEqualizerBand(int band, int gain) {
  if (band < 0 || band >= 10) return;
  const int value = std::clamp(gain, -12, 12);
  if (static_cast<int>(settings_.equalizer.size()) < 10) settings_.equalizer.resize(10, 0);
  if (settings_.equalizer[band] == value) return;
  settings_.equalizer[band] = value;
  applyAudioFilters();
  scheduleSettingsSave();
  emit settingsChanged();
}

QVariantList VideoPlayer::playlist() const {
  QVariantList out;
  out.reserve(static_cast<qsizetype>(playlist_.size()));
  for (int i = 0; i < static_cast<int>(playlist_.size()); ++i) {
    const Entry& entry = playlist_[static_cast<std::size_t>(i)];
    out.append(QVariantMap{
        {QStringLiteral("index"), i},
        {QStringLiteral("path"), entry.path},
        {QStringLiteral("title"), entry.title},
        {QStringLiteral("itemId"), entry.itemId},
        {QStringLiteral("current"), i == currentIndex_},
    });
  }
  return out;
}

QString VideoPlayer::title() const {
  if (currentIndex_ < 0 || currentIndex_ >= static_cast<int>(playlist_.size())) return {};
  return playlist_[static_cast<std::size_t>(currentIndex_)].title;
}

QString VideoPlayer::currentPath() const {
  if (currentIndex_ < 0 || currentIndex_ >= static_cast<int>(playlist_.size())) return {};
  return playlist_[static_cast<std::size_t>(currentIndex_)].path;
}

QString VideoPlayer::currentItemId() const {
  if (currentIndex_ < 0 || currentIndex_ >= static_cast<int>(playlist_.size())) return {};
  return playlist_[static_cast<std::size_t>(currentIndex_)].itemId;
}
