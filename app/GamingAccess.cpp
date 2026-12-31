#include "GamingAccess.h"

#include <QDebug>
#include <QDir>
#include <QProcess>
#include <QFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <optional>
#include <algorithm>
#include <cctype>
#include <mutex>

#include <memory>

#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"

rancha::GamingStore* sharedGamingStoreOrNull() {
  static std::unique_ptr<rancha::GamingStore> store = [] {
    try {
      return std::make_unique<rancha::GamingStore>(rancha::dataPaths().gaming());
    } catch (const std::exception& error) {
      qWarning("Could not open the gaming settings, using the defaults: %s", error.what());
      return std::unique_ptr<rancha::GamingStore>();
    }
  }();
  return store.get();
}

rancha::WineHost currentWineHost() {
  const auto env = [](const char* name) { return qEnvironmentVariable(name).toStdString(); };
  rancha::WineHost host = rancha::wineHost(QDir::homePath().toStdString(), env("XDG_DATA_HOME"),
                                           env("XDG_CONFIG_HOME"), env("STEAM_EXTRA_COMPAT_TOOLS_PATHS"));
  try {
    const auto data = rancha::dataPaths();
    host.toolsFolder = rancha::utf8Of(data.tools());
    host.prefixesFolder = rancha::utf8Of(data.prefixes());
  } catch (const std::exception&) {
  }
  return host;
}

std::vector<rancha::WineBuild> installedWineBuilds(const rancha::WineHost& host, const rancha::GamingSettings& gaming,
                                                   const rancha::WineFs& fs) {
  std::vector<rancha::WineBuild> found =
      rancha::scanWineBuilds(rancha::linuxScanRoots(host, gaming.showValveProton, gaming.customBuilds), fs);
  const QString wine = QStandardPaths::findExecutable(QStringLiteral("wine"));
  if (!wine.isEmpty()) {
    QProcess version;
    version.start(wine, {QStringLiteral("--version")});
    if (version.waitForFinished(5000)) {
      const std::string server = QStandardPaths::findExecutable(QStringLiteral("wineserver")).toStdString();
      if (auto system = rancha::systemWineBuild(wine.toStdString(), version.readAllStandardOutput().toStdString(),
                                                server, fs)) {
        found.push_back(*system);
      }
    } else {
      version.kill();
      version.waitForFinished(1000);
    }
  }
  return rancha::finalizeWineBuilds(std::move(found), fs);
}

std::string installedUmuRun(const rancha::WineHost& host, const rancha::WineFs& fs) {
  return rancha::findUmuRun(QStandardPaths::findExecutable(QStringLiteral("umu-run")).toStdString(), host, fs);
}

rancha::WrapperTools installedWrapperTools() {
  rancha::WrapperTools tools;
#ifdef Q_OS_LINUX
  const auto find = [](const char* name) { return QStandardPaths::findExecutable(QString::fromLatin1(name)).toStdString(); };
  tools.gamescope = find("gamescope");
  tools.mangohud = find("mangohud");
  tools.gamemode = find("gamemoderun");
#endif
  return tools;
}

namespace {

// At most 1 MiB of a text file; "" when it can't be read.
std::string readSmallText(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return file.read(1 << 20).toStdString();
}

// A tool's output (stdout and stderr), at most 1 MiB; "" when it isn't there or takes more than 3 seconds.
std::string runSmallText(const QString& program, const QStringList& args) {
  if (program.isEmpty()) return {};
  QProcess process;
  process.setProcessChannelMode(QProcess::MergedChannels);
  process.start(program, args);
  if (!process.waitForFinished(3000)) {
    process.kill();
    process.waitForFinished(500);
    return {};
  }
  return process.readAll().left(1 << 20).toStdString();
}

// The first line of `name --version`; "" when the tool isn't on PATH, "installed" when it prints nothing.
std::string toolVersion(const char* name) {
  const QString path = QStandardPaths::findExecutable(QString::fromLatin1(name));
  if (path.isEmpty()) return {};
  const std::string line = rancha::versionLine(runSmallText(path, {QStringLiteral("--version")}));
  return line.empty() ? std::string("installed") : line;
}

}  // namespace

rancha::SystemInfo currentSystemInfo(bool refresh) {
  static std::mutex mutex;
  static std::optional<rancha::SystemInfo> cached;
  const std::lock_guard<std::mutex> lock(mutex);
  if (cached && !refresh) return *cached;

  rancha::SystemInfo info;
  info.kernel = QSysInfo::kernelVersion().toStdString();
#ifdef Q_OS_LINUX
  info.os = rancha::osFromOsRelease(readSmallText(QStringLiteral("/etc/os-release")));
  const std::string cpuinfo = readSmallText(QStringLiteral("/proc/cpuinfo"));
  info.cpu = rancha::cpuFromCpuinfo(cpuinfo);
  info.cpuThreads = rancha::threadsFromCpuinfo(cpuinfo);
  info.ramMb = rancha::ramMbFromMeminfo(readSmallText(QStringLiteral("/proc/meminfo")));
  const std::string vulkan =
      runSmallText(QStandardPaths::findExecutable(QStringLiteral("vulkaninfo")), {QStringLiteral("--summary")});
  info.gpus = rancha::gpusFromVulkaninfo(vulkan);
  info.vulkan = rancha::vulkanFromVulkaninfo(vulkan);
  if (info.gpus.empty()) {
    // No vulkaninfo: the vendor and driver of each card from sysfs ("card0", not "card0-DP-1").
    const QDir drm(QStringLiteral("/sys/class/drm"));
    const QStringList cards = drm.entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::System, QDir::Name);
    for (const QString& card : cards) {
      if (card.contains(QLatin1Char('-'))) continue;
      const std::string gpu = rancha::gpuFromDrmUevent(readSmallText(drm.filePath(card + QStringLiteral("/device/uevent"))));
      if (!gpu.empty() && std::find(info.gpus.begin(), info.gpus.end(), gpu) == info.gpus.end()) info.gpus.push_back(gpu);
    }
  }
  info.tools = {{"Wine", toolVersion("wine")},           {"umu-run", toolVersion("umu-run")},
                {"gamescope", toolVersion("gamescope")}, {"MangoHud", toolVersion("mangohud")},
                {"GameMode", toolVersion("gamemoded")},  {"winetricks", toolVersion("winetricks")},
                {"protontricks", toolVersion("protontricks")}};
#else
  info.os = QSysInfo::prettyProductName().toStdString();
  info.cpu = QSysInfo::currentCpuArchitecture().toStdString();
#endif
  cached = info;
  return info;
}

namespace {
int toolsGenerationValue = 0;  // the UI thread only
}  // namespace

void noteToolsChanged() { ++toolsGenerationValue; }
int toolsGeneration() { return toolsGenerationValue; }

std::string gameLogPath(const std::string& id) {
  std::string name;
  for (const char c : id)
    name += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : '_';
  if (name.find_first_not_of('_') == std::string::npos) return {};
  const std::u8string path = (rancha::dataPaths().gameLogs() / (name + ".log")).u8string();
  return std::string(path.begin(), path.end());
}
