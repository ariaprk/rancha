#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

// The icon of an emulator program, read from the program file itself (its .exe icon on Windows, the desktop icon
// on Linux when the system has one). QML asks for "image://rancha-exeicon/<url-encoded path>"; a program with no
// icon gives an empty image and EmulatorLogo then shows the profile's initials.
class ExeIconProvider : public QQuickImageProvider {
 public:
  ExeIconProvider();

  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

 private:
  QMutex mutex_;
  QHash<QString, QImage> cache_;
};
