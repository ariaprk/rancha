#include "AppInstall.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtGlobal>

#include <exception>
#include <string>

#include "Autostart.h"
#include "rancha/app_update.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/version.h"

#ifdef Q_OS_WIN
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace fs = std::filesystem;

namespace {

fs::path fsPath(const QString& path) {
  const QByteArray utf8 = path.toUtf8();
  return rancha::pathFromUtf8(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

QString linuxDataHome() {
  const QString xdg = qEnvironmentVariable("XDG_DATA_HOME");
  if (!xdg.isEmpty()) return QDir::cleanPath(xdg);
  return QDir::homePath() + QStringLiteral("/.local/share");
}

bool writeTextIfChanged(const QString& path, const QByteArray& contents, QString* error) {
  QFile existing(path);
  if (existing.open(QIODevice::ReadOnly)) {
    if (existing.readAll() == contents) return true;
    existing.close();
  }
  const QString folder = QFileInfo(path).absolutePath();
  if (!QDir().mkpath(folder)) {
    if (error) *error = QStringLiteral("Could not create folder %1").arg(folder);
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    if (error) *error = QStringLiteral("Could not write %1").arg(path);
    return false;
  }
  if (file.write(contents) != contents.size() || !file.commit()) {
    if (error) *error = QStringLiteral("Could not save %1").arg(path);
    return false;
  }
  return true;
}

bool copyResourceIfChanged(const QString& resource, const QString& target, QString* error) {
  QFile source(resource);
  if (!source.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("Missing bundled icon %1").arg(resource);
    return false;
  }
  const QByteArray bytes = source.readAll();
  if (bytes.isEmpty()) {
    if (error) *error = QStringLiteral("Empty bundled icon %1").arg(resource);
    return false;
  }
  return writeTextIfChanged(target, bytes, error);
}

QString backupMarkerPath(const QString& folder) {
  return QDir(folder).filePath(QStringLiteral("rancha-backup.json"));
}

bool writeLinuxBundleMarker(const QString& version, QString* error) {
  QJsonObject obj;
  obj.insert(QStringLiteral("version"), version);
  obj.insert(QStringLiteral("platform"), QStringLiteral("linux"));
  const QByteArray json = QJsonDocument(obj).toJson(QJsonDocument::Indented);
  return writeTextIfChanged(AppInstall::linuxBundleMarkerPath(), json, error);
}

}  // namespace

QString AppInstall::programPath() {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  const QString image = qEnvironmentVariable("APPIMAGE");
  if (!image.isEmpty() && QFileInfo::exists(image)) return QFileInfo(image).absoluteFilePath();
#endif
  return QCoreApplication::applicationFilePath();
}

bool AppInstall::launchDetached(const QString& program, const QString& workingDir) {
  QProcess process;
  process.setProgram(program);
  process.setArguments(QCoreApplication::arguments().mid(1));
  if (!workingDir.isEmpty()) process.setWorkingDirectory(workingDir);
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  // A new copy of Rancha (installed AppImage or restart) is a separate AppImage. The environment of
  // the currently running image would point it at this image's temporary mount; remove those
  // variables and their mount paths.
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.remove(QStringLiteral("APPIMAGE"));
  env.remove(QStringLiteral("APPDIR"));
  env.remove(QStringLiteral("OWD"));
  env.remove(QStringLiteral("APPIMAGE_EXTRACT_AND_RUN"));
  const QString appDir = qEnvironmentVariable("APPDIR");
  if (!appDir.isEmpty()) {
    const QChar separator = QLatin1Char(':');
    const QStringList pathKeys = {QStringLiteral("PATH"), QStringLiteral("LD_LIBRARY_PATH"),
                                  QStringLiteral("QT_PLUGIN_PATH"), QStringLiteral("QML2_IMPORT_PATH"),
                                  QStringLiteral("XDG_DATA_DIRS"), QStringLiteral("PYTHONPATH")};
    for (const QString& key : pathKeys) {
      if (!env.contains(key)) continue;
      QStringList kept;
      const QStringList entries = env.value(key).split(separator);
      for (const QString& entry : entries) {
        if (!entry.isEmpty() && !entry.startsWith(appDir)) kept << entry;
      }
      env.insert(key, kept.join(separator));
    }
  }
  process.setProcessEnvironment(env);
#endif
  return process.startDetached();
}

QString AppInstall::linuxInstallDir() {
  return linuxDataHome() + QStringLiteral("/rancha/app");
}

QString AppInstall::linuxInstalledPath() {
  return QDir(linuxInstallDir()).filePath(QStringLiteral("rancha.AppImage"));
}

QString AppInstall::linuxBundleMarkerPath() {
  return QDir(linuxInstallDir()).filePath(QStringLiteral("rancha-bundle.json"));
}

QString AppInstall::linuxBackupPath() {
  return linuxInstalledPath() + QStringLiteral(".backup");
}

bool AppInstall::isLinuxInstalledCopy() {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  const QString image = qEnvironmentVariable("APPIMAGE");
  if (image.isEmpty() || !QFileInfo(image).isFile()) return false;
  const QFileInfo running(image);
  const QFileInfo installed(linuxInstalledPath());
  if (installed.isFile() && !running.canonicalFilePath().isEmpty() &&
      running.canonicalFilePath() == installed.canonicalFilePath()) {
    return true;
  }
  return QDir::cleanPath(running.absoluteFilePath()) == QDir::cleanPath(installed.absoluteFilePath());
#else
  return false;
#endif
}

QString AppInstall::windowsInstallDir() {
  QString base = qEnvironmentVariable("LOCALAPPDATA");
  if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/AppData/Local");
  return QDir(base).filePath(QStringLiteral("Programs/Rancha"));
}

QString AppInstall::windowsBackupDir() {
  return windowsInstallDir() + QStringLiteral("-backup");
}

QString AppInstall::windowsInstalledExe() {
  return QDir(windowsInstallDir()).filePath(QStringLiteral("rancha.exe"));
}

QString AppInstall::windowsInstallStagingDir() {
  return windowsInstallDir() + QStringLiteral("-installing");
}

QString AppInstall::windowsShortcutPath() {
  QString programs = qEnvironmentVariable("APPDATA");
  if (!programs.isEmpty()) {
    programs += QStringLiteral("/Microsoft/Windows/Start Menu/Programs");
  } else {
    programs = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
  }
  if (programs.isEmpty()) return {};
  return QDir(programs).filePath(QStringLiteral("Rancha.lnk"));
}

QString AppInstall::linuxDesktopEntryPath() {
  return linuxDataHome() + QStringLiteral("/applications/rancha.desktop");
}

QStringList AppInstall::linuxIconPaths() {
  const QString dataHome = linuxDataHome();
  return {
      dataHome + QStringLiteral("/icons/hicolor/1024x1024/apps/rancha.png"),
      dataHome + QStringLiteral("/icons/hicolor/256x256/apps/rancha.png"),
  };
}

bool AppInstall::isBackupCopy() {
#ifdef Q_OS_WIN
  const QString exeDir = QDir::cleanPath(QFileInfo(QCoreApplication::applicationFilePath()).absolutePath());
  if (exeDir.compare(QDir::cleanPath(windowsBackupDir()), Qt::CaseInsensitive) == 0) return true;
  if (QFileInfo::exists(backupMarkerPath(exeDir))) return true;
  return false;
#else
  const QString path = programPath();
  return path.endsWith(QStringLiteral(".backup"), Qt::CaseInsensitive) ||
         QFileInfo(QCoreApplication::applicationFilePath()).fileName().endsWith(QStringLiteral(".backup"),
                                                                                 Qt::CaseInsensitive);
#endif
}

bool AppInstall::removeLinuxInstall(QString* error) {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  const QString target = linuxInstalledPath();
  const QString backup = linuxBackupPath();
  const QString temp = target + QStringLiteral(".rancha-new");
  std::string fsError;

  // Delete the installed AppImage first. If that fails (for example in a read-only folder),
  // keep everything else so the user can fix the folder and try again.
  if (!rancha::removePathRecursive(fsPath(target), &fsError)) {
    if (error) {
      *error = QStringLiteral("Could not remove %1: %2").arg(target, QString::fromStdString(fsError));
    }
    return false;
  }

  QStringList failed;
  auto removePath = [&failed](const QString& path) {
    if (path.isEmpty()) return;
    std::string removeError;
    if (!rancha::removePathRecursive(fsPath(path), &removeError)) failed << path;
  };
  removePath(backup);
  removePath(temp);
  removePath(linuxBundleMarkerPath());
  removePath(linuxDesktopEntryPath());
  for (const QString& icon : linuxIconPaths()) removePath(icon);
  try {
    const fs::path updates = rancha::dataPaths().updates();
    const std::u8string utf8 = updates.u8string();
    removePath(QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size())));
  } catch (const std::exception&) {
  }
  if (!Autostart::apply(false, false) && !Autostart::entryPath().isEmpty()) failed << Autostart::entryPath();
  QDir().rmdir(linuxInstallDir());  // only removes the folder when nothing besides our files was in it
  if (!failed.isEmpty()) {
    if (error) *error = QStringLiteral("Rancha was removed, but these leftovers could not be deleted: %1").arg(failed.join(", "));
    return false;
  }
  return true;
#else
  Q_UNUSED(error);
  return false;
#endif
}

QString AppInstall::readBundleVersion(const QString& markerPath) {
  QFile file(markerPath);
  if (!file.open(QIODevice::ReadOnly)) return {};
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  if (!doc.isObject()) return {};
  const QString version = doc.object().value(QStringLiteral("version")).toString();
  if (!rancha::isValidVersion(version.toStdString())) return {};
  return QString::fromStdString(rancha::normalizedVersion(version.toStdString()));
}

bool AppInstall::writeBackupMarker(const QString& folder, const QString& version, QString* error) {
  QJsonObject obj;
  obj.insert(QStringLiteral("backup"), true);
  obj.insert(QStringLiteral("note"), QStringLiteral("Previous Rancha version kept by the updater."));
  if (!version.isEmpty()) obj.insert(QStringLiteral("version"), version);
  const QByteArray json = QJsonDocument(obj).toJson(QJsonDocument::Indented);
  return writeTextIfChanged(backupMarkerPath(folder), json, error);
}

bool AppInstall::ensureWindowsShortcut(const QString& exePath, const QString& workDir, QString* error) {
#ifdef Q_OS_WIN
  if (!QFileInfo::exists(exePath)) {
    if (error) *error = QStringLiteral("The installed executable is missing");
    return false;
  }
  const QString linkPath = windowsShortcutPath();
  if (linkPath.isEmpty()) {
    if (error) *error = QStringLiteral("The Start Menu folder was not found");
    return false;
  }
  if (!QDir().mkpath(QFileInfo(linkPath).absolutePath())) {
    if (error) *error = QStringLiteral("Could not create the Start Menu folder");
    return false;
  }

  const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool shouldUninit = SUCCEEDED(init);
  if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
    if (error) *error = QStringLiteral("Could not initialize the shortcut API");
    return false;
  }
  IShellLinkW* link = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&link));
  if (FAILED(hr) || !link) {
    if (shouldUninit) CoUninitialize();
    if (error) *error = QStringLiteral("Could not create the Start Menu shortcut");
    return false;
  }

  const QString nativeExe = QDir::toNativeSeparators(exePath);
  const QString nativeWork = QDir::toNativeSeparators(workDir);
  const QString nativeLink = QDir::toNativeSeparators(linkPath);
  link->SetPath(reinterpret_cast<const wchar_t*>(nativeExe.utf16()));
  link->SetWorkingDirectory(reinterpret_cast<const wchar_t*>(nativeWork.utf16()));
  link->SetDescription(L"Rancha");
  link->SetIconLocation(reinterpret_cast<const wchar_t*>(nativeExe.utf16()), 0);

  IPersistFile* persist = nullptr;
  hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
  bool ok = false;
  if (SUCCEEDED(hr) && persist) {
    hr = persist->Save(reinterpret_cast<const wchar_t*>(nativeLink.utf16()), TRUE);
    ok = SUCCEEDED(hr);
    persist->Release();
  }
  link->Release();
  if (shouldUninit) CoUninitialize();
  if (!ok) {
    if (error) *error = QStringLiteral("Could not save the Start Menu shortcut");
    return false;
  }
  return true;
#else
  Q_UNUSED(exePath);
  Q_UNUSED(workDir);
  if (error) *error = QStringLiteral("Start Menu shortcuts are Windows only");
  return false;
#endif
}

bool AppInstall::ensureLinuxDesktopEntry(QString* error) {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  const QStringList icons = linuxIconPaths();
  if (icons.size() < 2) return false;
  if (!copyResourceIfChanged(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha-small.png"), icons[0], error)) {
    return false;
  }
  if (!copyResourceIfChanged(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha-256.png"), icons[1], error)) {
    return false;
  }
  const QString installed = linuxInstalledPath();
  const QString target = QFileInfo::exists(installed) ? installed : programPath();
  const QString exec = Autostart::desktopExecQuote(target);
  const QString contents = QStringLiteral(
      "[Desktop Entry]\n"
      "Type=Application\n"
      "Name=Rancha\n"
      "Comment=Games, comics and music in one place\n"
      "Exec=%1\n"
      "Icon=rancha\n"
      "Terminal=false\n"
      "Categories=Utility;\n"
      "StartupNotify=false\n"
      "StartupWMClass=rancha\n")
                               .arg(exec);
  return writeTextIfChanged(linuxDesktopEntryPath(), contents.toUtf8(), error);
#else
  if (error) *error = QStringLiteral("Desktop entries are Linux only");
  return false;
#endif
}

bool AppInstall::setupOnLaunch() {
#ifdef Q_OS_WIN
  const QString exePath = QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath();
  const QString exeDir = QFileInfo(exePath).absolutePath();
  if (isBackupCopy()) return false;

  const QString installDir = windowsInstallDir();
  const QString installedExe = windowsInstalledExe();
  const QString installedMarker = QDir(installDir).filePath(QStringLiteral("rancha-bundle.json"));
  const bool runningInstalled =
      QDir::cleanPath(exeDir).compare(QDir::cleanPath(installDir), Qt::CaseInsensitive) == 0;

  if (runningInstalled) {
    QString shortcutError;
    if (!ensureWindowsShortcut(installedExe, installDir, &shortcutError)) {
      qWarning("Rancha: %s", qPrintable(shortcutError));
    }
    return false;
  }

  const QString sourceMarker = QDir(exeDir).filePath(QStringLiteral("rancha-bundle.json"));
  if (!QFileInfo::exists(sourceMarker)) return false;  // A development/manual copy: leave it alone.

  // Never downgrade or reinstall over a same-or-newer installed version; just open what is installed.
  if (QFileInfo::exists(installedExe) && QFileInfo::exists(installedMarker)) {
    const QString installedVersion = readBundleVersion(installedMarker);
    const QString sourceVersion = readBundleVersion(sourceMarker);
    if (!installedVersion.isEmpty() &&
        (sourceVersion.isEmpty() || rancha::compareVersions(installedVersion.toStdString(),
                                                           sourceVersion.toStdString()) >= 0)) {
      QString ignored;
      ensureWindowsShortcut(installedExe, installDir, &ignored);
      if (launchDetached(installedExe, installDir)) return true;
      qWarning("Rancha: could not launch the installed copy at %s", qPrintable(installedExe));
      return false;
    }
  }

  // Copy the extracted release somewhere safe first, then swap it into place with a single backup.
  const QString stagingDir = installDir + QStringLiteral("-installing");
  std::string fsError;
  if (!rancha::removePathRecursive(fsPath(stagingDir), &fsError)) {
    qWarning("Rancha: could not clear the install staging folder: %s", fsError.c_str());
  }
  if (!rancha::copyDirectoryRecursive(fsPath(exeDir), fsPath(stagingDir), &fsError)) {
    qWarning("Rancha: could not prepare the installed copy: %s", fsError.c_str());
    rancha::removePathRecursive(fsPath(stagingDir));
    QString shortcutError;
    ensureWindowsShortcut(exePath, exeDir, &shortcutError);  // At least make the portable copy reachable.
    return false;
  }
  const bool hadInstalled = QFileInfo::exists(installedExe) || QFileInfo::exists(installDir);
  if (!rancha::replaceDirectoryWithBackup(fsPath(stagingDir), fsPath(installDir), fsPath(windowsBackupDir()),
                                          &fsError)) {
    qWarning("Rancha: could not install to %s: %s", qPrintable(installDir), fsError.c_str());
    rancha::removePathRecursive(fsPath(stagingDir));
    QString shortcutError;
    ensureWindowsShortcut(exePath, exeDir, &shortcutError);
    return false;
  }
  if (hadInstalled && QDir(windowsBackupDir()).exists()) {
    const QString oldVersion = readBundleVersion(QDir(windowsBackupDir()).filePath(QStringLiteral("rancha-bundle.json")));
    QString markerError;
    if (!writeBackupMarker(windowsBackupDir(), oldVersion, &markerError)) {
      qWarning("Rancha: %s", qPrintable(markerError));
    }
  }
  QString shortcutError;
  if (!ensureWindowsShortcut(installedExe, installDir, &shortcutError)) {
    qWarning("Rancha: %s", qPrintable(shortcutError));
  }
  if (launchDetached(installedExe, installDir)) return true;
  qWarning("Rancha: installed to %s but could not relaunch it", qPrintable(installDir));
  return false;
#else
  if (isBackupCopy()) return false;
  const QString image = qEnvironmentVariable("APPIMAGE");
  if (image.isEmpty() || !QFileInfo::exists(image)) return false;  // development build, not an AppImage
  const QString source = QFileInfo(image).absoluteFilePath();
  const QString installDir = linuxInstallDir();
  const QString installed = linuxInstalledPath();
  const QString marker = linuxBundleMarkerPath();
  const QString currentVersion = QString::fromLatin1(rancha::kVersion);

  if (isLinuxInstalledCopy()) {
    QString markerError;
    if (!writeLinuxBundleMarker(currentVersion, &markerError)) qWarning("Rancha: %s", qPrintable(markerError));
    QString error;
    if (!ensureLinuxDesktopEntry(&error)) qWarning("Rancha: %s", qPrintable(error));
    return false;
  }

  // Never downgrade or reinstall over a same-or-newer installed version; just open what is installed.
  if (QFileInfo::exists(installed) && QFileInfo::exists(marker)) {
    const QString installedVersion = readBundleVersion(marker);
    if (!installedVersion.isEmpty() &&
        (currentVersion.isEmpty() ||
         rancha::compareVersions(installedVersion.toStdString(), currentVersion.toStdString()) >= 0)) {
      QString error;
      if (!ensureLinuxDesktopEntry(&error)) qWarning("Rancha: %s", qPrintable(error));
      if (launchDetached(installed, installDir)) return true;
      qWarning("Rancha: could not launch the installed copy at %s", qPrintable(installed));
      return false;
    }
  }

  // Copy the downloaded AppImage into the user's data folder, keeping the previous installed copy
  // as the single backup, then start the installed copy. The downloaded AppImage can be deleted.
  std::string fsError;
  if (!rancha::replaceFileWithBackup(fsPath(source), fsPath(installed), fsPath(linuxBackupPath()), &fsError)) {
    qWarning("Rancha: could not install to %s: %s", qPrintable(installed), fsError.c_str());
    QString error;
    if (!ensureLinuxDesktopEntry(&error)) qWarning("Rancha: %s", qPrintable(error));  // fallback: launcher for the downloaded image
    return false;
  }
  QString markerError;
  if (!writeLinuxBundleMarker(currentVersion, &markerError)) qWarning("Rancha: %s", qPrintable(markerError));
  QString entryError;
  if (!ensureLinuxDesktopEntry(&entryError)) qWarning("Rancha: %s", qPrintable(entryError));
  if (launchDetached(installed, installDir)) return true;
  qWarning("Rancha: installed to %s but could not relaunch it", qPrintable(installed));
  return false;
#endif
}
