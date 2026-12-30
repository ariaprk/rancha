#include "ReaderBridge.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPainter>
#include <QPdfDocument>
#include <QPointer>
#include <QRunnable>
#include <QSaveFile>
#include <QThread>
#include <QThreadPool>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "ReaderAccess.h"
#include "SettingsAccess.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/launch.h"
#include "rancha/pdf_math.h"
#include "rancha/reader_math.h"

namespace {

rancha::ReaderLayout layoutOf(const QString& value) {
  if (value == QLatin1String("double")) return rancha::ReaderLayout::Double;
  if (value == QLatin1String("scroll")) return rancha::ReaderLayout::Scroll;
  return rancha::ReaderLayout::Single;
}

QString defaultDirection() {
  if (auto* store = sharedSettingsStoreOrNull()) return QString::fromStdString(store->get().readerDirection);
  return QStringLiteral("ltr");
}

bool coverAloneSetting() {
  if (auto* store = sharedSettingsStoreOrNull()) return store->get().readerCoverAlone;
  return true;
}

QSize scaledToLongSide(const QSize& size, int longSide) {
  if (size.isEmpty()) return size;
  const double scale = rancha::scaleForLongSide(size.width(), size.height(), longSide);
  return QSize(std::max(1, qRound(size.width() * scale)), std::max(1, qRound(size.height() * scale)));
}

QString pdfErrorMessage(QPdfDocument::Error error) {
  switch (error) {
    case QPdfDocument::Error::IncorrectPassword:
      return QStringLiteral("This PDF is password-protected, which the built-in reader cannot open yet.");
    case QPdfDocument::Error::InvalidFileFormat:
      return QStringLiteral("This file is not a valid PDF (or is damaged).");
    case QPdfDocument::Error::FileNotFound:
      return QStringLiteral("This PDF file could not be found.");
    default:
      return QStringLiteral("This PDF could not be opened by the built-in reader.");
  }
}

bool isWideFromBytes(const std::vector<std::uint8_t>& bytes) {
  QBuffer buffer;
  buffer.setData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
  if (!buffer.open(QIODevice::ReadOnly)) return false;
  QImageReader reader(&buffer);
  const QSize size = reader.size();  // header only, the pixels are not decoded
  return size.isValid() && size.width() > size.height();
}

// Decodes an image directly at the requested size where the codec allows it (JPEG), instead of
// decoding a huge scan in full and shrinking it afterwards.
QImage decodeScaled(const std::vector<std::uint8_t>& bytes, const QSize& requested, bool thumb) {
  if (bytes.empty()) return {};
  QBuffer buffer;
  buffer.setData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
  if (!buffer.open(QIODevice::ReadOnly)) return {};
  QImageReader reader(&buffer);
  if (!reader.canRead()) return {};
  const QSize original = reader.size();
  QSize target;
  if (thumb) {
    if (original.isValid()) target = scaledToLongSide(original, 320);
  } else if (requested.width() > 0 && requested.height() > 0) {
    if (!original.isValid() || requested.width() < original.width() || requested.height() < original.height()) {
      target = original.isValid() ? original.scaled(requested, Qt::KeepAspectRatio) : requested;
    }
  } else if (requested.width() > 0) {
    if (!original.isValid() || requested.width() < original.width()) {
      target = original.isValid() ? QSize(requested.width(), std::max(1, qRound(original.height() * requested.width() / double(original.width()))))
                                  : QSize(requested.width(), 0);
    }
  }
  if (target.isValid() && target != original) reader.setScaledSize(target);
  QImage image = reader.read();
  if (image.isNull()) {
    image = QImage::fromData(bytes.data(), static_cast<int>(bytes.size()));
    if (image.isNull()) return {};
    if (thumb) image = image.scaled(scaledToLongSide(image.size(), 320), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    else if (requested.width() > 0 && requested.height() > 0) {
      if (requested.width() < image.width() || requested.height() < image.height())
        image = image.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else if (requested.width() > 0 && requested.width() < image.width()) {
      image = image.scaledToWidth(requested.width(), Qt::SmoothTransformation);
    }
    return image;
  }
  if (!thumb && target.isValid() && image.size() != target) {
    // Some codecs ignore setScaledSize; finish the resize here.
    const bool smaller = requested.width() > 0 && (image.width() > requested.width() || image.height() > requested.height());
    if (smaller) image = image.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  return image;
}

struct PreparedItem {
  bool ok = false;
  bool missing = false;
  QString path;
  QString message;
  rancha::Item item;
  rancha::ChapterTarget split;
};

PreparedItem prepareItem(const ReaderBridge::Hooks& hooks, const QString& itemId) {
  PreparedItem out;
  if (!hooks.item) {
    out.message = QStringLiteral("The library is not open, so this book cannot be read.");
    return out;
  }
  const auto item = hooks.item(itemId.toStdString());
  if (!item) {
    out.message = QStringLiteral("This item no longer exists.");
    return out;
  }
  if (item->kind != rancha::ItemKind::Readable) {
    out.message = QStringLiteral("This item is not a comic or a PDF.");
    return out;
  }
  if (!item->target || item->target->empty()) {
    out.message = QStringLiteral("“%1” has no location yet. Select it and press F2 to choose one.")
                      .arg(QString::fromStdString(item->name));
    return out;
  }
  out.item = *item;
  out.split = rancha::splitChapterTarget(*item->target);
  out.path = QString::fromStdString(out.split.path);
  if (!QFileInfo::exists(out.path)) {
    out.missing = true;
    return out;
  }
  out.ok = true;
  return out;
}

// The PDF thread: QPdfDocument is bound to the thread that creates and uses it, so every load and
// render happens here while the GUI and image-loader threads wait or submit work.
class PdfEngine {
 public:
  PdfEngine() {
    context_ = new QObject;
    context_->moveToThread(&thread_);
    thread_.setObjectName(QStringLiteral("rancha-pdf"));
    thread_.start();
  }
  ~PdfEngine() {
    if (!context_) return;
    if (thread_.isRunning()) {
      QMetaObject::invokeMethod(
          context_,
          [this] {
            delete doc_;
            doc_ = nullptr;
            delete context_;
            context_ = nullptr;
          },
          Qt::BlockingQueuedConnection);
      thread_.quit();
      thread_.wait();
    }
  }
  PdfEngine(const PdfEngine&) = delete;
  PdfEngine& operator=(const PdfEngine&) = delete;

  bool load(const QString& path, int& count, QString& error, std::vector<QSizeF>& sizes) {
    struct Result { bool ok = false; int count = 0; QString error; std::vector<QSizeF> sizes; };
    Result result = call([&] {
      Result r;
      delete doc_;
      doc_ = new QPdfDocument;
      const QPdfDocument::Error err = doc_->load(path);
      if (err != QPdfDocument::Error::None) {
        r.error = pdfErrorMessage(err);
        delete doc_;
        doc_ = nullptr;
        return r;
      }
      r.count = doc_->pageCount();
      if (r.count <= 0) {
        r.error = QStringLiteral("This PDF file is empty or cannot be read.");
        delete doc_;
        doc_ = nullptr;
        return r;
      }
      r.sizes.resize(static_cast<std::size_t>(r.count));
      for (int i = 0; i < r.count; ++i) r.sizes[static_cast<std::size_t>(i)] = doc_->pagePointSize(i);
      r.ok = true;
      return r;
    });
    count = result.count;
    error = result.error;
    sizes = std::move(result.sizes);
    return result.ok;
  }

  QImage render(int index, const QSize& target) {
    return call([&] { return renderDirect(index, target); });
  }

  // Only called from a lambda posted to the PDF thread.
  QImage renderDirect(int index, const QSize& target) {
    if (!doc_ || index < 0 || index >= doc_->pageCount()) return {};
    const QImage page = doc_->render(index, target);
    if (page.isNull()) return {};
    QImage flat(page.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    {
      QPainter painter(&flat);
      painter.drawImage(0, 0, page);
    }
    return flat;
  }

  void post(std::function<void()> fn) {
    if (!context_) return;
    QMetaObject::invokeMethod(context_, [fn = std::move(fn)]() mutable { fn(); }, Qt::QueuedConnection);
  }

 private:
  template <typename Fn>
  auto call(Fn&& fn) -> decltype(fn()) {
    using Result = decltype(fn());
    Result result{};
    if (!context_) return result;
    QMetaObject::invokeMethod(context_, [&] { result = fn(); }, Qt::BlockingQueuedConnection);
    return result;
  }

  QThread thread_;
  QObject* context_ = nullptr;
  QPdfDocument* doc_ = nullptr;  // lives on the PDF thread
};

class FunctionRunnable : public QRunnable {
 public:
  explicit FunctionRunnable(std::function<void()> fn) : fn_(std::move(fn)) {}
  void run() override {
    if (fn_) fn_();
  }

 private:
  std::function<void()> fn_;
};

}  // namespace

struct ReaderBridge::PdfWorker : PdfEngine {};

struct ReaderBridge::LoadResult {
  quint64 gen = 0;
  bool ok = false;
  bool pdf = false;
  QString error;
  int pdfCount = 0;
  std::vector<QSizeF> pdfSizes;
  std::shared_ptr<rancha::PageSource> source;
  std::vector<rancha::PageChapter> pageChapters;
  bool convert = false;
  std::vector<rancha::Chapter> convertChapters;
  QImage cover;
};

ReaderBridge::ReaderBridge(Hooks hooks, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), pdfWorker_(std::make_unique<PdfWorker>()) {
  pdfCache_.setMaxCost(160 * 1024 * 1024);
}

ReaderBridge::~ReaderBridge() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    generation_.fetch_add(1);
    if (dimsAlive_) dimsAlive_->store(false);
    loading_.store(false);
  }
  pdfWorker_.reset();
  // The image provider keeps a raw pointer to the one live bridge; never leave it dangling.
  if (activeReaderBridgeOrNull() == this) setActiveReaderBridge(nullptr);
}

bool ReaderBridge::active() const {
  if (loading_.load()) return true;
  std::lock_guard<std::mutex> lock(mutex_);
  return source_ != nullptr || pdfMode_.load();
}

QString ReaderBridge::itemId() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return itemId_;
}
QString ReaderBridge::title() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return title_;
}
QString ReaderBridge::format() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return format_;
}
int ReaderBridge::pageCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return pageCount_;
}
int ReaderBridge::startPage() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return startPage_;
}
QString ReaderBridge::direction() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return direction_;
}
QString ReaderBridge::error() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_;
}
QVariantList ReaderBridge::chapters() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return chapters_;
}
QVariantList ReaderBridge::bookmarks() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return bookmarks_;
}

void ReaderBridge::setDirection(const QString& value) {
  const QString next = value == QLatin1String("rtl") ? QStringLiteral("rtl") : QStringLiteral("ltr");
  if (next == direction_) return;
  direction_ = next;
  emit directionChanged();
}

void ReaderBridge::setError(const QString& text) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    error_ = text;
  }
  emit changed();
}

QVariantMap ReaderBridge::open(const QString& id) {
  const bool wasActive = active();
  reset();
  if (wasActive) emit changed();  // hide the old book while the new one is being opened
  QVariantMap out;
  const PreparedItem prepared = prepareItem(hooks_, id);
  if (prepared.missing) {
    out[QStringLiteral("status")] = QStringLiteral("missing");
    out[QStringLiteral("path")] = prepared.path;
    return out;
  }
  if (!prepared.ok) {
    out[QStringLiteral("status")] = QStringLiteral("failed");
    out[QStringLiteral("message")] = prepared.message;
    setError(prepared.message);
    return out;
  }
  const rancha::Item& item = prepared.item;
  const QString path = prepared.path;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    itemId_ = id;
    title_ = QString::fromStdString(item.name);
  }
  serial_.fetch_add(1);
  const quint64 gen = generation_.fetch_add(1) + 1;

  if (rancha::extensionOf(prepared.split.path) == "pdf") {
    int count = 0;
    QString message;
    std::vector<QSizeF> sizes;
    if (!pdfWorker_->load(path, count, message, sizes)) {
      out[QStringLiteral("status")] = QStringLiteral("failed");
      out[QStringLiteral("message")] = message;
      reset();
      setError(message);
      return out;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      pdfMode_ = true;
      pdfSizes_ = std::move(sizes);
      pageCount_ = count;
      format_ = QStringLiteral("pdf");
      wideCache_.clear();
      for (int i = 0; i < count && i < static_cast<int>(pdfSizes_.size()); ++i)
        wideCache_[i] = pdfSizes_[static_cast<std::size_t>(i)].width() > pdfSizes_[static_cast<std::size_t>(i)].height();
    }
  } else {
    std::shared_ptr<rancha::PageSource> source;
    try {
      source = std::shared_ptr<rancha::PageSource>(rancha::openPageSource(*item.target));
    } catch (const std::exception& error) {
      const QString message = QString::fromUtf8(error.what());
      out[QStringLiteral("status")] = QStringLiteral("failed");
      out[QStringLiteral("message")] = message;
      reset();
      setError(message);
      return out;
    }

    // A comic made of several folders becomes a collection with one item per chapter (as the
    // Electron app does in ipc.ts). The picture it was showing becomes the collection's cover.
    if (source->chapters().size() >= 2 && hooks_.convertToChapters) {
      std::optional<rancha::ReadingState> saved;
      if (hooks_.readingState) saved = hooks_.readingState(id.toStdString());
      const int resume = saved ? saved->page : 0;
      const std::string dir = saved && saved->direction == "rtl" ? "rtl" : (saved ? "ltr" : defaultDirection().toStdString());

      std::vector<rancha::Chapter> chapters;
      chapters.reserve(source->chapters().size());
      for (const auto& chapter : source->chapters()) {
        chapters.push_back(rancha::Chapter{chapter.name, rancha::joinChapterTarget(prepared.split.path, chapter.folder),
                                           chapter.start, chapter.count});
      }

      std::optional<std::string> keepCover;
      if (!item.coverFile && hooks_.saveCover && !source->pageNames().empty()) {
        try {
          const auto bytes = source->readPage(0);
          const QImage image = QImage::fromData(bytes.data(), static_cast<int>(bytes.size()));
          if (!image.isNull()) keepCover = hooks_.saveCover(image);
        } catch (const std::exception&) {
          // no cover is better than failing to open the book
        }
      }

      try {
        hooks_.convertToChapters(id.toStdString(), chapters, resume, dir, keepCover);
      } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        out[QStringLiteral("status")] = QStringLiteral("failed");
        out[QStringLiteral("message")] = message;
        reset();
        setError(message);
        return out;
      }
      if (hooks_.libraryChanged) hooks_.libraryChanged();
      out[QStringLiteral("status")] = QStringLiteral("chapters");
      out[QStringLiteral("id")] = id;
      reset();
      return out;
    }

    // Synchronous open computes page shapes here; the async path prefetches them in the background.
    std::map<int, bool> widths;
    const int total = static_cast<int>(source->pageNames().size());
    for (int i = 0; i < total; ++i) {
      try {
        widths[i] = isWideFromBytes(source->readHeader(static_cast<std::size_t>(i), 64 * 1024));
      } catch (const std::exception&) {
        widths[i] = false;
      }
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      source_ = source;
      pdfMode_ = false;
      pageCount_ = total;
      format_ = QStringLiteral("images");
      wideCache_ = std::move(widths);
      chapters_.clear();
      for (const auto& chapter : source->chapters()) {
        chapters_ << QVariantMap{{QStringLiteral("name"), QString::fromStdString(chapter.name)},
                                 {QStringLiteral("start"), chapter.start},
                                 {QStringLiteral("count"), chapter.count}};
      }
    }
  }

  std::optional<rancha::ReadingState> saved;
  if (hooks_.readingState) saved = hooks_.readingState(id.toStdString());
  {
    std::lock_guard<std::mutex> lock(mutex_);
    startPage_ = saved ? std::min(std::max(0, saved->page), std::max(0, pageCount_ - 1)) : 0;
    direction_ = saved && saved->direction == "rtl" ? QStringLiteral("rtl")
               : saved && saved->direction == "ltr" ? QStringLiteral("ltr")
                                                     : defaultDirection();
    if (direction_ != QLatin1String("ltr") && direction_ != QLatin1String("rtl")) direction_ = QStringLiteral("ltr");
  }
  (void)gen;
  loadBookmarks(id);

  out[QStringLiteral("status")] = QStringLiteral("reader");
  out[QStringLiteral("id")] = id;
  out[QStringLiteral("title")] = QString::fromStdString(item.name);
  out[QStringLiteral("format")] = format();
  out[QStringLiteral("pageCount")] = pageCount();
  out[QStringLiteral("startPage")] = startPage();
  out[QStringLiteral("direction")] = direction();
  emit changed();
  emit directionChanged();
  return out;
}

QVariantMap ReaderBridge::openAsync(const QString& id) {
  const bool wasActive = active();
  reset();
  if (wasActive) emit changed();
  QVariantMap out;
  const PreparedItem prepared = prepareItem(hooks_, id);
  if (prepared.missing) {
    out[QStringLiteral("status")] = QStringLiteral("missing");
    out[QStringLiteral("path")] = prepared.path;
    return out;
  }
  if (!prepared.ok) {
    out[QStringLiteral("status")] = QStringLiteral("failed");
    out[QStringLiteral("message")] = prepared.message;
    setError(prepared.message);
    return out;
  }
  const rancha::Item item = prepared.item;
  const QString path = prepared.path;
  const bool isPdf = rancha::extensionOf(prepared.split.path) == "pdf";
  {
    std::lock_guard<std::mutex> lock(mutex_);
    itemId_ = id;
    title_ = QString::fromStdString(item.name);
    format_.clear();
    pageCount_ = 0;
    startPage_ = 0;
    chapters_.clear();
  }
  serial_.fetch_add(1);
  loading_.store(true);
  const quint64 gen = generation_.fetch_add(1) + 1;

  auto result = std::make_shared<LoadResult>();
  result->gen = gen;
  auto self = QPointer<ReaderBridge>(this);
  PdfWorker* pdfWorker = pdfWorker_.get();
  const bool canConvert = static_cast<bool>(hooks_.convertToChapters);
  const bool wantCover = hooks_.saveCover && !item.coverFile;
  const std::string target = *item.target;
  const std::string splitPath = prepared.split.path;

  auto run = [result, self, pdfWorker, isPdf, path, target, splitPath, canConvert, wantCover]() mutable {
    if (isPdf) {
      result->pdf = true;
      result->ok = pdfWorker->load(path, result->pdfCount, result->error, result->pdfSizes);
      if (!result->ok) result->error = result->error.isEmpty() ? QStringLiteral("This PDF could not be opened.") : result->error;
    } else {
      try {
        std::shared_ptr<rancha::PageSource> source(rancha::openPageSource(target));
        if (source->chapters().size() >= 2 && canConvert) {
          result->convert = true;
          result->convertChapters.reserve(source->chapters().size());
          for (const auto& chapter : source->chapters()) {
            result->convertChapters.push_back(
                rancha::Chapter{chapter.name, rancha::joinChapterTarget(splitPath, chapter.folder), chapter.start, chapter.count});
          }
          if (wantCover && !source->pageNames().empty()) {
            try {
              const auto bytes = source->readPage(0);
              result->cover = QImage::fromData(bytes.data(), static_cast<int>(bytes.size()));
            } catch (const std::exception&) {
              // no cover is better than failing to open the book
            }
          }
        } else {
          result->source = source;
          result->pageChapters = source->chapters();
        }
        result->ok = true;
      } catch (const std::exception& error) {
        result->ok = false;
        result->error = QString::fromUtf8(error.what());
      }
    }
    if (!self) return;
    QMetaObject::invokeMethod(
        self.data(), [self, result] { if (self) self->finishOpen(result); }, Qt::QueuedConnection);
  };
  QThreadPool::globalInstance()->start(new FunctionRunnable(std::move(run)));

  out[QStringLiteral("status")] = QStringLiteral("reader");
  out[QStringLiteral("loading")] = true;
  out[QStringLiteral("id")] = id;
  out[QStringLiteral("title")] = QString::fromStdString(item.name);
  emit loadingChanged();
  emit changed();
  emit directionChanged();
  return out;
}

void ReaderBridge::finishOpen(std::shared_ptr<void> raw) {
  auto result = std::static_pointer_cast<LoadResult>(raw);
  if (!loading_.load() || result->gen != generation_.load()) return;

  if (!result->ok) {
    const QString message = result->error;
    loading_.store(false);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      error_ = message;
      format_.clear();
      pageCount_ = 0;
      source_.reset();
      pdfMode_ = false;
      pdfSizes_.clear();
    }
    emit loadingChanged();
    emit changed();
    emit openFailed(message);
    return;
  }

  if (result->pdf) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      source_.reset();
      pdfMode_ = true;
      pdfSizes_ = std::move(result->pdfSizes);
      pageCount_ = result->pdfCount;
      format_ = QStringLiteral("pdf");
      chapters_.clear();
      wideCache_.clear();
      for (int i = 0; i < pageCount_ && i < static_cast<int>(pdfSizes_.size()); ++i)
        wideCache_[i] = pdfSizes_[static_cast<std::size_t>(i)].width() > pdfSizes_[static_cast<std::size_t>(i)].height();
      pdfCache_.clear();
      pdfPending_.clear();
    }
  } else if (result->convert && hooks_.convertToChapters) {
    std::optional<rancha::ReadingState> saved;
    if (hooks_.readingState) saved = hooks_.readingState(itemId_.toStdString());
    const int resume = saved ? saved->page : 0;
    const std::string dir = saved && saved->direction == "rtl" ? "rtl" : (saved ? "ltr" : defaultDirection().toStdString());
    std::optional<std::string> keepCover;
    if (!result->cover.isNull() && hooks_.saveCover) keepCover = hooks_.saveCover(result->cover);
    const QString id = itemId_;
    const QString name = title_;
    try {
      hooks_.convertToChapters(id.toStdString(), result->convertChapters, resume, dir, keepCover);
    } catch (const std::exception& error) {
      const QString message = QString::fromUtf8(error.what());
      loading_.store(false);
      reset();
      setError(message);
      emit loadingChanged();
      emit openFailed(message);
      return;
    }
    if (hooks_.libraryChanged) hooks_.libraryChanged();
    loading_.store(false);
    reset();
    emit loadingChanged();
    emit changed();
    emit converted(id, name);
    return;
  } else {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      source_ = result->source;
      pdfMode_ = false;
      pdfSizes_.clear();
      pageCount_ = source_ ? static_cast<int>(source_->pageNames().size()) : 0;
      format_ = QStringLiteral("images");
      chapters_.clear();
      for (const auto& chapter : result->pageChapters) {
        chapters_ << QVariantMap{{QStringLiteral("name"), QString::fromStdString(chapter.name)},
                                 {QStringLiteral("start"), chapter.start},
                                 {QStringLiteral("count"), chapter.count}};
      }
    }
  }

  std::optional<rancha::ReadingState> saved;
  if (hooks_.readingState) saved = hooks_.readingState(itemId_.toStdString());
  {
    std::lock_guard<std::mutex> lock(mutex_);
    startPage_ = saved ? std::min(std::max(0, saved->page), std::max(0, pageCount_ - 1)) : 0;
    direction_ = saved && saved->direction == "rtl" ? QStringLiteral("rtl")
               : saved && saved->direction == "ltr" ? QStringLiteral("ltr")
                                                     : defaultDirection();
    if (direction_ != QLatin1String("ltr") && direction_ != QLatin1String("rtl")) direction_ = QStringLiteral("ltr");
  }
  loading_.store(false);
  // A request that arrived while the book was still opening was refused by the image provider.
  // Bumping the version changes every page URL once the book is ready, so QML asks again.
  renderVersion_.fetch_add(1);
  loadBookmarks(itemId_);
  emit loadingChanged();
  emit renderVersionChanged();
  emit changed();
  emit directionChanged();
  if (result->source) startDimensionPrefetch(result->source, result->gen);
}

void ReaderBridge::startDimensionPrefetch(const std::shared_ptr<rancha::PageSource>& source, quint64 generation) {
  auto alive = std::make_shared<std::atomic<bool>>(true);
  dimsAlive_ = alive;
  const int total = static_cast<int>(source->pageNames().size());
  auto self = QPointer<ReaderBridge>(this);
  auto run = [source, generation, total, alive, self] {
    std::map<int, bool> chunk;
    auto flush = [&] {
      if (chunk.empty()) return;
      auto batch = std::make_shared<std::map<int, bool>>(std::move(chunk));
      chunk.clear();
      if (!self) return;
      QMetaObject::invokeMethod(
          self.data(),
          [self, generation, batch] {
            if (!self || generation != self->generation_.load()) return;
            {
              std::lock_guard<std::mutex> lock(self->mutex_);
              for (const auto& [index, wide] : *batch) self->wideCache_[index] = wide;
            }
            self->dimensionsVersion_.fetch_add(1);
            emit self->dimensionsChanged();
          },
          Qt::QueuedConnection);
    };
    for (int i = 0; i < total; ++i) {
      if (!alive->load()) return;
      try {
        chunk[i] = isWideFromBytes(source->readHeader(static_cast<std::size_t>(i), 64 * 1024));
      } catch (const std::exception&) {
        chunk[i] = false;
      }
      if ((i & 63) == 63) flush();
    }
    flush();
  };
  QThreadPool::globalInstance()->start(new FunctionRunnable(std::move(run)));
}

void ReaderBridge::reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  generation_.fetch_add(1);
  if (dimsAlive_) dimsAlive_->store(false);
  source_.reset();
  pdfMode_ = false;
  pdfSizes_.clear();
  pdfCache_.clear();
  pdfPending_.clear();
  wideCache_.clear();
  chapters_.clear();
  bookmarks_.clear();
  itemId_.clear();
  title_.clear();
  format_.clear();
  error_.clear();
  pageCount_ = 0;
  startPage_ = 0;
  loading_.store(false);
}

void ReaderBridge::close() {
  const bool wasActive = active();
  reset();
  if (wasActive) {
    emit loadingChanged();
    emit changed();
    emit closed();
  }
}

void ReaderBridge::loadBookmarks(const QString& itemId) {
  QVariantList list;
  try {
    const QString path = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().readerBookmarks()));
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
      const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
      if (doc.isObject()) {
        const QJsonArray pages = doc.object().value(itemId).toArray();
        std::vector<int> values;
        for (const QJsonValue& value : pages)
          if (value.isDouble()) values.push_back(value.toInt());
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end()), values.end());
        for (int page : values)
          if (page >= 0 && (pageCount_ <= 0 || page < pageCount_)) list << page;
      }
    }
  } catch (const std::exception&) {
    // unreadable bookmarks file: start with none
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    bookmarks_ = list;
  }
  emit bookmarksChanged();
}

void ReaderBridge::saveBookmarks() {
  try {
    const QString path = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().readerBookmarks()));
    QJsonObject root;
    {
      QFile existing(path);
      if (existing.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(existing.readAll());
        if (doc.isObject()) root = doc.object();
      }
    }
    const QString id = itemId_;
    if (id.isEmpty()) return;
    QJsonArray pages;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (const QVariant& value : bookmarks_) pages.append(value.toInt());
    }
    if (pages.isEmpty()) root.remove(id);
    else root.insert(id, pages);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
  } catch (const std::exception&) {
    // saving a bookmark must never break reading
  }
}

void ReaderBridge::toggleBookmark(int page) {
  const int count = pageCount();
  if (itemId_.isEmpty() || count <= 0) return;
  const int clamped = std::min(std::max(0, page), count - 1);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const int at = bookmarks_.indexOf(clamped);
    if (at >= 0) bookmarks_.removeAt(at);
    else {
      bookmarks_ << clamped;
      std::sort(bookmarks_.begin(), bookmarks_.end(),
                [](const QVariant& a, const QVariant& b) { return a.toInt() < b.toInt(); });
    }
  }
  saveBookmarks();
  emit bookmarksChanged();
}

void ReaderBridge::clearBookmarks() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    bookmarks_.clear();
  }
  saveBookmarks();
  emit bookmarksChanged();
}

void ReaderBridge::saveState(int page, int pageCount) {
  const QString id = itemId();
  if (!hooks_.saveReadingState || id.isEmpty() || pageCount <= 0) return;
  rancha::ReadingState state;
  state.page = std::min(std::max(0, page), pageCount - 1);
  state.pageCount = pageCount;
  state.direction = direction().toStdString();
  hooks_.saveReadingState(id.toStdString(), state);
}

QString ReaderBridge::pageUrl(int index) const {
  return QStringLiteral("image://rancha-pages/page/%1?s=%2").arg(index).arg(serial_.load());
}

QString ReaderBridge::thumbUrl(int index) const {
  return QStringLiteral("image://rancha-pages/thumb/%1?s=%2").arg(index).arg(serial_.load());
}

bool ReaderBridge::coverAlone() const { return coverAloneSetting(); }

int ReaderBridge::spreadStart(int page, const QString& layout) const {
  const bool alone = coverAlone();
  return rancha::spreadStart(page, layoutOf(layout), [this](int index) { return pageIsWide(index); }, alone);
}

QVariantList ReaderBridge::pagesInSpread(int start, int count, const QString& layout) const {
  QVariantList out;
  const bool alone = coverAlone();
  for (int page : rancha::pagesInSpread(start, count, layoutOf(layout), [this](int index) { return pageIsWide(index); }, alone))
    out << page;
  return out;
}

int ReaderBridge::nextStart(int start, int count, const QString& layout) const {
  const bool alone = coverAlone();
  return rancha::nextStart(start, count, layoutOf(layout), [this](int index) { return pageIsWide(index); }, alone);
}

int ReaderBridge::prevStart(int start, const QString& layout) const {
  const bool alone = coverAlone();
  return rancha::prevStart(start, layoutOf(layout), [this](int index) { return pageIsWide(index); }, alone);
}

bool ReaderBridge::pageIsWide(int index) const {
  std::shared_ptr<rancha::PageSource> source;
  bool pdf = false;
  QSizeF pdfSize;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto found = wideCache_.find(index); found != wideCache_.end()) return found->second;
    source = source_;
    pdf = pdfMode_.load();
    if (pdf && index >= 0 && index < static_cast<int>(pdfSizes_.size())) pdfSize = pdfSizes_[static_cast<std::size_t>(index)];
  }
  bool wide = false;
  if (source) {
    if (index >= 0 && index < static_cast<int>(source->pageNames().size())) {
      try {
        wide = isWideFromBytes(source->readHeader(static_cast<std::size_t>(index), 64 * 1024));
      } catch (const std::exception&) {
        // an unreadable page is not wide (the image provider reports the error itself)
      }
    }
  } else if (pdf) {
    wide = pdfSize.width() > pdfSize.height();
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    wideCache_[index] = wide;
  }
  return wide;
}

QString ReaderBridge::pageLabel(const QVariantList& shown, int count) const {
  std::vector<int> pages;
  pages.reserve(shown.size());
  for (const auto& value : shown) pages.push_back(value.toInt());
  return QString::fromStdString(rancha::pageLabel(pages, count));
}

int ReaderBridge::clampPage(int page, int count) const { return rancha::clampPage(page, count); }

QImage ReaderBridge::pageImage(int index, const QSize& requested, bool thumb) {
  std::shared_ptr<rancha::PageSource> source;
  bool pdf = false;
  QSizeF points;
  quint64 serial = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (loading_.load()) return {};
    source = source_;
    pdf = pdfMode_.load();
    serial = serial_.load();
    if (pdf && index >= 0 && index < static_cast<int>(pdfSizes_.size()))
      points = pdfSizes_[static_cast<std::size_t>(index)];
  }

  if (source) {
    if (index < 0 || index >= static_cast<int>(source->pageNames().size())) return {};
    std::vector<std::uint8_t> bytes;
    try {
      bytes = source->readPage(static_cast<std::size_t>(index));
    } catch (const std::exception&) {
      return {};
    }
    return decodeScaled(bytes, requested, thumb);
  }

  if (!pdf || !pdfWorker_) return {};
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index < 0 || index >= static_cast<int>(pdfSizes_.size())) return {};
  }
  if (points.width() <= 0 || points.height() <= 0) return {};
  QSize target;
  if (thumb) {
    const double scale = rancha::scaleForLongSide(points.width(), points.height(), 320);
    target = QSize(std::max(1, qRound(points.width() * scale)), std::max(1, qRound(points.height() * scale)));
  } else {
    const double boxWidth = requested.width() > 0 ? requested.width() : points.width() * 2;
    const double boxHeight = requested.height() > 0 ? requested.height() : boxWidth * points.height() / points.width();
    const double scale = rancha::renderScale(points.width(), points.height(), boxWidth, boxHeight, 16000000.0, 6.0);
    target = QSize(std::max(1, qRound(points.width() * scale)), std::max(1, qRound(points.height() * scale)));
  }
  const QString key = QStringLiteral("%1:%2:%3x%4").arg(serial).arg(index).arg(target.width()).arg(target.height());
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const QImage* cached = pdfCache_.object(key)) return *cached;
  }

  const qint64 pixels = qint64(target.width()) * qint64(target.height());
  if (!thumb && pixels > 1100000) {
    // Quick preview first; the full-resolution page is rendered in the background on the PDF
    // thread and cached, then renderVersionChanged asks QML to pick up the sharp copy.
    bool schedule = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!pdfPending_.contains(key)) {
        pdfPending_.insert(key);
        schedule = true;
      }
    }
    const double factor = std::sqrt(800000.0 / double(pixels));
    const QSize previewTarget(std::max(1, qRound(target.width() * factor)), std::max(1, qRound(target.height() * factor)));
    if (schedule) {
      auto self = QPointer<ReaderBridge>(this);
      PdfWorker* worker = pdfWorker_.get();
      worker->post([worker, self, index, target, key, serial] {
        const QImage full = worker->renderDirect(index, target);
        if (!self) return;
        QMetaObject::invokeMethod(
            self.data(),
            [self, key, serial, full] {
              if (!self) return;
              bool stored = false;
              if (!full.isNull()) {
                std::lock_guard<std::mutex> lock(self->mutex_);
                if (self->serial_.load() == serial) {
                  self->pdfCache_.insert(key, new QImage(full), qMax(1, static_cast<int>(full.sizeInBytes())));
                  stored = true;
                }
              }
              {
                std::lock_guard<std::mutex> lock(self->mutex_);
                self->pdfPending_.remove(key);
              }
              if (stored && self->serial_.load() == serial) {
                self->renderVersion_.fetch_add(1);
                emit self->renderVersionChanged();
              }
            },
            Qt::QueuedConnection);
      });
    }
    return pdfWorker_->render(index, previewTarget);
  }

  QImage image = pdfWorker_->render(index, target);
  if (!image.isNull()) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (serial_.load() == serial)
      pdfCache_.insert(key, new QImage(image), qMax(1, static_cast<int>(image.sizeInBytes())));
  }
  return image;
}
