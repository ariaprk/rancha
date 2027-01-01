#include "ExeIconProvider.h"

#include <QCoreApplication>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QIcon>
#include <QMutexLocker>
#include <QPixmap>
#include <QThread>
#include <QUrl>

ExeIconProvider::ExeIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage ExeIconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
  const QString path = QUrl::fromPercentEncoding(id.toUtf8());
  if (path.isEmpty()) return {};
  const QFileInfo info(path);
  if (!info.exists() || !info.isFile()) return {};
  const QString key = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());

  QImage image;
  {
    QMutexLocker lock(&mutex_);
    image = cache_.value(key);
  }
  if (image.isNull()) {
    // QFileIconProvider and QPixmap belong to the GUI thread; when the image loader asks from another thread, ask
    // the GUI thread for the icon and wait for it.
    auto read = [&] {
      QFileIconProvider provider;
      const QIcon icon = provider.icon(info);
      if (icon.isNull()) return QImage();
      QPixmap pixmap = icon.pixmap(QSize(256, 256));
      if (pixmap.isNull()) pixmap = icon.pixmap(64, 64);
      if (pixmap.isNull()) return QImage();
      return pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
    };
    if (QThread::currentThread() == QCoreApplication::instance()->thread()) {
      image = read();
    } else {
      QMetaObject::invokeMethod(QCoreApplication::instance(), [&] { image = read(); }, Qt::BlockingQueuedConnection);
    }
    if (image.isNull()) return {};
    QMutexLocker lock(&mutex_);
    if (cache_.size() > 64) cache_.clear();
    cache_.insert(key, image);
  }
  QSize target = image.size();
  if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0) {
    target = image.size().scaled(requestedSize, Qt::KeepAspectRatio);
    if (target.width() != image.width() || target.height() != image.height())
      image = image.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  if (size) *size = image.size();
  return image;
}
