#include "GamingBridge.h"

#include <QByteArray>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QUrl>
#include <QVariant>

#include <algorithm>
#include <nlohmann/json.hpp>

#include "GamingAccess.h"
#include "rancha/launch_diagnosis.h"
#include "rancha/winetricks.h"
#include "rancha/file_kinds.h"  // kPlatform
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <filesystem>
#include <system_error>

namespace {

QString qt(const std::string& text) { return QString::fromStdString(text); }

const rancha::GamingSettings& current() {
  static const rancha::GamingSettings none;
  const rancha::GamingStore* store = sharedGamingStoreOrNull();
  return store ? store->get() : none;
}

nlohmann::json currentJson() { return nlohmann::json::parse(rancha::toJson(current()).dump()); }

/// What QML gave (a map of maps and lists) as JSON, so the core checks it like a file it reads.
nlohmann::json fromQml(const QVariant& value) {
  const QByteArray text = QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact);
  return nlohmann::json::parse(text.toStdString(), nullptr, false);
}

// gamescope, the user's wrappers, MangoHud, GameMode and the frame limit, keyed like gaming.json.
QVariantMap wrappersMap(const rancha::WrapperOptions& w) {
  return QVariantMap{
      {QStringLiteral("gamescope"), w.gamescope},
      {QStringLiteral("gamescopeWidth"), w.gamescopeWidth},
      {QStringLiteral("gamescopeHeight"), w.gamescopeHeight},
      {QStringLiteral("gamescopeGameWidth"), w.gamescopeGameWidth},
      {QStringLiteral("gamescopeGameHeight"), w.gamescopeGameHeight},
      {QStringLiteral("gamescopeFullscreen"), w.gamescopeFullscreen},
      {QStringLiteral("gamescopeArgs"), qt(w.gamescopeArgs)},
      {QStringLiteral("mangohud"), w.mangohud},
      {QStringLiteral("gamemode"), w.gamemode},
      {QStringLiteral("wrappers"), qt(w.wrappers)},
      {QStringLiteral("fpsLimit"), w.fpsLimit},
      {QStringLiteral("limiter"), QString::fromLatin1(rancha::fpsLimiterName(w.limiter))},
  };
}

QVariantMap optionsMap(const rancha::WineOptions& options) {
  QVariantList env;
  for (const auto& [key, value] : options.env) {
    env.append(QVariantMap{{QStringLiteral("key"), qt(key)}, {QStringLiteral("value"), qt(value)}});
  }
  return QVariantMap{
      {QStringLiteral("esync"), options.esync},
      {QStringLiteral("fsync"), options.fsync},
      {QStringLiteral("ntsync"), options.ntsync},
      {QStringLiteral("fsr"), options.fsr},
      {QStringLiteral("fsrStrength"), options.fsrStrength},
      {QStringLiteral("showFps"), options.showFps},
      {QStringLiteral("useUmu"), options.useUmu},
      {QStringLiteral("vsync"), options.vsync},
      {QStringLiteral("hdr"), options.hdr},
      {QStringLiteral("nvidiaOffload"), options.nvidiaOffload},
      {QStringLiteral("wayland"), options.wayland},
      {QStringLiteral("wow64"), options.wow64},
      {QStringLiteral("verboseLogs"), options.verboseLogs},
      {QStringLiteral("dxvkVersion"), qt(options.dxvkVersion)},
      {QStringLiteral("vkd3dVersion"), qt(options.vkd3dVersion)},
      {QStringLiteral("env"), env},
      {QStringLiteral("args"), qt(options.args)},
      {QStringLiteral("verbs"), qt(options.verbs)},
      {QStringLiteral("wrappers"), wrappersMap(options.wrappers)},
  };
}

// A game's start options (R10e) for QML; the variables look like the Wine ones: [{key, value}, ...].
QVariantMap startMap(const rancha::GameOptions& options) {
  QVariantList env;
  for (const auto& [key, value] : options.env) {
    env.append(QVariantMap{{QStringLiteral("key"), qt(key)}, {QStringLiteral("value"), qt(value)}});
  }
  return QVariantMap{
      {QStringLiteral("args"), qt(options.args)},
      {QStringLiteral("workingDir"), qt(options.workingDir)},
      {QStringLiteral("env"), env},
      {QStringLiteral("beforeCommand"), qt(options.beforeCommand)},
      {QStringLiteral("afterCommand"), qt(options.afterCommand)},
      {QStringLiteral("runAsAdmin"), options.runAsAdmin},
      {QStringLiteral("priority"), QString::fromLatin1(rancha::toString(options.priority))},
      {QStringLiteral("whilePlaying"), QString::fromLatin1(rancha::toString(options.whilePlaying))},
  };
}

// QML's [{key, value}] variables -> the [[name, value]] pairs gaming.json keeps; anything else is left as it is.
nlohmann::json startFromQml(nlohmann::json raw) {
  if (!raw.is_object()) return raw;
  auto env = raw.find("env");
  if (env == raw.end() || !env->is_array()) return raw;
  nlohmann::json pairs = nlohmann::json::array();
  for (const auto& entry : *env) {
    if (entry.is_object()) {
      const auto key = entry.find("key");
      const auto value = entry.find("value");
      if (key != entry.end() && value != entry.end() && key->is_string() && value->is_string())
        pairs.push_back({*key, *value});
    } else {
      pairs.push_back(entry);
    }
  }
  raw["env"] = std::move(pairs);
  return raw;
}

}  // namespace

GamingBridge::GamingBridge(QObject* parent) : QObject(parent) {}

bool GamingBridge::available() const { return rancha::kPlatform == rancha::Platform::Linux; }

QString GamingBridge::commit(const rancha::GamingSettings& next) {
  rancha::GamingStore* store = sharedGamingStoreOrNull();
  if (!store) return QStringLiteral("The gaming settings cannot be saved: the data folder cannot be used.");
  QString problem;
  try {
    store->replace(next);
  } catch (const std::exception& error) {
    qWarning("Could not save the gaming settings: %s", error.what());
    problem = QStringLiteral("Could not save the gaming settings: %1").arg(QString::fromUtf8(error.what()));
  }
  emit changed();
  return problem;
}

// ---- the builds

void GamingBridge::rescan() {
  if (!available()) return;
  const rancha::WineHost host = currentWineHost();
  const rancha::WineFs fs = rancha::realWineFs();
  builds_ = installedWineBuilds(host, current(), fs);
  umuRun_ = qt(installedUmuRun(host, fs));
  const rancha::WrapperTools tools = installedWrapperTools();
  wrapperTools_ = QVariantMap{{QStringLiteral("gamescope"), qt(tools.gamescope)},
                              {QStringLiteral("mangohud"), qt(tools.mangohud)},
                              {QStringLiteral("gamemode"), qt(tools.gamemode)}};
  scanned_ = true;
  scannedGeneration_ = toolsGeneration();
  emit buildsChanged();
}

void GamingBridge::ensureScanned() {
  if (!scanned_ || scannedGeneration_ != toolsGeneration()) rescan();
}

QVariantList GamingBridge::builds() const {
  const rancha::WineBuild* best = rancha::recommendedBuild(builds_);
  QVariantList list;
  for (const rancha::WineBuild& build : builds_) {
    list.append(QVariantMap{
        {QStringLiteral("bin"), qt(build.bin)},
        {QStringLiteral("name"), qt(build.name)},
        {QStringLiteral("label"), qt(rancha::buildLabel(build, builds_))},
        {QStringLiteral("kind"), QString::fromLatin1(rancha::toString(build.kind))},
        {QStringLiteral("source"), QString::fromLatin1(rancha::toString(build.source))},
        {QStringLiteral("recommended"), best != nullptr && best->bin == build.bin},
        {QStringLiteral("custom"), build.source == rancha::WineSource::Custom},
    });
  }
  return list;
}

QString GamingBridge::recommended() const {
  const rancha::WineBuild* best = rancha::recommendedBuild(builds_);
  return best ? qt(best->bin) : QString();
}

QString GamingBridge::buildLabel(const QString& bin) const {
  const std::string wanted = bin.toStdString();
  const rancha::WineBuild* build = rancha::findBuild(builds_, wanted);
  return build ? qt(rancha::buildLabel(*build, builds_)) : QString();
}

QString GamingBridge::addCustomBuild(const QString& path) {
  const QString clean = path.trimmed();
  if (clean.isEmpty()) return QString();
  const QFileInfo info(clean);
  if (!info.isFile()) return QStringLiteral("That file was not found: %1").arg(clean);
  const QString file = info.fileName();
  if (file != QLatin1String("proton") && file != QLatin1String("wine") && file != QLatin1String("wine64")) {
    return QStringLiteral("Choose the \"proton\" file of a Proton build, or the bin/wine program of a Wine build.");
  }
  rancha::GamingSettings next = current();
  const std::string wanted = clean.toStdString();
  if (std::find(next.customBuilds.begin(), next.customBuilds.end(), wanted) != next.customBuilds.end()) {
    return QStringLiteral("This one is already in the list.");
  }
  if (next.customBuilds.size() >= rancha::kMaxCustomBuilds) {
    return QStringLiteral("At most %1 versions can be added by hand.").arg(rancha::kMaxCustomBuilds);
  }
  next.customBuilds.push_back(wanted);
  const QString problem = commit(next);
  rescan();
  return problem;
}

void GamingBridge::removeCustomBuild(const QString& path) {
  rancha::GamingSettings next = current();
  const std::string gone = path.toStdString();
  next.customBuilds.erase(std::remove(next.customBuilds.begin(), next.customBuilds.end(), gone),
                          next.customBuilds.end());
  if (next.defaultBuild == gone) next.defaultBuild.clear();  // back to automatic
  commit(next);
  rescan();
}

// ---- the settings of every game

QString GamingBridge::defaultBuild() const { return qt(current().defaultBuild); }
bool GamingBridge::useUmu() const { return current().useUmu; }
bool GamingBridge::showValveProton() const { return current().showValveProton; }
QString GamingBridge::prefixesFolder() const { return qt(current().prefixesFolder); }
QString GamingBridge::prefixTemplate() const { return qt(current().prefixTemplate); }
QString GamingBridge::defaultPrefixesFolder() const { return qt(rancha::defaultPrefixesFolder(currentWineHost())); }

QStringList GamingBridge::customBuilds() const {
  QStringList list;
  for (const std::string& path : current().customBuilds) list << qt(path);
  return list;
}

QVariantMap GamingBridge::defaults() const { return optionsMap(current().defaults); }

QVariantMap GamingBridge::startDefaults() const { return startMap(current().startDefaults); }

bool GamingBridge::windows() const { return rancha::kPlatform == rancha::Platform::Windows; }

QString GamingBridge::setStartDefaults(const QVariantMap& options) {
  const nlohmann::json raw = startFromQml(fromQml(QVariant(options)));
  if (!raw.is_object()) return QStringLiteral("These start options could not be read.");
  nlohmann::json all = currentJson();
  all["startDefaults"] = raw;
  return commit(rancha::sanitizeGaming(all));
}

void GamingBridge::setDefaultBuild(const QString& value) {
  rancha::GamingSettings next = current();
  next.defaultBuild = value.trimmed().toStdString();
  commit(next);
}

void GamingBridge::setUseUmu(bool value) {
  rancha::GamingSettings next = current();
  next.useUmu = value;
  commit(next);
}

void GamingBridge::setShowValveProton(bool value) {
  rancha::GamingSettings next = current();
  next.showValveProton = value;
  commit(next);
  if (scanned_) rescan();
}

void GamingBridge::setPrefixesFolder(const QString& value) {
  rancha::GamingSettings next = current();
  next.prefixesFolder = value.trimmed().toStdString();
  commit(next);
}

void GamingBridge::setPrefixTemplate(const QString& value) {
  rancha::GamingSettings next = current();
  next.prefixTemplate = value.trimmed().toStdString();
  commit(next);
}

QString GamingBridge::setDefaults(const QVariantMap& options) {
  const nlohmann::json raw = fromQml(QVariant(options));
  if (!raw.is_object()) return QStringLiteral("These options could not be read.");
  nlohmann::json all = currentJson();
  all["defaults"] = raw;
  return commit(rancha::sanitizeGaming(all));
}

// ---- one game

QVariantMap GamingBridge::game(const QString& id) const {
  const rancha::GamingSettings& settings = current();
  const std::string key = id.toStdString();
  const rancha::GameGaming game = rancha::gameGaming(settings, key);
  return QVariantMap{
      {QStringLiteral("build"), qt(game.build)},
      {QStringLiteral("prefix"), qt(game.prefix)},
      {QStringLiteral("own"), settings.games.count(key) > 0},
      {QStringLiteral("options"), optionsMap(game.options)},
      {QStringLiteral("start"), startMap(game.start)},
  };
}

QString GamingBridge::saveGame(const QString& id, const QVariantMap& game) {
  nlohmann::json raw = fromQml(QVariant(game));
  if (!raw.is_object()) return QStringLiteral("The Wine / Proton choices of this game could not be read.");
  const std::string key = id.toStdString();
  // A prefix remembered at the game's first start (maybe while the edit window was open) is never cleared here.
  const rancha::GamingSettings& now = current();
  const auto known = now.games.find(key);
  const auto prefix = raw.find("prefix");
  const bool noPrefix = prefix == raw.end() || !prefix->is_string() ||
                        QString::fromStdString(prefix->get<std::string>()).trimmed().isEmpty();
  if (known != now.games.end() && noPrefix) raw["prefix"] = known->second.prefix;
  if (auto start = raw.find("start"); start != raw.end()) *start = startFromQml(*start);
  // What the caller does not send (the Wine choices or the start options, R10e) keeps the game's own values.
  if (known != now.games.end()) {
    const nlohmann::json saved = currentJson();
    const auto games = saved.find("games");
    if (games != saved.end() && games->is_object()) {
      const auto one = games->find(key);
      if (one != games->end() && one->is_object()) {
        for (const char* part : {"build", "options", "start"}) {
          if (!raw.contains(part) && one->contains(part)) raw[part] = (*one)[part];
        }
      }
    }
  }

  nlohmann::json all = currentJson();
  all["games"][key] = raw;
  const rancha::GamingSettings next = rancha::sanitizeGaming(all);
  if (next.games.count(key) == 0) return QStringLiteral("This item cannot have Wine / Proton choices of its own.");
  return commit(next);
}

QString GamingBridge::plannedPrefix(const QString& id, const QString& name) const {
  const rancha::GamingSettings& settings = current();
  const std::string folder =
      settings.prefixesFolder.empty() ? rancha::defaultPrefixesFolder(currentWineHost()) : settings.prefixesFolder;
  return qt(rancha::defaultPrefix(folder, name.trimmed().toStdString(), id.toStdString()));
}

// ---- prefix tools (R10x)

namespace {

QString gamePrefixPath(const QString& id) {
  const std::string key = id.toStdString();
  const rancha::GamingSettings& settings = current();
  const auto it = settings.games.find(key);
  if (it == settings.games.end()) return qt(rancha::gameGaming(settings, key).prefix);
  return qt(it->second.prefix);
}

/// The DXVK shader cache folders inside a prefix: drive_c/users/*/AppData/Local/dxvk (also inside pfx/ for Proton).
QStringList prefixDxvkCacheDirs(const QString& root) {
  QStringList out;
  for (const QString& base : {root, root + QStringLiteral("/pfx")}) {
    const QDir users(base + QStringLiteral("/drive_c/users"));
    if (!users.exists()) continue;
    for (const QString& user : users.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
      const QString dir = users.filePath(user + QStringLiteral("/AppData/Local/dxvk"));
      if (QFileInfo(dir).isDir()) out << dir;
    }
  }
  return out;
}

QString globalDxvkCacheDir() {
  QString cache = qEnvironmentVariable("XDG_CACHE_HOME");
  if (cache.isEmpty()) cache = QDir::homePath() + QStringLiteral("/.cache");
  return cache + QStringLiteral("/dxvk");
}

void dirSize(const QString& path, qint64* bytes, int* files) {
  QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    it.next();
    if (bytes) *bytes += it.fileInfo().size();
    if (files) ++*files;
  }
}

}  // namespace

void GamingBridge::openGamePrefix(const QString& id) const {
  const QString prefix = gamePrefixPath(id);
  if (!prefix.isEmpty() && QFileInfo(prefix).isDir()) QDesktopServices::openUrl(QUrl::fromLocalFile(prefix));
}

QString GamingBridge::openGamePrefixTerminal(const QString& id) const {
  const QString prefix = gamePrefixPath(id);
  if (prefix.isEmpty() || !QFileInfo(prefix).isDir()) return QStringLiteral("This game has no Wine prefix yet.");
#ifdef Q_OS_LINUX
  const QStringList terminals{QStringLiteral("x-terminal-emulator"), QStringLiteral("konsole"),
                              QStringLiteral("gnome-terminal"), QStringLiteral("xfce4-terminal"),
                              QStringLiteral("alacritty"), QStringLiteral("kitty"), QStringLiteral("foot"),
                              QStringLiteral("wezterm"), QStringLiteral("xterm")};
  for (const QString& name : terminals) {
    const QString program = QStandardPaths::findExecutable(name);
    if (program.isEmpty()) continue;
    QProcess process;
    process.setProgram(program);
    process.setWorkingDirectory(prefix);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("WINEPREFIX"), prefix);
    process.setProcessEnvironment(env);
    if (process.startDetached()) return {};
  }
  return QStringLiteral("No terminal program was found. Open the prefix folder instead.");
#else
  return QStringLiteral("The prefix terminal is only available on Linux.");
#endif
}

QString GamingBridge::cloneGamePrefix(const QString& id, const QString& destination) {
  const QString prefix = gamePrefixPath(id);
  if (prefix.isEmpty() || !QFileInfo(prefix).isDir()) return QStringLiteral("This game has no Wine prefix yet.");
  const QString target = QDir::cleanPath(destination.trimmed());
  if (destination.trimmed().isEmpty()) return QStringLiteral("Choose a folder for the copy.");
  const QString source = QDir::cleanPath(prefix);
  if (target == source) return QStringLiteral("The copy must go to a different folder.");
  if (QFileInfo::exists(target)) {
    const QDir dir(target);
    if (!dir.exists() || !dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty())
      return QStringLiteral("That folder already has files in it. Choose a new or empty folder.");
  }
  std::error_code ec;
  if (QFileInfo::exists(target)) std::filesystem::remove(target.toStdString(), ec);
  if (QFileInfo(target).absolutePath() != target)
    std::filesystem::create_directories(QFileInfo(target).absolutePath().toStdString(), ec);
  if (ec) return QStringLiteral("Could not make the copy: %1").arg(qt(ec.message()));
  std::filesystem::copy(source.toStdString(), target.toStdString(),
                        std::filesystem::copy_options::recursive | std::filesystem::copy_options::copy_symlinks, ec);
  if (ec) {
    std::error_code ignored;
    std::filesystem::remove_all(target.toStdString(), ignored);
    return QStringLiteral("Could not copy the prefix: %1").arg(qt(ec.message()));
  }
  // Remember the copy as this game's prefix.
  rancha::GamingStore* store = sharedGamingStoreOrNull();
  if (!store) return QStringLiteral("The copy was made, but the settings file cannot be used.");
  rancha::GameGaming game = rancha::gameGaming(store->get(), id.toStdString());
  game.prefix = target.toStdString();
  try {
    store->setGame(id.toStdString(), game);
  } catch (const std::exception& error) {
    return QStringLiteral("The copy was made, but could not be remembered: %1").arg(QString::fromUtf8(error.what()));
  }
  emit changed();
  return {};
}

QString GamingBridge::useGamePrefixAsTemplate(const QString& id) {
  const QString prefix = gamePrefixPath(id);
  if (prefix.isEmpty() || !QFileInfo(prefix).isDir()) return QStringLiteral("This game has no Wine prefix yet.");
  rancha::GamingSettings next = current();
  next.prefixTemplate = prefix.toStdString();
  return commit(next);
}

void GamingBridge::clearPrefixTemplate() {
  rancha::GamingSettings next = current();
  if (next.prefixTemplate.empty()) return;
  next.prefixTemplate.clear();
  commit(next);
}

QVariantMap GamingBridge::shaderCacheInfo(const QString& id) const {
  qint64 prefixBytes = 0;
  int prefixFiles = 0;
  for (const QString& dir : prefixDxvkCacheDirs(gamePrefixPath(id))) dirSize(dir, &prefixBytes, &prefixFiles);
  qint64 globalBytes = 0;
  int globalFiles = 0;
  const QString global = globalDxvkCacheDir();
  if (QFileInfo(global).isDir()) dirSize(global, &globalBytes, &globalFiles);
  return QVariantMap{
      {QStringLiteral("prefixBytes"), static_cast<double>(prefixBytes)},
      {QStringLiteral("prefixFiles"), prefixFiles},
      {QStringLiteral("globalBytes"), static_cast<double>(globalBytes)},
      {QStringLiteral("globalFiles"), globalFiles},
      {QStringLiteral("globalPath"), global},
  };
}

QString GamingBridge::clearGameShaderCache(const QString& id) const {
  const QStringList dirs = prefixDxvkCacheDirs(gamePrefixPath(id));
  if (dirs.isEmpty()) return {};
  for (const QString& dir : dirs) {
    std::error_code ec;
    std::filesystem::remove_all(dir.toStdString(), ec);
    if (ec) return QStringLiteral("Could not remove %1: %2").arg(dir, qt(ec.message()));
  }
  return {};
}

QString GamingBridge::clearGlobalShaderCache() const {
  const QString dir = globalDxvkCacheDir();
  if (!QFileInfo(dir).isDir()) return {};
  std::error_code ec;
  std::filesystem::remove_all(dir.toStdString(), ec);
  if (ec) return QStringLiteral("Could not remove %1: %2").arg(dir, qt(ec.message()));
  return {};
}

// ---- small helpers for QML

bool GamingBridge::runsWithWine(const QString& path) const {
  return rancha::runsWithWine(path.trimmed().toStdString());
}

bool GamingBridge::isEnvName(const QString& key) const { return rancha::isEnvVarName(key.trimmed().toStdString()); }

bool GamingBridge::folderExists(const QString& path) const { return !path.isEmpty() && QFileInfo(path).isDir(); }

void GamingBridge::openFolder(const QString& path) const {
  if (folderExists(path)) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

QStringList GamingBridge::systemInfo(bool refresh) const {
  QStringList out;
  for (const std::string& line : rancha::systemInfoLines(currentSystemInfo(refresh))) out << QString::fromStdString(line);
  return out;
}

QVariantList GamingBridge::diagnose(const QString& id, const QString& exe) const {
  const std::string gameId = id.toStdString();
  rancha::GamingStore* store = sharedGamingStoreOrNull();
  const rancha::GamingSettings gaming = store ? store->get() : rancha::GamingSettings{};
  const rancha::GameGaming game = rancha::gameGaming(gaming, gameId);
  const rancha::WineHost host = currentWineHost();
  const std::vector<rancha::WineBuild> builds = installedWineBuilds(host, gaming, rancha::realWineFs());
  const rancha::WineBuild* build = rancha::pickBuild(builds, game.build, gaming.defaultBuild);

  rancha::DiagnosisInput input;
  input.proton = build && build->kind == rancha::WineKind::Proton;
  input.gamescope = game.options.wrappers.gamescope;
  input.mangohud = game.options.wrappers.mangohud;
  input.gamemode = game.options.wrappers.gamemode;
  // The log (its last 4 MiB), the .exe (at most 256 MiB, enough for the import table of any game) and its folder.
  const std::string log = gameLogPath(gameId);
  if (!log.empty()) {
    QFile file(QString::fromStdString(log));
    if (file.open(QIODevice::ReadOnly)) {
      const qint64 keep = 4 << 20;
      if (file.size() > keep) file.seek(file.size() - keep);
      input.log = file.readAll().toStdString();
    }
  }
  const QFileInfo exeInfo(exe);
  if (exeInfo.isFile()) {
    QFile file(exe);
    if (file.open(QIODevice::ReadOnly)) {
      const QByteArray bytes = file.read(256 << 20);
      input.importedDlls = rancha::peImportedDlls(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    }
    const QStringList names = exeInfo.dir().entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (int i = 0; i < names.size() && i < 2000; ++i) input.gameFiles.push_back(names[i].toStdString());
  }

  QVariantList out;
  for (const rancha::LaunchFix& fix : rancha::diagnoseLaunch(input)) {
    QVariantMap m;
    using Kind = rancha::LaunchFix::Kind;
    m[QStringLiteral("kind")] = fix.kind == Kind::Winetricks   ? QStringLiteral("winetricks")
                                : fix.kind == Kind::Env        ? QStringLiteral("env")
                                : fix.kind == Kind::WrapperOff ? QStringLiteral("wrapperOff")
                                                               : QStringLiteral("info");
    m[QStringLiteral("value")] = QString::fromStdString(fix.value);
    m[QStringLiteral("title")] = QString::fromStdString(fix.title);
    m[QStringLiteral("detail")] = QString::fromStdString(fix.detail);
    out << m;
  }
  return out;
}

QString GamingBridge::applyFix(const QString& id, const QString& kind, const QString& value) {
  rancha::GamingStore* store = sharedGamingStoreOrNull();
  if (!store) return QStringLiteral("The settings file cannot be used.");
  const std::string gameId = id.toStdString();
  rancha::GameGaming game = rancha::gameGaming(store->get(), gameId);
  const std::string v = value.toStdString();
  if (kind == QStringLiteral("env")) {
    const std::size_t eq = v.find('=');
    if (eq == std::string::npos || eq == 0) return QStringLiteral("Not a variable: ") + value;
    const std::string name = v.substr(0, eq);
    auto& env = game.options.env;
    const auto same = [&](const auto& pair) { return pair.first == name; };
    env.erase(std::remove_if(env.begin(), env.end(), same), env.end());
    env.emplace_back(name, v.substr(eq + 1));
  } else if (kind == QStringLiteral("wrapperOff")) {
    if (v == "gamescope") game.options.wrappers.gamescope = false;
    else if (v == "mangohud") game.options.wrappers.mangohud = false;
    else if (v == "gamemode") game.options.wrappers.gamemode = false;
    else return QStringLiteral("Unknown wrapper: ") + value;
  } else if (kind == QStringLiteral("winetricks")) {
    // Added to the game's verbs; they are installed in its prefix before its next start (once, see winetricks.log).
    const std::vector<std::string> add = rancha::splitVerbs(v);
    if (add.empty()) return QStringLiteral("Not a winetricks verb: ") + value;
    std::vector<std::string> verbs = rancha::splitVerbs(game.options.verbs);
    for (const std::string& verb : add) {
      if (std::find(verbs.begin(), verbs.end(), verb) == verbs.end()) verbs.push_back(verb);
    }
    if (verbs.size() > rancha::kMaxVerbs) return QStringLiteral("This game already has too many winetricks verbs.");
    std::string joined;
    for (const std::string& verb : verbs) joined += (joined.empty() ? "" : " ") + verb;
    game.options.verbs = joined;
  } else {
    return QStringLiteral("This fix is not applied here.");
  }
  try {
    store->setGame(gameId, game);
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
  emit changed();
  return {};
}
