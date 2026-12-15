#include "BiosFolders.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "rancha/data_paths.h"

namespace ranchabios {

namespace {

std::string utf8(const QString& text) { return text.toStdString(); }
QString qt(const std::string& text) { return QString::fromStdString(text); }

}  // namespace

QString root() {
  return QDir::cleanPath(QString::fromStdU16String(rancha::dataPaths().bios().u16string()));
}

QString consoleFolder(const QString& system) { return qt(rancha::consoleBiosFolder(utf8(root()), utf8(system))); }

rancha::BiosPlaces places(const QString& exe) {
  rancha::BiosPlaces out;
  out.home = utf8(QDir::homePath());
#ifdef Q_OS_WIN
  Q_UNUSED(exe);
  out.windows = true;
  out.documents = utf8(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
  out.localAppData = utf8(QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA")));
#else
  // A Windows program through Wine: its Documents is inside the Wine prefix, so only portable folders are known.
  out.windows = exe.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive);
  out.xdgData = utf8(qEnvironmentVariable("XDG_DATA_HOME"));
  out.xdgConfig = utf8(qEnvironmentVariable("XDG_CONFIG_HOME"));
#endif
  out.exists = [](const std::string& path) { return QFileInfo::exists(qt(path)); };
  out.readText = [](const std::string& path) -> std::string {
    QFile file(qt(path));
    if (file.size() > 4LL * 1024 * 1024 || !file.open(QIODevice::ReadOnly)) return {};  // a config file is small
    return file.readAll().toStdString();
  };
  return out;
}

rancha::ListFolder listFiles() {
  return [](const std::string& path) -> std::optional<std::vector<std::string>> {
    const QDir dir(qt(path));
    if (!dir.exists()) return std::nullopt;
    std::vector<std::string> names;
    for (const QString& name : dir.entryList(QDir::Files | QDir::Hidden)) names.push_back(utf8(name));
    return names;
  };
}

int copyBeforeStart(const rancha::EmulatorProfile& profile) {
  const auto plan =
      rancha::biosLaunchPlan(profile, utf8(root()), places(QDir::fromNativeSeparators(qt(profile.exe))), listFiles());
  int copied = 0;
  for (const auto& copy : plan) {
    const QString target = QDir::fromNativeSeparators(qt(copy.target));
    if (QFileInfo::exists(target)) continue;  // never replaced
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (QFile::copy(qt(copy.source), target)) {
      ++copied;
    } else {
      qWarning("Could not copy the BIOS file %s to %s", copy.source.c_str(), copy.target.c_str());
    }
  }
  return copied;
}

}  // namespace ranchabios
