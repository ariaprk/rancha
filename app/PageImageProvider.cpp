#include "PageImageProvider.h"

#include "ReaderAccess.h"
#include "ReaderBridge.h"

PageImageProvider::PageImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage PageImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
  ReaderBridge* bridge = activeReaderBridgeOrNull();
  if (!bridge) return {};

  // "page/12?s=3" or "thumb/12?s=3". The serial `s` names the book; a request left over from the
  // previous book must not show an old page (the bridge may already be loading another one).
  QString path = id;
  quint64 wantedSerial = 0;
  bool hasSerial = false;
  const qsizetype query = path.indexOf(QLatin1Char('?'));
  if (query >= 0) {
    const QStringList parts = path.mid(query + 1).split(QLatin1Char('&'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
      if (!part.startsWith(QLatin1String("s="))) continue;
      bool ok = false;
      const qulonglong value = part.mid(2).toULongLong(&ok);
      if (ok) {
        wantedSerial = static_cast<quint64>(value);
        hasSerial = true;
      }
    }
    path = path.left(query);
  }
  if (hasSerial && wantedSerial != bridge->serial()) return {};
  const bool thumb = path.startsWith(QLatin1String("thumb/"));
  const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
  bool ok = false;
  const int index = slash >= 0 ? path.mid(slash + 1).toInt(&ok) : -1;
  if (!ok || index < 0) return {};

  // Thread-safe now: comic pages decode on this loader thread and PDF pages render on the
  // bridge's own PDF thread, so neither blocks the GUI.
  QImage image = bridge->pageImage(index, requestedSize, thumb);
  if (size) *size = image.size();
  return image;
}
