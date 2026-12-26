#pragma once

#include <QColor>
#include <QImage>
#include <QHash>
#include <QMutex>
#include <QQuickImageProvider>

// The detailed Rancha illustration (assets/icons/rancha.png, transparent background) painted in the active
// accent gradient. QML asks for "image://rancha-icon/<fromHex>/<toHex>" (the accent's two stops, without '#').
// Only the blue drawing is recoloured: white paper, skin and transparency stay as they are, and the
// shading of the original artwork (dark ink lines, light fills, anti-aliased edges) is kept.
class RanchaIconProvider : public QQuickImageProvider {
 public:
  RanchaIconProvider();

  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

 private:
  QImage source();  // loads the bundled illustration once
  static QImage tinted(const QImage& source, const QColor& from, const QColor& to);

  QMutex mutex_;
  QImage source_;
  QHash<QString, QImage> cache_;
};
