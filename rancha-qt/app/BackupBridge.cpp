#include "BackupBridge.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QLocale>
#include <QProcess>

#include "SettingsAccess.h"
#include "rancha/data_paths.h"

namespace {
QString describeTime(std::int64_t ms) {
  return QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms), QLocale::ShortFormat);
}
}  // namespace

BackupBridge::BackupBridge(Hooks hooks, QObject* parent) : QObject(parent), hooks_(std::move(hooks)) {}

QString BackupBridge::backupsFolder() const {
  try {
    return QString::fromStdString((rancha::dataPaths().backups()).string());
  } catch (const std::exception&) {
    return {};
  }
}

QString BackupBridge::lastAutoBackupText() const {
  try {
    const auto last = rancha::lastAutoBackupTime(rancha::dataPaths().root);
    return last ? describeTime(*last) : QString();
  } catch (const std::exception&) {
    return {};
  }
}

QString BackupBridge::createBackup(const QString& destinationFolder) {
  if (!available()) return QStringLiteral("ERROR: The library is not open (this is the sample library), so there is nothing to back up.");
  try {
    const auto userData = rancha::dataPaths().root;
    const auto result = rancha::createBackup(hooks_.source(), userData, destinationFolder.toStdString(), rancha::kAppId,
                                              QDateTime::currentMSecsSinceEpoch());
    emit changed();
    return QStringLiteral("Backup saved to %1 (%2 items, %3 cover pictures).")
        .arg(QString::fromStdString(result.folder))
        .arg(result.items)
        .arg(result.covers);
  } catch (const std::exception& error) {
    return QStringLiteral("ERROR: The backup failed: %1").arg(QString::fromUtf8(error.what()));
  }
}

QVariantMap BackupBridge::validateRestoreCandidate(const QString& folder) {
  QVariantMap out;
  try {
    const auto info = rancha::validateBackup(folder.toStdString());
    out[QStringLiteral("ok")] = true;
    out[QStringLiteral("folder")] = QString::fromStdString(info.folder);
    out[QStringLiteral("items")] = info.items;
    if (info.createdAt) out[QStringLiteral("createdAt")] = describeTime(*info.createdAt);
    if (info.appVersion) out[QStringLiteral("appVersion")] = QString::fromStdString(*info.appVersion);
  } catch (const std::exception& error) {
    out[QStringLiteral("ok")] = false;
    out[QStringLiteral("error")] = QString::fromUtf8(error.what());
  }
  return out;
}

bool BackupBridge::stageRestore(const QString& folder) {
  try {
    const auto userData = rancha::dataPaths().root;
    rancha::stageRestore(userData, folder.toStdString());
    return true;
  } catch (const std::exception& error) {
    qWarning("Could not stage the restore: %s", error.what());
    return false;
  }
}

void BackupBridge::maybeRunAutoBackup() {
  if (!available()) return;
  auto* store = sharedSettingsStoreOrNull();
  if (!store || !store->get().autoBackup) return;
  try {
    const auto userData = rancha::dataPaths().root;
    rancha::runAutoBackup(hooks_.source(), userData, rancha::kAppId, QDateTime::currentMSecsSinceEpoch());
    emit changed();
  } catch (const std::exception& error) {
    qWarning("Automatic backup failed: %s", error.what());
  }
}
