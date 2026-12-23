#include "AutoCoverProvider.h"

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QPainter>
#include <QPdfDocument>
#include <QSizeF>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <mutex>

#if RANCHA_HAVE_MPV
#include <clocale>
#include <mpv/client.h>
#endif

#include "rancha/cover_store.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/launch.h"
#include "rancha/page_source.h"

namespace {

constexpr int kMaxWidth = 600;  // the size encodeImage gives an automatic cover in the Electron app
constexpr int kMaxHeight = 900;
constexpr auto kBase64 = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;

bool isPdf(const std::string& path) {
  if (path.size() < 4) return false;
  std::string tail = path.substr(path.size() - 4);
  std::transform(tail.begin(), tail.end(), tail.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return tail == ".pdf";
}

// The first page of a PDF, drawn to fit 600 x 900.
QImage firstPdfPage(const std::string& path) {
  QPdfDocument doc;
  if (doc.load(QString::fromStdString(path)) != QPdfDocument::Error::None || doc.pageCount() < 1) return {};
  const QSizeF points = doc.pagePointSize(0);
  if (points.width() <= 0 || points.height() <= 0) return {};
  const double scale = std::min(kMaxWidth / points.width(), kMaxHeight / points.height());
  const QSize size(std::max(1, static_cast<int>(std::lround(points.width() * scale))),
                   std::max(1, static_cast<int>(std::lround(points.height() * scale))));
  QImage page = doc.render(0, size);
  if (page.isNull()) return {};
  // Pages without a background are transparent; a cover is drawn on white like a printed page.
  QImage flat(page.size(), QImage::Format_RGB32);
  flat.fill(Qt::white);
  QPainter(&flat).drawImage(0, 0, page);
  return flat;
}

// The first picture of a comic: a folder, a CBZ/ZIP or a CBR/RAR (or one chapter of it).
QImage firstComicPage(const std::string& target) {
  const auto source = rancha::openPageSource(target);  // throws when there are no pictures
  if (source->pageNames().empty()) return {};
  const std::vector<std::uint8_t> bytes = source->readPage(0);
  QImage image;
  image.loadFromData(bytes.data(), static_cast<int>(bytes.size()));
  if (image.isNull()) return {};
  if (image.width() > kMaxWidth || image.height() > kMaxHeight)
    image = image.scaled(kMaxWidth, kMaxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  return image.convertToFormat(QImage::Format_RGB32);  // JPEG has no transparency
}

#if RANCHA_HAVE_MPV
// One frame of the video, taken about 10 % into it, at full size. libmpv is opened without a video/audio output
// and paused; the raw screenshot gives the decoded frame as bgr0 (or rgb0). A single process-wide lock keeps two
// posters from opening libmpv at once (image loading runs on several threads).
QImage videoFrame(const std::string& path) {
  static std::mutex mpvMutex;
  std::lock_guard lock(mpvMutex);
  std::setlocale(LC_NUMERIC, "C");
  mpv_handle* handle = mpv_create();
  if (!handle) return {};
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
  if (mpv_initialize(handle) < 0) {
    mpv_terminate_destroy(handle);
    return {};
  }
  QImage image;
  const char* command[] = {"loadfile", path.c_str(), "replace", nullptr};
  bool loaded = false;
  if (mpv_command(handle, command) >= 0) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (std::chrono::steady_clock::now() < deadline) {
      mpv_event* event = mpv_wait_event(handle, 0.02);
      if (event->event_id == MPV_EVENT_SHUTDOWN) break;
      if (event->event_id == MPV_EVENT_FILE_LOADED) {
        loaded = true;
        break;
      }
      if (event->event_id == MPV_EVENT_END_FILE) {
        const auto* end = static_cast<mpv_event_end_file*>(event->data);
        if (end && end->reason == MPV_END_FILE_REASON_ERROR) break;
      }
    }
  }
  if (loaded) {
    double duration = 0.0;
    if (mpv_get_property(handle, "duration", MPV_FORMAT_DOUBLE, &duration) < 0 || duration <= 0.0) duration = 0.0;
    double target = duration > 0.0 ? std::clamp(duration * 0.10, 0.5, 10.0) : 1.0;
    if (duration > 0.0) target = std::min(target, std::max(0.0, duration - 0.25));
    while (mpv_wait_event(handle, 0.0)->event_id != MPV_EVENT_NONE) {
    }
    char timeText[64];
    std::snprintf(timeText, sizeof(timeText), "%.3f", target);
    const char* seek[] = {"seek", timeText, "absolute+exact", nullptr};
    bool ready = false;
    if (mpv_command(handle, seek) >= 0) {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
      while (std::chrono::steady_clock::now() < deadline) {
        mpv_event* event = mpv_wait_event(handle, 0.02);
        if (event->event_id == MPV_EVENT_SHUTDOWN || event->event_id == MPV_EVENT_END_FILE) break;
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
          ready = true;
          break;
        }
      }
    }
    if (ready) {
      mpv_node result;
      std::memset(&result, 0, sizeof(result));
      const char* shot[] = {"screenshot-raw", nullptr};
      if (mpv_command_ret(handle, shot, &result) >= 0 && result.format == MPV_FORMAT_NODE_MAP && result.u.list) {
        int width = 0, height = 0, stride = 0;
        const char* pixelFormat = "";
        const void* data = nullptr;
        std::size_t dataSize = 0;
        auto* list = result.u.list;
        for (int i = 0; i < list->num; ++i) {
          const mpv_node& value = list->values[i];
          const char* key = list->keys[i];
          if (!key) continue;
          if (std::strcmp(key, "w") == 0 && value.format == MPV_FORMAT_INT64) width = static_cast<int>(value.u.int64);
          else if (std::strcmp(key, "h") == 0 && value.format == MPV_FORMAT_INT64) height = static_cast<int>(value.u.int64);
          else if (std::strcmp(key, "stride") == 0 && value.format == MPV_FORMAT_INT64)
            stride = static_cast<int>(value.u.int64);
          else if (std::strcmp(key, "format") == 0 && value.format == MPV_FORMAT_STRING) pixelFormat = value.u.string;
          else if (std::strcmp(key, "data") == 0 && value.format == MPV_FORMAT_BYTE_ARRAY) {
            data = value.u.ba->data;
            dataSize = value.u.ba->size;
          }
        }
        if (width > 0 && height > 0 && stride >= width * 4 && data &&
            dataSize >= static_cast<std::size_t>(stride) * static_cast<std::size_t>(height)) {
          QImage::Format format = QImage::Format_Invalid;
          if (std::strcmp(pixelFormat, "bgr0") == 0) format = QImage::Format_RGB32;
          else if (std::strcmp(pixelFormat, "rgb0") == 0) format = QImage::Format_RGBX8888;
          if (format != QImage::Format_Invalid) {
            const QImage raw(static_cast<const uchar*>(data), width, height, stride, format);
            if (!raw.isNull()) image = raw.copy();  // the buffer belongs to libmpv: copy before freeing it
          }
        }
      }
      mpv_free_node_contents(&result);
    }
  }
  mpv_terminate_destroy(handle);
  return image;
}

// A 2:3 poster from one video frame: the frame fills the card darkened behind, and a sharp copy sits in the
// middle like a film still, so landscape videos do not leave empty bars at the top and bottom.
QImage videoPoster(const std::string& path) {
  const QImage frame = videoFrame(path);
  if (frame.isNull()) return {};
  QImage canvas(kMaxWidth, kMaxHeight, QImage::Format_RGB32);
  canvas.fill(QColor(8, 9, 12));
  const QImage background = frame.scaled(kMaxWidth, kMaxHeight, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
  const QImage foreground = frame.scaled(kMaxWidth, kMaxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  QPainter painter(&canvas);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  painter.drawImage(QPoint((kMaxWidth - background.width()) / 2, (kMaxHeight - background.height()) / 2), background);
  painter.fillRect(canvas.rect(), QColor(0, 0, 0, 118));
  painter.drawImage(QPoint((kMaxWidth - foreground.width()) / 2, (kMaxHeight - foreground.height()) / 2), foreground);
  painter.end();
  return canvas;
}
#else
QImage videoPoster(const std::string&) { return {}; }
#endif

std::unique_ptr<rancha::AutoCoverStore> openStore() {
  try {
    return std::make_unique<rancha::AutoCoverStore>(rancha::dataPaths().coverCache());
  } catch (const std::exception& error) {
    qWarning("Automatic covers are off: the cover cache folder could not be made: %s", error.what());
    return nullptr;
  }
}

}  // namespace

AutoCoverProvider::AutoCoverProvider() : QQuickImageProvider(QQuickImageProvider::Image), store_(openStore()) {}

QString AutoCoverProvider::urlFor(const rancha::Item& item) {
  if (!rancha::AutoCoverStore::wants(item)) return {};
  const auto name = rancha::autoCoverName(item.id, rancha::pathFromUtf8(rancha::splitChapterTarget(*item.target).path));
  if (!name) return {};  // the book is missing or unreadable
  const QByteArray target = QByteArray::fromStdString(*item.target).toBase64(kBase64);
  return QStringLiteral("image://rancha-autocover/%1/%2").arg(QString::fromStdString(*name), QString::fromLatin1(target));
}

int AutoCoverProvider::sweep(const std::vector<std::string>& itemIds) {
  const auto store = openStore();
  return store ? store->sweep(itemIds) : 0;
}

QImage AutoCoverProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
  Q_UNUSED(requestedSize)  // a cover is small already; QML scales it to the card
  QImage image;
  const qsizetype slash = id.indexOf(QLatin1Char('/'));
  if (store_ && slash > 0) {
    const std::string name = id.left(slash).toStdString();
    const auto decoded = QByteArray::fromBase64Encoding(id.mid(slash + 1).toLatin1(), kBase64);
    if (rancha::isAutoCoverName(name) && decoded) {
      if (const auto cached = store_->pathOf(name)) image.load(QString::fromStdString(rancha::utf8Of(*cached)));
      if (image.isNull()) image = make(name, decoded.decoded.toStdString());
    }
  }
  if (size) *size = image.size();
  return image;
}

QImage AutoCoverProvider::make(const std::string& name, const std::string& target) {
  {
    std::lock_guard lock(mutex_);
    if (failed_.count(name) != 0) return {};
  }
  QImage image;
  try {
    const std::string book = rancha::splitChapterTarget(target).path;
    if (rancha::detectKind(book) == rancha::ItemKind::Video)
      image = videoPoster(book);
    else
      image = isPdf(book) ? firstPdfPage(book) : firstComicPage(target);
  } catch (const std::exception&) {
    image = QImage();  // no pictures, a broken archive, an unreadable video...: the placeholder stays
  }
  QByteArray jpeg;
  if (!image.isNull()) {
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPEG", 85)) jpeg.clear();
  }
  if (image.isNull() || jpeg.isEmpty() || !store_->store(name, std::string_view(jpeg.constData(), jpeg.size()))) {
    std::lock_guard lock(mutex_);
    failed_.insert(name);
    if (image.isNull()) return {};
  }
  return image;  // shown even when storing failed; it is just made again next time
}
