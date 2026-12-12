#include "AutoCoverProvider.h"

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QPainter>
#include <QPdfDocument>
#include <QSizeF>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>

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
    image = isPdf(book) ? firstPdfPage(book) : firstComicPage(target);
  } catch (const std::exception&) {
    image = QImage();  // no pictures, a broken archive...: the placeholder stays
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
