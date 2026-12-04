#pragma once
// The "rancha-pages" image provider: QML asks for "image://rancha-pages/page/<n>" and gets one
// page of the open book from ReaderBridge. The URL never contains a file path. Registered once in
// main.cpp, before QML loads (see ReaderAccess.h for how it reaches the one live bridge).
#include <QQuickImageProvider>

class PageImageProvider : public QQuickImageProvider {
 public:
  PageImageProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
