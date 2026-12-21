#include "NotificationCover.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QStandardPaths>

#include "rancha/music_tags.h"

QString notificationCoverPath(const QString& audioPath) {
  if (audioPath.isEmpty()) return {};
  const rancha::MusicCover cover = rancha::readMusicCover(audioPath.toStdString());
  if (cover.data.empty()) return {};
  QImage image = QImage::fromData(cover.data.data(), static_cast<int>(cover.data.size()));
  if (image.isNull()) return {};
  constexpr int kMaxSide = 512;
  if (image.width() > kMaxSide || image.height() > kMaxSide)
    image = image.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
  if (folder.isEmpty()) folder = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
  if (folder.isEmpty()) return {};
  folder += QStringLiteral("/rancha/notification-covers");
  QDir dir(folder);
  if (!dir.mkpath(QStringLiteral("."))) return {};
  const QByteArray bytes(reinterpret_cast<const char*>(cover.data.data()),
                         static_cast<qsizetype>(cover.data.size()));
  const QString stem = QStringLiteral("cover-") +
                       QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex().left(24));
  const bool png = image.hasAlphaChannel();
  const QString path = dir.filePath(stem + (png ? QStringLiteral(".png") : QStringLiteral(".jpg")));
  if (!QFileInfo::exists(path)) {
    if (!image.save(path, png ? "PNG" : "JPEG", 90)) return {};
    // Keep the newest few; notifications in the history may still point at the newer files.
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("cover-*.jpg"), QStringLiteral("cover-*.png")},
                                                  QDir::Files, QDir::Time);
    for (qsizetype i = 16; i < files.size(); ++i) QFile::remove(files[i].absoluteFilePath());
  }
  return path;
}
