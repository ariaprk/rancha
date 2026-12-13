#include "GamingAccess.h"

#include <QDebug>
#include <QDir>
#include <QProcess>
#include <QStandardPaths>

#include <memory>

#include "rancha/data_paths.h"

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
  return rancha::wineHost(QDir::homePath().toStdString(), env("XDG_DATA_HOME"), env("XDG_CONFIG_HOME"),
                          env("STEAM_EXTRA_COMPAT_TOOLS_PATHS"));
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

namespace {
int toolsGenerationValue = 0;  // the UI thread only
}  // namespace

void noteToolsChanged() { ++toolsGenerationValue; }
int toolsGeneration() { return toolsGenerationValue; }
