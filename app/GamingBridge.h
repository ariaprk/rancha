#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <vector>

#include "rancha/gaming_settings.h"
#include "rancha/wine.h"

// Settings > Linux gaming and the Wine / Proton part of the game editor (R10a). Reads and saves gaming.json through
// the app's one GamingStore (GamingAccess.h), the same one a game's first start uses to remember its prefix.
// The builds are looked for only when a screen needs them (ensureScanned), because asking the distribution's Wine for
// its version takes a moment. Every change is checked by the core (sanitizeGaming) before it is saved.
class GamingBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)  // Wine/Proton: Linux only for now
  Q_PROPERTY(bool scanned READ scanned NOTIFY buildsChanged)
  // [{bin, name, label, kind ("wine" | "proton"), source ("Rancha", "Steam"...), recommended, custom}], in list order
  Q_PROPERTY(QVariantList builds READ builds NOTIFY buildsChanged)
  Q_PROPERTY(QString recommended READ recommended NOTIFY buildsChanged)  // its program, "" = none
  Q_PROPERTY(QString umuRun READ umuRun NOTIFY buildsChanged)            // "" = not installed
  Q_PROPERTY(QVariantMap wrapperTools READ wrapperTools NOTIFY buildsChanged)  // {gamescope, mangohud, gamemode}

  Q_PROPERTY(QString defaultBuild READ defaultBuild WRITE setDefaultBuild NOTIFY changed)  // "" = automatic
  Q_PROPERTY(bool useUmu READ useUmu WRITE setUseUmu NOTIFY changed)
  Q_PROPERTY(bool showValveProton READ showValveProton WRITE setShowValveProton NOTIFY changed)
  Q_PROPERTY(QString prefixesFolder READ prefixesFolder WRITE setPrefixesFolder NOTIFY changed)  // "" = default
  Q_PROPERTY(QString prefixTemplate READ prefixTemplate WRITE setPrefixTemplate NOTIFY changed)  // "" = none
  Q_PROPERTY(QString defaultPrefixesFolder READ defaultPrefixesFolder CONSTANT)
  Q_PROPERTY(QStringList customBuilds READ customBuilds NOTIFY changed)
  // {esync, fsync, ntsync, fsr, fsrStrength, showFps, useUmu, env: [{key, value}], args}
  Q_PROPERTY(QVariantMap defaults READ defaults NOTIFY changed)
  // R10e: how games are started (arguments, folder, commands, while playing); on every platform
  Q_PROPERTY(QVariantMap startDefaults READ startDefaults NOTIFY changed)
  Q_PROPERTY(bool windows READ windows CONSTANT)  // "run as administrator" and the priority only work there

  Q_PROPERTY(int fsrMin READ fsrMin CONSTANT)
  Q_PROPERTY(int fsrMax READ fsrMax CONSTANT)
  Q_PROPERTY(int maxEnvVars READ maxEnvVars CONSTANT)
  Q_PROPERTY(bool prefixBusy READ prefixBusy NOTIFY prefixesChanged)
  Q_PROPERTY(QString prefixError READ prefixError NOTIFY prefixesChanged)

 public:
  explicit GamingBridge(QObject* parent = nullptr);

  bool available() const;
  bool scanned() const { return scanned_; }
  QVariantList builds() const;
  QString recommended() const;
  QString umuRun() const { return umuRun_; }
  QVariantMap wrapperTools() const { return wrapperTools_; }

  QString defaultBuild() const;
  bool useUmu() const;
  bool showValveProton() const;
  QString prefixesFolder() const;
  QString prefixTemplate() const;
  QString defaultPrefixesFolder() const;
  QStringList customBuilds() const;
  QVariantMap defaults() const;
  void setDefaultBuild(const QString& value);
  void setUseUmu(bool value);
  void setShowValveProton(bool value);
  void setPrefixesFolder(const QString& value);
  void setPrefixTemplate(const QString& value);

  int fsrMin() const { return rancha::kFsrStrengthRange.min; }
  int fsrMax() const { return rancha::kFsrStrengthRange.max; }
  int maxEnvVars() const { return static_cast<int>(rancha::kMaxEnvVars); }

  Q_INVOKABLE void rescan();
  Q_INVOKABLE void ensureScanned();  // looks for the builds once
  Q_INVOKABLE QString buildLabel(const QString& bin) const;  // "" = not installed (any more)
  // Each returns "" or the problem to show.
  Q_INVOKABLE QString addCustomBuild(const QString& path);  // a Proton "proton" file or a Wine bin/wine program
  Q_INVOKABLE void removeCustomBuild(const QString& path);
  Q_INVOKABLE QString setDefaults(const QVariantMap& options);
  Q_INVOKABLE QString setStartDefaults(const QVariantMap& options);
  QVariantMap startDefaults() const;
  bool windows() const;

  // One game: {build ("" = the default), prefix ("" = not made yet), own (has its own entry), options}.
  Q_INVOKABLE QVariantMap game(const QString& id) const;
  // Saves {build, prefix, options}. An empty prefix keeps the one already remembered (it is never cleared from here).
  Q_INVOKABLE QString saveGame(const QString& id, const QVariantMap& game);
  // Where the game's prefix is made at its first start, unless it already has one.
  Q_INVOKABLE QString plannedPrefix(const QString& id, const QString& name) const;

  // ---- prefix tools (R10x): open, terminal, clone, template and DXVK shader caches
  Q_INVOKABLE void openGamePrefix(const QString& id) const;
  Q_INVOKABLE QString openGamePrefixTerminal(const QString& id) const;  // "" = opened, else the problem
  /// Copies the game's prefix to `destination` and makes the copy the game's prefix. "" = done, else the problem.
  Q_INVOKABLE QString cloneGamePrefix(const QString& id, const QString& destination);
  Q_INVOKABLE QString useGamePrefixAsTemplate(const QString& id);  // "" = done, else the problem
  Q_INVOKABLE void clearPrefixTemplate();
  // {prefixBytes, prefixFiles, globalBytes, globalFiles, globalPath} of the DXVK shader caches.
  Q_INVOKABLE QVariantMap shaderCacheInfo(const QString& id) const;
  Q_INVOKABLE QString clearGameShaderCache(const QString& id) const;
  Q_INVOKABLE QString clearGlobalShaderCache() const;

  // ---- last log (R10): the output of a game's last start, shown on the game screen
  /// The game's last log (tail if very long), "" when it has not been started through Rancha yet.
  Q_INVOKABLE QString lastLog(const QString& id) const;
  Q_INVOKABLE QString logPath(const QString& id) const;
  Q_INVOKABLE void copyText(const QString& text) const;

  // ---- prefix manager (R10, Irori-inspired): list prefixes, back them up and restore them
  // [{name, gameId, path, exists, sizeBytes, files, template}]
  Q_INVOKABLE QVariantList prefixes() const;
  // [{path, name, created (unix seconds), sizeBytes}] newest first.
  Q_INVOKABLE QVariantList listPrefixBackups(const QString& id) const;
  /// Starts copying the game's prefix into the backup folder. "" = started; the result arrives with prefixesChanged.
  Q_INVOKABLE QString backupPrefix(const QString& id);
  /// Starts putting a backup back as the game's prefix (the current prefix is kept aside until the copy works).
  Q_INVOKABLE QString restorePrefixBackup(const QString& id, const QString& backupPath);
  Q_INVOKABLE QString deletePrefixBackup(const QString& backupPath);
  bool prefixBusy() const { return prefixBusy_.load(); }
  QString prefixError() const { return prefixError_; }

  Q_INVOKABLE bool runsWithWine(const QString& path) const;  // a Windows program (.exe)
  Q_INVOKABLE bool isEnvName(const QString& key) const;
  Q_INVOKABLE bool folderExists(const QString& path) const;
  Q_INVOKABLE void openFolder(const QString& path) const;
  /// OS, kernel, CPU, RAM, GPUs, Vulkan and tool versions, one "Name: value" line each (Settings > Linux gaming).
  /// refresh = true reads them again (vulkaninfo and the --version calls take a moment).
  Q_INVOKABLE QStringList systemInfo(bool refresh = false) const;
  /// "Why didn't the game start?": fixes for the game, most likely first ({kind: winetricks|env|wrapperOff|info,
  /// value, title, detail}), from its last log, the DLLs its .exe imports and the files next to it.
  Q_INVOKABLE QVariantList diagnose(const QString& id, const QString& exe) const;
  /// Applies an env or wrapperOff fix to the game's own options; "" = done, else the error.
  Q_INVOKABLE QString applyFix(const QString& id, const QString& kind, const QString& value);

 signals:
  void changed();
  void buildsChanged();
  void prefixesChanged();

 private:
  QString commit(const rancha::GamingSettings& next);
  std::vector<rancha::WineBuild> builds_;
  QString umuRun_;
  // gamescope, MangoHud and gamemoderun found on PATH: their paths, "" = not installed.
  QVariantMap wrapperTools_{{QStringLiteral("gamescope"), QString()},
                            {QStringLiteral("mangohud"), QString()},
                            {QStringLiteral("gamemode"), QString()}};
  bool scanned_ = false;
  int scannedGeneration_ = 0;  // toolsGeneration() at the last scan
  std::atomic<bool> prefixBusy_{false};
  QString prefixError_;
};
