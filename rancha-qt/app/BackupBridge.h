#pragma once
// Settings > Backup (Q7): create a backup, validate/stage a restore, and report when the last
// automatic backup ran. Port of the Electron app's BackupPanel.tsx + the renderer side of backup.ts.
//
// Owned by LibraryModel (like FolderImport), because it needs the real ItemRepository
// (snapshotTo/countItems) — there is no library to back up when the sample data is shown.
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <optional>

#include "rancha/backup.h"

class BackupBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Owned by LibraryModel; use LibraryModel.backup")

  Q_PROPERTY(bool available READ available CONSTANT)  // false while showing the sample library
  Q_PROPERTY(QString backupsFolder READ backupsFolder NOTIFY changed)
  Q_PROPERTY(QString lastAutoBackupText READ lastAutoBackupText NOTIFY changed)

 public:
  struct Hooks {
    std::function<bool()> available;                       // the real library is open (not sample/stress data)
    std::function<rancha::BackupSource()> source;           // valid only while available() is true
    std::function<QString(const QString& relativePath)> coverUrl;  // unused here, kept for symmetry; may be empty
  };

  explicit BackupBridge(Hooks hooks, QObject* parent = nullptr);

  bool available() const { return hooks_.available && hooks_.available(); }
  QString backupsFolder() const;
  QString lastAutoBackupText() const;

  /// Writes a new backup into `destinationFolder` (already chosen by the user). Returns a status
  /// line for the UI ("Backup saved to ... (12 items, 4 cover pictures)."), or throws QString-wrapped
  /// std::runtime_error text on failure — callers should wrap this in try/catch from QML via a
  /// Q_INVOKABLE that never throws across the QML boundary (see createBackup below).
  Q_INVOKABLE QString createBackup(const QString& destinationFolder);

  /// Step 1 of a restore: checks the folder and returns a human-readable summary, or an error
  /// message starting with "ERROR: " (QML cannot catch C++ exceptions, so this never throws).
  Q_INVOKABLE QVariantMap validateRestoreCandidate(const QString& folder);

  /// Step 2: stages the backup; the app must be restarted by the caller right after this returns
  /// true (matches Electron: app.relaunch() + app.quit()).
  Q_INVOKABLE bool stageRestore(const QString& folder);

  /// Runs the automatic backup if one is due (called once at startup when Settings.autoBackup is on).
  Q_INVOKABLE void maybeRunAutoBackup();

 signals:
  void changed();

 private:
  Hooks hooks_;
};
