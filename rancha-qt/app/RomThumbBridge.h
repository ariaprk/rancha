#pragma once
// ROM covers (R10): a picture of one game (box art, title screen or in-game snap) from libretro-thumbnails, for a
// RetroArch item. The core picks the consoles (systemsOfCore), the ROM's file name picks the picture; the
// candidates are tried one by one until GitHub has one. Only raw.githubusercontent.com is ever asked, with the
// generic User-Agent "Rancha"; the picture lands in a temp file like OnlineArtBridge's.
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

#include "rancha/rom_thumbnails.h"

class RomThumbBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

 public:
  explicit RomThumbBridge(QObject* parent = nullptr);
  ~RomThumbBridge() override;

  // True when this core plays a console that libretro-thumbnails has.
  Q_INVOKABLE bool available(const QString& core) const;
  // Looks for `kind` ("boxart", "title", "snap") of this ROM; the answer comes in found() with the same ticket.
  Q_INVOKABLE int find(const QString& core, const QString& romPath, const QString& kind);

 signals:
  void found(int ticket, const QString& url, const QString& error);  // url = file:// of the temp picture

 private:
  struct Job;
  void tryNext(std::shared_ptr<Job> job);

  QNetworkAccessManager network_;
  int nextTicket_ = 0;
  QStringList tempPictures_;  // deleted when the app closes
};
