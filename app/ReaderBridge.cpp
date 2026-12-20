#include "ReaderBridge.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QPdfDocument>
#include <algorithm>
#include <stdexcept>

#include "SettingsAccess.h"
#include "ReaderAccess.h"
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

QSize scaledToLongSide(const QSize& size, int longSide) {
  if (size.isEmpty()) return size;
  const double scale = rancha::scaleForLongSide(size.width(), size.height(), longSide);
  return QSize(std::max(1, qRound(size.width() * scale)), std::max(1, qRound(size.height() * scale)));
}

}  // namespace

ReaderBridge::ReaderBridge(Hooks hooks, QObject* parent) : QObject(parent), hooks_(std::move(hooks)) {}

ReaderBridge::~ReaderBridge() {
  // The image provider keeps a raw pointer to the one live bridge; never leave it dangling.
  if (activeReaderBridgeOrNull() == this) setActiveReaderBridge(nullptr);
}

bool ReaderBridge::active() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return source_ != nullptr || pdf_ != nullptr;
}

void ReaderBridge::setDirection(const QString& value) {
  const QString next = value == QLatin1String("rtl") ? QStringLiteral("rtl") : QStringLiteral("ltr");
  if (next == direction_) return;
  direction_ = next;
  emit directionChanged();
}

void ReaderBridge::setError(const QString& text) {
  error_ = text;
  emit changed();
}

QVariantMap ReaderBridge::open(const QString& itemId) {
  const bool wasActive = active();
  reset();
  if (wasActive) emit changed();  // hide the old book while the new one is being opened
  QVariantMap out;
  if (!hooks_.item) {
    out[QStringLiteral("status")] = QStringLiteral("failed");
    out[QStringLiteral("message")] = QStringLiteral("The library is not open, so this book cannot be read.");
    setError(out.value(QStringLiteral("message")).toString());
    return out;
  }
  const auto item = hooks_.item(itemId.toStdString());
  if (!item) {
    out[QStringLiteral("status")] = QStringLiteral("failed");
    out[QStringLiteral("message")] = QStringLiteral("This item no longer exists.");
    setError(out.value(QStringLiteral("message")).toString());
    return out;
  }
  if (item->kind != rancha::ItemKind::Readable) {
    out[QStringLiteral("status")] = QStringLiteral("failed");
    out[QStringLiteral("message")] = QStringLiteral("This item is not a comic or a PDF.");
    setError(out.value(QStringLiteral("message")).toString());
    return out;
  }
  if (!item->target || item->target->empty()) {
    out[QStringLiteral("status")] = QStringLiteral("failed");
    out[QStringLiteral("message")] =
        QStringLiteral("“%1” has no location yet. Select it and press F2 to choose one.").arg(QString::fromStdString(item->name));
    setError(out.value(QStringLiteral("message")).toString());
    return out;
  }

  const rancha::ChapterTarget split = rancha::splitChapterTarget(*item->target);
  const QString path = QString::fromStdString(split.path);
  if (!QFileInfo::exists(path)) {
    out[QStringLiteral("status")] = QStringLiteral("missing");
    out[QStringLiteral("path")] = path;
    return out;
  }

  itemId_ = itemId;
  title_ = QString::fromStdString(item->name);
  serial_ += 1;

  if (rancha::extensionOf(split.path) == "pdf") {
    auto document = std::make_unique<QPdfDocument>();
    const QPdfDocument::Error error = document->load(path);
    if (error != QPdfDocument::Error::None) {
      QString message;
      switch (error) {
        case QPdfDocument::Error::IncorrectPassword:
          message = QStringLiteral("This PDF is password-protected, which the built-in reader cannot open yet.");
          break;
        case QPdfDocument::Error::InvalidFileFormat:
          message = QStringLiteral("This file is not a valid PDF (or is damaged).");
          break;
        case QPdfDocument::Error::FileNotFound:
          message = QStringLiteral("This PDF file could not be found.");
          break;
        default:
          message = QStringLiteral("This PDF could not be opened by the built-in reader.");
          break;
      }
      out[QStringLiteral("status")] = QStringLiteral("failed");
      out[QStringLiteral("message")] = message;
      reset();
      setError(message);
      return out;
    }
    const int count = document->pageCount();
    if (count <= 0) {
      const QString message = QStringLiteral("This PDF file is empty or cannot be read.");
      out[QStringLiteral("status")] = QStringLiteral("failed");
      out[QStringLiteral("message")] = message;
      reset();
      setError(message);
      return out;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      // Set the mode before the document becomes visible: the image provider must bounce PDF
      // rendering to this thread, never call it on a loader thread.
      pdfMode_ = true;
      pdf_ = std::move(document);
      pageCount_ = count;
      format_ = QStringLiteral("pdf");
    }
  } else {
    std::unique_ptr<rancha::PageSource> source;
    try {
      source = rancha::openPageSource(*item->target);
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
      if (hooks_.readingState) saved = hooks_.readingState(itemId.toStdString());
      const int resume = saved ? saved->page : 0;
      const std::string direction = saved && saved->direction == "rtl" ? "rtl" : (saved ? "ltr" : defaultDirection().toStdString());

      std::vector<rancha::Chapter> chapters;
      chapters.reserve(source->chapters().size());
      for (const auto& chapter : source->chapters()) {
        chapters.push_back(rancha::Chapter{chapter.name, rancha::joinChapterTarget(split.path, chapter.folder), chapter.start,
                                           chapter.count});
      }

      std::optional<std::string> keepCover;
      if (!item->coverFile && hooks_.saveCover && !source->pageNames().empty()) {
        try {
          const auto bytes = source->readPage(0);
          const QImage image = QImage::fromData(bytes.data(), static_cast<int>(bytes.size()));
          if (!image.isNull()) keepCover = hooks_.saveCover(image);
        } catch (const std::exception&) {
          // no cover is better than failing to open the book
        }
      }

      try {
        hooks_.convertToChapters(itemId.toStdString(), chapters, resume, direction, keepCover);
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
      out[QStringLiteral("id")] = itemId;
      reset();
      return out;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      source_ = std::move(source);
      pdfMode_ = false;
      pageCount_ = static_cast<int>(source_->pageNames().size());
      format_ = QStringLiteral("images");
    }
  }

  std::optional<rancha::ReadingState> saved;
  if (hooks_.readingState) saved = hooks_.readingState(itemId.toStdString());
  startPage_ = saved ? std::min(std::max(0, saved->page), std::max(0, pageCount_ - 1)) : 0;
  direction_ = saved && saved->direction == "rtl" ? QStringLiteral("rtl")
              : saved && saved->direction == "ltr" ? QStringLiteral("ltr")
                                                    : defaultDirection();
  if (direction_ != QLatin1String("ltr") && direction_ != QLatin1String("rtl")) direction_ = QStringLiteral("ltr");

  out[QStringLiteral("status")] = QStringLiteral("reader");
  out[QStringLiteral("id")] = itemId_;
  out[QStringLiteral("title")] = title_;
  out[QStringLiteral("format")] = format_;
  out[QStringLiteral("pageCount")] = pageCount_;
  out[QStringLiteral("startPage")] = startPage_;
  out[QStringLiteral("direction")] = direction_;
  emit changed();
  emit directionChanged();
  return out;
}

void ReaderBridge::reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  source_.reset();
  pdf_.reset();
  pdfMode_ = false;
  wideCache_.clear();
  itemId_.clear();
  title_.clear();
  format_.clear();
  error_.clear();
  pageCount_ = 0;
  startPage_ = 0;
}

void ReaderBridge::close() {
  const bool wasActive = active();
  reset();
  if (wasActive) {
    emit changed();
    emit closed();
  }
}

void ReaderBridge::saveState(int page, int pageCount) {
  if (!hooks_.saveReadingState || itemId_.isEmpty() || pageCount <= 0) return;
  rancha::ReadingState state;
  state.page = std::min(std::max(0, page), pageCount - 1);
  state.pageCount = pageCount;
  state.direction = direction_.toStdString();
  hooks_.saveReadingState(itemId_.toStdString(), state);
}

QString ReaderBridge::pageUrl(int index) const {
  return QStringLiteral("image://rancha-pages/page/%1?s=%2").arg(index).arg(serial_);
}

QString ReaderBridge::thumbUrl(int index) const {
  return QStringLiteral("image://rancha-pages/thumb/%1?s=%2").arg(index).arg(serial_);
}

int ReaderBridge::spreadStart(int page, const QString& layout) const {
  return rancha::spreadStart(page, layoutOf(layout), [this](int index) { return pageIsWide(index); });
}

QVariantList ReaderBridge::pagesInSpread(int start, int count, const QString& layout) const {
  QVariantList out;
  for (int page : rancha::pagesInSpread(start, count, layoutOf(layout), [this](int index) { return pageIsWide(index); }))
    out << page;
  return out;
}

int ReaderBridge::nextStart(int start, int count, const QString& layout) const {
  return rancha::nextStart(start, count, layoutOf(layout), [this](int index) { return pageIsWide(index); });
}

int ReaderBridge::prevStart(int start, const QString& layout) const {
  return rancha::prevStart(start, layoutOf(layout), [this](int index) { return pageIsWide(index); });
}

bool ReaderBridge::pageIsWide(int index) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (const auto found = wideCache_.find(index); found != wideCache_.end()) return found->second;
  bool wide = false;
  if (source_) {
    if (index >= 0 && index < static_cast<int>(source_->pageNames().size())) {
      try {
        const std::vector<std::uint8_t> bytes = source_->readPage(static_cast<std::size_t>(index));
        QBuffer buffer;
        buffer.setData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
        if (buffer.open(QIODevice::ReadOnly)) {
          QImageReader reader(&buffer);
          const QSize size = reader.size();  // header only, the pixels are not decoded
          wide = size.isValid() && size.width() > size.height();
        }
      } catch (const std::exception&) {
        // an unreadable page is not wide (the image provider reports the error itself)
      }
    }
  } else if (pdf_ && index >= 0 && index < pageCount_) {
    const QSizeF size = pdf_->pagePointSize(index);
    wide = size.width() > size.height();
  }
  wideCache_[index] = wide;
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
  std::lock_guard<std::mutex> lock(mutex_);
  if (source_) {
    if (index < 0 || index >= static_cast<int>(source_->pageNames().size())) return {};
    std::vector<std::uint8_t> bytes;
    try {
      bytes = source_->readPage(static_cast<std::size_t>(index));
    } catch (const std::exception&) {
      return {};
    }
    QImage image = QImage::fromData(bytes.data(), static_cast<int>(bytes.size()));
    if (image.isNull()) return {};
    if (thumb) {
      image = image.scaled(scaledToLongSide(image.size(), 320), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else if (requested.width() > 0 && requested.height() > 0) {
      if (requested.width() < image.width() || requested.height() < image.height())
        image = image.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else if (requested.width() > 0) {
      if (requested.width() < image.width()) image = image.scaledToWidth(requested.width(), Qt::SmoothTransformation);
    }
    return image;
  }

  if (pdf_) {
    if (index < 0 || index >= pdf_->pageCount()) return {};
    const QSizeF points = pdf_->pagePointSize(index);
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
    // render(page, size, options, format, background) only exists in newer Qt; Qt 6.8 has the
    // three-argument form, whose pages without a background come out transparent. Flatten onto
    // white like a printed page.
    const QImage page = pdf_->render(index, target);
    if (page.isNull()) return {};
    QImage flat(page.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    QPainter(&flat).drawImage(0, 0, page);
    return flat;
  }
  return {};
}
