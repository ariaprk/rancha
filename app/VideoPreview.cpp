#include "VideoPreview.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QMetaObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#if RANCHA_HAVE_MPV
#include <mpv/client.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

QString previewCacheDir() {
  QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.cache/rancha");
  const QString dir = QDir(base).filePath(QStringLiteral("previews"));
  QDir().mkpath(dir);
  return dir;
}

// Keeps the preview cache small: old thumbnails go after two weeks, and at most 400 files are kept.
void prunePreviewCache() {
  QDir dir(previewCacheDir());
  QFileInfoList files = dir.entryInfoList(QStringList{QStringLiteral("preview-*.jpg")},
                                          QDir::Files | QDir::NoSymLinks, QDir::Time);
  const QDateTime cutoff = QDateTime::currentDateTime().addDays(-14);
  for (int i = 0; i < files.size(); ++i) {
    const QFileInfo& info = files.at(i);
    if (i >= 400 || info.lastModified() < cutoff) dir.remove(info.fileName());
  }
}

QString previewKey(const QString& path) {
  const QFileInfo info(path);
  const QByteArray input = path.toUtf8() + '|' + QByteArray::number(info.size()) + '|' +
                           QByteArray::number(info.lastModified().toMSecsSinceEpoch());
  return QString::fromLatin1(QCryptographicHash::hash(input, QCryptographicHash::Sha1).toHex().left(16));
}

}  // namespace

class VideoPreview::Worker {
 public:
  explicit Worker(VideoPreview* owner) : owner_(owner), thread_([this] { run(); }) {}

  ~Worker() {
    stop();
    if (thread_.joinable()) thread_.join();
  }

  void request(const QString& path, double seconds) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      pendingPath_ = path;
      pendingSeconds_ = std::max(0.0, seconds);
      hasPending_ = true;
      ++requestSeq_;
    }
    cv_.notify_all();
  }

  void unload() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      hasPending_ = false;
      unloadPending_ = true;
      ++requestSeq_;
    }
    cv_.notify_all();
  }

  void stop() {
    stopping_.store(true);
    cv_.notify_all();
  }

 private:
  bool stopping() const { return stopping_.load(); }

  bool newerRequestPending() {
    std::lock_guard<std::mutex> lock(mutex_);
    return hasPending_;
  }

#if RANCHA_HAVE_MPV
  mpv_handle* createHandle() {
    // Locale is set to "C" once on the main thread in VideoPlayer::createHandle; do not call the
    // process-wide setlocale() from this worker thread.
    mpv_handle* handle = mpv_create();
    if (!handle) return nullptr;
    mpv_set_option_string(handle, "config", "no");
    mpv_set_option_string(handle, "vo", "null");
    mpv_set_option_string(handle, "ao", "null");
    mpv_set_option_string(handle, "hwdec", "no");
    mpv_set_option_string(handle, "pause", "yes");
    mpv_set_option_string(handle, "idle", "yes");
    mpv_set_option_string(handle, "terminal", "no");
    mpv_set_option_string(handle, "msg-level", "all=no");
    mpv_set_option_string(handle, "sub-auto", "no");
    mpv_set_option_string(handle, "sid", "no");
    mpv_set_option_string(handle, "aid", "no");
    const int rc = mpv_initialize(handle);
    if (rc < 0) {
      mpv_terminate_destroy(handle);
      return nullptr;
    }
    return handle;
  }

  bool loadFile(mpv_handle* handle, const QString& path) {
    const QByteArray utf8 = path.toUtf8();
    const char* command[] = {"loadfile", utf8.constData(), "replace", nullptr};
    if (mpv_command(handle, command) < 0) return false;
    const auto deadline = Clock::now() + std::chrono::seconds(8);
    while (!stopping() && Clock::now() < deadline) {
      mpv_event* event = mpv_wait_event(handle, 0.02);
      if (event->event_id == MPV_EVENT_SHUTDOWN) return false;
      if (event->event_id == MPV_EVENT_FILE_LOADED) return true;
      if (event->event_id == MPV_EVENT_END_FILE) {
        const auto* end = static_cast<mpv_event_end_file*>(event->data);
        if (end && end->reason == MPV_END_FILE_REASON_ERROR) return false;
      }
    }
    return false;
  }

  void drainEvents(mpv_handle* handle) {
    while (mpv_wait_event(handle, 0.0)->event_id != MPV_EVENT_NONE) {
    }
  }

  bool seekAndSave(mpv_handle* handle, double seconds, const QString& cachePath) {
    drainEvents(handle);
    char timeText[64];
    std::snprintf(timeText, sizeof(timeText), "%.3f", seconds);
    const char* seekCommand[] = {"seek", timeText, "absolute+exact", nullptr};
    if (mpv_command(handle, seekCommand) < 0) return false;

    const auto deadline = Clock::now() + std::chrono::seconds(3);
    bool ready = false;
    while (!stopping() && Clock::now() < deadline) {
      if (newerRequestPending()) return false;
      mpv_event* event = mpv_wait_event(handle, 0.01);
      if (event->event_id == MPV_EVENT_SHUTDOWN || event->event_id == MPV_EVENT_END_FILE) return false;
      if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
        ready = true;
        break;
      }
    }
    if (!ready || newerRequestPending()) return false;

    mpv_node result;
    std::memset(&result, 0, sizeof(result));
    const char* shotCommand[] = {"screenshot-raw", nullptr};
    const int rc = mpv_command_ret(handle, shotCommand, &result);
    if (rc < 0 || result.format != MPV_FORMAT_NODE_MAP || !result.u.list) {
      mpv_free_node_contents(&result);
      return false;
    }

    int width = 0, height = 0, stride = 0;
    QString pixelFormat;
    const void* data = nullptr;
    std::size_t dataSize = 0;
    auto* list = result.u.list;
    for (int i = 0; i < list->num; ++i) {
      const mpv_node& value = list->values[i];
      const char* key = list->keys[i];
      if (!key) continue;
      if (std::strcmp(key, "w") == 0 && value.format == MPV_FORMAT_INT64) width = static_cast<int>(value.u.int64);
      else if (std::strcmp(key, "h") == 0 && value.format == MPV_FORMAT_INT64) height = static_cast<int>(value.u.int64);
      else if (std::strcmp(key, "stride") == 0 && value.format == MPV_FORMAT_INT64) stride = static_cast<int>(value.u.int64);
      else if (std::strcmp(key, "format") == 0 && value.format == MPV_FORMAT_STRING)
        pixelFormat = QString::fromLatin1(value.u.string);
      else if (std::strcmp(key, "data") == 0 && value.format == MPV_FORMAT_BYTE_ARRAY) {
        data = value.u.ba->data;
        dataSize = value.u.ba->size;
      }
    }

    QImage raw;
    const QString fmt = pixelFormat.toLower();
    QImage::Format format = QImage::Format_Invalid;
    int bpp = 4;
    if (fmt == QLatin1String("bgr0")) format = QImage::Format_RGB32;
    else if (fmt == QLatin1String("rgb0")) format = QImage::Format_RGBX8888;
    else if (fmt == QLatin1String("rgba")) format = QImage::Format_RGBA8888;
    else if (fmt == QLatin1String("bgra")) format = QImage::Format_ARGB32;
    else if (fmt == QLatin1String("bgr24")) { format = QImage::Format_BGR888; bpp = 3; }
    else if (fmt == QLatin1String("rgb24")) { format = QImage::Format_RGB888; bpp = 3; }
    const int absStride = std::abs(stride);
    if (format != QImage::Format_Invalid && width > 0 && height > 0 && bpp > 0 &&
        absStride >= width * bpp && data &&
        dataSize >= static_cast<std::size_t>(absStride) * static_cast<std::size_t>(height)) {
      raw = QImage(width, height, format);
      if (!raw.isNull()) {
        const auto* base = static_cast<const uchar*>(data);
        const int rowBytes = width * bpp;
        for (int y = 0; y < height; ++y) {
          const uchar* src = stride > 0 ? base + static_cast<qint64>(y) * stride
                                        : base + static_cast<qint64>(height - 1 - y) * (-stride);
          std::memcpy(raw.scanLine(y), src, static_cast<std::size_t>(rowBytes));
        }
      }
    }
    QImage scaled;
    if (!raw.isNull()) scaled = raw.scaledToWidth(240, Qt::SmoothTransformation);
    mpv_free_node_contents(&result);
    if (scaled.isNull()) return false;

    QDir().mkpath(QFileInfo(cachePath).absolutePath());
    QSaveFile file(cachePath);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (!scaled.save(&file, "JPG", 80)) return false;
    return file.commit();
  }
#endif

  void emitReady(double seconds, const QString& cachePath) {
    const QString url = QUrl::fromLocalFile(cachePath).toString();
    QMetaObject::invokeMethod(
        owner_,
        [owner = owner_, seconds, url] {
          emit owner->ready(seconds, url);
        },
        Qt::QueuedConnection);
  }

  void run() {
#if RANCHA_HAVE_MPV
    prunePreviewCache();
    mpv_handle* handle = nullptr;
    QString loadedPath;
    while (!stopping()) {
      bool unloadNow = false;
      QString requestPath;
      double requestSeconds = 0.0;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        if (unloadPending_) {
          unloadPending_ = false;
          unloadNow = true;
        } else if (hasPending_) {
          requestPath = pendingPath_;
          requestSeconds = pendingSeconds_;
          hasPending_ = false;
        } else {
          cv_.wait_for(lock, Milliseconds(20), [this] {
            return stopping() || hasPending_ || unloadPending_;
          });
          continue;
        }
      }
      if (stopping()) break;
      if (unloadNow) {
        if (handle) {
          if (!loadedPath.isEmpty()) {
            const char* stopCommand[] = {"stop", nullptr};
            mpv_command(handle, stopCommand);
          }
          loadedPath.clear();
          drainEvents(handle);
        }
        continue;
      }
      if (requestPath.isEmpty()) continue;

      if (!handle) {
        handle = createHandle();
        if (!handle) continue;
      }
      if (loadedPath != requestPath) {
        if (!loadFile(handle, requestPath)) {
          loadedPath.clear();
          continue;
        }
        loadedPath = requestPath;
      }

      double targetSeconds = requestSeconds;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (hasPending_ && pendingPath_ == loadedPath) {
          targetSeconds = pendingSeconds_;
          hasPending_ = false;
        } else if (hasPending_) {
          // A different video was requested while we were preparing this one; skip ahead to it.
          continue;
        }
      }

      const int bucket = std::max(0, static_cast<int>(std::floor(targetSeconds)));
      const QString cachePath = QDir(previewCacheDir())
                                    .filePath(QStringLiteral("preview-%1-%2.jpg").arg(previewKey(loadedPath)).arg(bucket));
      if (QFileInfo::exists(cachePath)) {
        emitReady(static_cast<double>(bucket), cachePath);
        continue;
      }
      if (!seekAndSave(handle, targetSeconds, cachePath)) continue;
      if (newerRequestPending()) continue;
      emitReady(static_cast<double>(bucket), cachePath);
    }
    if (handle) mpv_terminate_destroy(handle);
#else
    while (!stopping()) {
      {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait_for(lock, Milliseconds(100), [this] { return stopping(); });
      }
      std::lock_guard<std::mutex> lock(mutex_);
      hasPending_ = false;
      unloadPending_ = false;
    }
#endif
  }

  VideoPreview* owner_ = nullptr;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::atomic<bool> stopping_{false};
  QString pendingPath_;
  double pendingSeconds_ = 0.0;
  bool hasPending_ = false;
  bool unloadPending_ = false;
  std::uint64_t requestSeq_ = 0;
  std::thread thread_;
};

VideoPreview::VideoPreview(QObject* parent) : QObject(parent), worker_(new Worker(this)) {}

VideoPreview::~VideoPreview() {
  delete worker_;
  worker_ = nullptr;
}

void VideoPreview::request(const QString& path, double seconds) {
  if (path.isEmpty() || !QFileInfo::exists(path)) return;
  if (worker_) worker_->request(path, seconds);
}

void VideoPreview::unload() {
  if (worker_) worker_->unload();
}
