#include "UninstallBridge.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <exception>
#include <string>

#include "AppInstall.h"
#include "Autostart.h"
#include "TrayBridge.h"
#include "rancha/data_paths.h"

namespace fs = std::filesystem;

namespace {

QString updatesDir() {
  try {
    const fs::path path = rancha::dataPaths().updates();
    const std::u8string utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
  } catch (const std::exception& error) {
    qWarning("Could not find the update folder: %s", error.what());
    return {};
  }
}

QString dataRootPath() {
  try {
    const fs::path path = rancha::dataPaths().root;
    const std::u8string utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
  } catch (const std::exception&) {
    return {};
  }
}

bool isInstalledRelease() {
  if (AppInstall::isBackupCopy()) return false;
#ifdef Q_OS_WIN
  const QString exeDir = QDir::cleanPath(QFileInfo(QCoreApplication::applicationFilePath()).absolutePath());
  const QString installDir = QDir::cleanPath(AppInstall::windowsInstallDir());
  if (exeDir.compare(installDir, Qt::CaseInsensitive) != 0) return false;
  const QDir dir(installDir);
  return QFileInfo::exists(dir.filePath(QStringLiteral("rancha-bundle.json"))) &&
         QFileInfo::exists(dir.filePath(QStringLiteral("rancha-updater.exe")));
#else
  const QString image = qEnvironmentVariable("APPIMAGE");
  return !image.isEmpty() && QFileInfo(image).isFile();
#endif
}

}  // namespace

UninstallBridge::UninstallBridge(QObject* parent) : QObject(parent) {
  backupCopy_ = AppInstall::isBackupCopy();
  supported_ = isInstalledRelease();
#ifdef Q_OS_WIN
  installPath_ = AppInstall::windowsInstallDir();
  backupPath_ = AppInstall::windowsBackupDir();
#else
  installPath_ = AppInstall::programPath();
  backupPath_ = AppInstall::linuxBackupPath();
#endif
  dataPath_ = dataRootPath();
}

void UninstallBridge::resetError() {
  if (errorMessage_.isEmpty()) return;
  errorMessage_.clear();
  emit changed();
}

bool UninstallBridge::fail(const QString& message) {
  busy_ = false;
  errorMessage_ = message;
  emit changed();
  return false;
}

void UninstallBridge::quitApp() {
  if (TrayBridge* tray = TrayBridge::instance()) {
    tray->quitApp();
  } else {
    QCoreApplication::quit();
  }
}

bool UninstallBridge::uninstall() {
  if (!supported_ || busy_) return false;
  busy_ = true;
  errorMessage_.clear();
  emit changed();

#ifdef Q_OS_WIN
  const QString sourceHelper = QDir(AppInstall::windowsInstallDir()).filePath(QStringLiteral("rancha-updater.exe"));
  const QString tempHelper = QDir(QDir::tempPath())
                                 .filePath(QStringLiteral("rancha-uninstaller-%1-%2.exe")
                                               .arg(QCoreApplication::applicationPid())
                                               .arg(QDateTime::currentMSecsSinceEpoch()));
  QFile::remove(tempHelper);
  if (!QFile::copy(sourceHelper, tempHelper)) {
    return fail(QStringLiteral("Could not prepare the uninstaller helper."));
  }
  QStringList args;
  args << QStringLiteral("--uninstall") << QStringLiteral("--wait-pid") << QString::number(QCoreApplication::applicationPid())
       << QStringLiteral("--target") << AppInstall::windowsInstallDir() << QStringLiteral("--backup")
       << AppInstall::windowsBackupDir() << QStringLiteral("--staging") << AppInstall::windowsInstallStagingDir()
       << QStringLiteral("--shortcut") << AppInstall::windowsShortcutPath() << QStringLiteral("--updates")
       << updatesDir();
  if (!Autostart::apply(false, false)) qWarning("Rancha: could not remove the autostart entry");
  if (!QProcess::startDetached(tempHelper, args, QDir::tempPath())) {
    QFile::remove(tempHelper);
    return fail(QStringLiteral("Could not start the uninstaller. Please try again."));
  }
  quitApp();
  return true;
#else
  QString removeError;
  if (!AppInstall::removeLinuxInstall(&removeError)) {
    return fail(removeError.isEmpty() ? QStringLiteral("Could not remove Rancha.") : removeError);
  }
  busy_ = false;
  errorMessage_.clear();
  emit changed();
  quitApp();
  return true;
#endif
}
