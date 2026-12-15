#include "MusicCoverProvider.h"

#include <QImage>
#include <QUrl>

#include "rancha/music_tags.h"

MusicCoverProvider::MusicCoverProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage MusicCoverProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
  QString encoded = id;
  if (const qsizetype hash = encoded.indexOf(QLatin1Char('#')); hash >= 0) encoded.truncate(hash);
  const QString path = QUrl::fromPercentEncoding(encoded.toUtf8());
  QImage image;
  if (!path.isEmpty()) {
    const rancha::MusicCover cover = rancha::readMusicCover(path.toStdString());
    if (!cover.data.empty())
      image.loadFromData(reinterpret_cast<const uchar*>(cover.data.data()), static_cast<int>(cover.data.size()));
  }
  if (!image.isNull() && requestedSize.isValid() && (requestedSize.width() > 0 || requestedSize.height() > 0)) {
    const QSize want(requestedSize.width() > 0 ? requestedSize.width() : image.width(),
                     requestedSize.height() > 0 ? requestedSize.height() : image.height());
    if (image.width() > want.width() || image.height() > want.height())
      image = image.scaled(want, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  if (size) *size = image.size();
  return image;
}
