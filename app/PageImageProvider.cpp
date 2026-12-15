#include "PageImageProvider.h"

#include <QMetaObject>
#include <QThread>

#include "ReaderAccess.h"
#include "ReaderBridge.h"

PageImageProvider::PageImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage PageImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
  ReaderBridge* bridge = activeReaderBridgeOrNull();
  if (!bridge) return {};

  // "page/12?s=3" or "thumb/12?s=3". The query string only keeps QML's picture cache from
  // showing the previous book's page; the number is what matters.
  QString path = id;
  const qsizetype query = path.indexOf(QLatin1Char('?'));
  if (query >= 0) path = path.left(query);
  const bool thumb = path.startsWith(QLatin1String("thumb/"));
  const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
  bool ok = false;
  const int index = slash >= 0 ? path.mid(slash + 1).toInt(&ok) : -1;
  if (!ok || index < 0) return {};

  QImage image;
  if (bridge->pdfMode() && QThread::currentThread() != bridge->thread()) {
    // QPdfDocument belongs to the thread that opened it: hand the work back there.
    QMetaObject::invokeMethod(
        bridge,
        [bridge, index, requestedSize, thumb, &image] {
          image = bridge->pageImage(index, requestedSize, thumb);
        },
        Qt::BlockingQueuedConnection);
  } else {
    image = bridge->pageImage(index, requestedSize, thumb);
  }

  if (size) *size = image.size();
  return image;
}
