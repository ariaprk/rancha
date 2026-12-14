#pragma once
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <cstdint>
#include <filesystem>
#include <vector>

// Settings > Downloads: the unfinished downloads Rancha keeps so a download goes on from where it stopped
// (emulators, RetroArch, Wine/Proton). How much room they take, removing them all, and removing the
// old ones when the app starts (SettingsBridge.cleanOldDownloads).
class DownloadCacheBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(double bytes READ bytes NOTIFY changed)
  Q_PROPERTY(int files READ files NOTIFY changed)
  Q_PROPERTY(int oldDays READ oldDays CONSTANT)

 public:
  explicit DownloadCacheBridge(QObject* parent = nullptr);

  double bytes() const { return static_cast<double>(bytes_); }
  int files() const { return files_; }
  int oldDays() const;

  Q_INVOKABLE void refresh();
  Q_INVOKABLE double clear();     // all of them; gives the bytes removed
  Q_INVOKABLE double clearOld();  // only the ones not written for oldDays days

 signals:
  void changed();

 private:
  std::vector<std::filesystem::path> folders_;
  std::uint64_t bytes_ = 0;
  int files_ = 0;
};
