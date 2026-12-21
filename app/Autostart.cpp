#include "Autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace {

// The program a login should start: an AppImage starts the image itself, not its temporary mounted copy.
QString programPath() {
#ifdef Q_OS_WIN
  return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
#else
  const QString image = qEnvironmentVariable("APPIMAGE");
  if (!image.isEmpty() && QFileInfo::exists(image)) return image;
  return QCoreApplication::applicationFilePath();
#endif
}

#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
QString linuxEntryPath() {
  QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  if (config.isEmpty()) config = QDir::homePath() + QStringLiteral("/.config");
  return config + QStringLiteral("/autostart/rancha.desktop");
}
#endif

}  // namespace

namespace Autostart {

QString desktopExecQuote(const QString& program) {
  QString escaped;
  escaped.reserve(program.size() + 4);
  for (QChar c : program) {
    if (c == QLatin1Char('%')) escaped += QStringLiteral("%%");  // field codes start with %
    else if (c == QLatin1Char('"') || c == QLatin1Char('\\') || c == QLatin1Char('`') || c == QLatin1Char('$')) {
      escaped += QLatin1Char('\\');
      escaped += c;
    } else {
      escaped += c;
    }
  }
  return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString entryPath() {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  return linuxEntryPath();
#else
  return {};
#endif
}

bool apply(bool enabled, bool startMinimized) {
#ifdef Q_OS_WIN
  QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                QSettings::NativeFormat);
  const QString key = QStringLiteral("Rancha");
  if (enabled) {
    QString command = QLatin1Char('"') + programPath() + QLatin1Char('"');
    if (startMinimized) command += QStringLiteral(" --minimized");
    run.setValue(key, command);
  } else {
    run.remove(key);
  }
  run.sync();
  return run.status() == QSettings::NoError;
#elif defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  const QString path = linuxEntryPath();
  if (!enabled) {
    if (!QFileInfo::exists(path)) return true;
    if (QFile::remove(path)) return true;
    qWarning("Could not remove the autostart entry %s", qPrintable(path));
    return false;
  }
  const QString folder = QFileInfo(path).absolutePath();
  if (!QDir().mkpath(folder)) {
    qWarning("Could not make the autostart folder %s", qPrintable(folder));
    return false;
  }
  QString exec = desktopExecQuote(programPath());
  if (startMinimized) exec += QStringLiteral(" --minimized");
  const QString contents = QStringLiteral(
      "[Desktop Entry]\n"
      "Type=Application\n"
      "Name=Rancha\n"
      "Comment=Games, comics and music in one place\n"
      "Exec=%1\n"
      "Icon=rancha\n"
      "Terminal=false\n"
      "Categories=Game;AudioVideo;\n"
      "StartupNotify=false\n"
      "X-GNOME-Autostart-enabled=true\n")
      .arg(exec);
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
    qWarning("Could not write the autostart entry %s", qPrintable(path));
    return false;
  }
  file.write(contents.toUtf8());
  if (!file.commit()) {
    qWarning("Could not save the autostart entry %s", qPrintable(path));
    return false;
  }
  return true;
#else
  Q_UNUSED(enabled);
  Q_UNUSED(startMinimized);
  return false;
#endif
}

}  // namespace Autostart
