#pragma once
// Removes an installed release of Rancha without touching the user's data. On Linux the AppImage,
// its backup, the desktop entry/icons, autostart entry and update workspace are deleted; on Windows
// a small helper waits for Rancha to close and then removes the installed folder, its backup, the
// Start Menu shortcut, autostart entry and update workspace. The config folder and the library
// folder (games, manga, music, videos, covers, saves, settings) are never touched.
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class UninstallBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool supported READ supported CONSTANT)
  Q_PROPERTY(bool backupCopy READ backupCopy CONSTANT)
  Q_PROPERTY(QString installPath READ installPath CONSTANT)
  Q_PROPERTY(QString backupPath READ backupPath CONSTANT)
  Q_PROPERTY(QString dataPath READ dataPath CONSTANT)
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)

 public:
  explicit UninstallBridge(QObject* parent = nullptr);

  bool supported() const { return supported_; }
  bool backupCopy() const { return backupCopy_; }
  QString installPath() const { return installPath_; }
  QString backupPath() const { return backupPath_; }
  QString dataPath() const { return dataPath_; }
  bool busy() const { return busy_; }
  QString errorMessage() const { return errorMessage_; }

  Q_INVOKABLE void resetError();
  // Removes the installed app and asks the app to quit. Returns false and fills errorMessage when
  // nothing could be removed; user data is kept in every case.
  Q_INVOKABLE bool uninstall();

 signals:
  void changed();

 private:
  bool fail(const QString& message);
  void quitApp();

  bool supported_ = false;
  bool backupCopy_ = false;
  bool busy_ = false;
  QString installPath_;
  QString backupPath_;
  QString dataPath_;
  QString errorMessage_;
};
