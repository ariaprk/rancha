#include "SettingsBridge.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVariant>

#include <QVariantMap>

#include <algorithm>
#include <unordered_map>

#include "AppInstall.h"
#include "Autostart.h"
#include "MusicPlayer.h"
#include "SettingsAccess.h"
#include "SingleInstance.h"
#include "TrayBridge.h"
#include "rancha/data_paths.h"
#include "rancha/database.h"
#include "rancha/emulators.h"
#include "rancha/item_repository.h"
#include "rancha/lyric_sources.h"

namespace {

// One key per program path for duplicate checks ("C:/Games/Eden.exe" and "c:\games\eden.exe" are the same).
std::string programKey(const std::string& path) {
  if (path.empty()) return {};
  std::string key = rancha::pathKey(path);
  for (char& c : key)
    if (c == '\\') c = '/';
  while (key.size() > 1 && key.back() == '/') key.pop_back();
  return key;
}

struct EmulatorCandidate {
  const char* preset;
  QStringList names;
};
// The program names the emulators use on Linux and Windows. Only exact names are looked for: a program that is not
// there is never guessed.
const QList<EmulatorCandidate>& emulatorCandidates() {
  static const QList<EmulatorCandidate> list = {
      {"retroarch", {"retroarch", "retroarch.exe"}},
      {"dolphin", {"dolphin-emu", "dolphin-emu-qt2", "Dolphin.exe"}},
      {"pcsx2", {"pcsx2", "pcsx2-qt", "pcsx2-qtx64", "pcsx2-qtx64-avx2", "pcsx2-qtx64-sse4", "pcsx2-qtx64-sse2", "pcsx2.exe", "pcsx2-qtx64.exe", "pcsx2-qtx64-avx2.exe", "pcsx2-qtx64-sse4.exe"}},
      {"duckstation", {"duckstation-qt", "duckstation-nogui", "duckstation.exe"}},
      {"ppsspp", {"PPSSPPSDL", "ppsspp", "PPSSPPWindows64.exe", "PPSSPPWindows.exe"}},
      {"rpcs3", {"rpcs3", "rpcs3.exe"}},
      {"cemu", {"Cemu", "cemu", "Cemu.exe"}},
      {"ryujinx", {"Ryujinx", "ryujinx", "Ryujinx.exe"}},
      {"melonds", {"melonDS", "melonds", "melonDS.exe"}},
      {"mgba", {"mgba-qt", "mGBA", "mGBA.exe", "mgba.exe"}},
      {"azahar", {"azahar", "azahar.exe"}},
      {"xemu", {"xemu", "xemu.exe"}},
      {"flycast", {"flycast", "flycast.exe"}},
      {"vita3k", {"Vita3K", "vita3k", "Vita3K.exe"}},
  };
  return list;
}

QVariantList detectEmulatorPaths(const rancha::Settings& settings) {
  QStringList dirs;
  const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (!dataHome.isEmpty()) {
    dirs << dataHome + QStringLiteral("/flatpak/exports/bin");
    dirs << QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/bin");
  }
  dirs << QStringLiteral("/var/lib/flatpak/exports/bin");
  dirs << QDir::homePath() + QStringLiteral("/.local/bin");
  dirs << QStringLiteral("/usr/local/bin");
  dirs << QStringLiteral("/usr/bin");
  dirs << QStringLiteral("/snap/bin");
  QVariantList out;
  for (const EmulatorCandidate& candidate : emulatorCandidates()) {
    QString found;
    for (const QString& name : candidate.names) {
      found = QStandardPaths::findExecutable(name, dirs);
      if (!found.isEmpty()) break;
    }
    if (found.isEmpty()) continue;
#ifdef Q_OS_WIN
    found = QDir::toNativeSeparators(found);
#endif
    const QString presetId = QString::fromLatin1(candidate.preset);
    const rancha::EmulatorPreset* preset = rancha::findPreset(candidate.preset);
    if (!preset) continue;
    bool added = false;
    for (const rancha::EmulatorProfile& profile : settings.emulators) {
      if (profile.exe == found.toStdString()) { added = true; break; }
    }
    out.push_back(QVariantMap{{QStringLiteral("preset"), presetId},
                              {QStringLiteral("name"), QString::fromStdString(preset->name)},
                              {QStringLiteral("path"), found},
                              {QStringLiteral("added"), added}});
  }
  return out;
}

nlohmann::json profileJson(const rancha::EmulatorProfile& p) {
  return nlohmann::json{{"id", p.id},     {"name", p.name},           {"preset", p.preset}, {"exe", p.exe},
                        {"args", p.args}, {"retroarch", p.retroarch}, {"entry", p.entry}};
}

}  // namespace

SettingsBridge::SettingsBridge(QObject* parent) : QObject(parent) {
  reload();
  migrateEmulators();
}

void SettingsBridge::migrateEmulators() {
  if (settings_.emulators.size() < 2) return;
  std::vector<rancha::EmulatorProfile> kept;
  std::unordered_map<std::string, std::string> byProgram;
  std::vector<std::pair<std::string, std::string>> removed;  // dropped profile id -> kept profile id
  for (const auto& p : settings_.emulators) {
    const std::string key = programKey(p.exe);
    if (!key.empty()) {
      const auto found = byProgram.find(key);
      if (found != byProgram.end()) {
        removed.emplace_back(p.id, found->second);
        continue;
      }
      byProgram.emplace(key, p.id);
    }
    kept.push_back(p);
  }
  if (removed.empty()) return;
  try {
    const auto paths = rancha::dataPaths();
    rancha::db::Database db(paths.library());
    rancha::ItemRepository repo(db);
    for (const auto& item : repo.listItems()) {
      if (!item.emulator) continue;
      for (const auto& [from, to] : removed) {
        if (*item.emulator != from) continue;
        rancha::ItemPatch patch;
        patch.emulator = rancha::Nullable(to);
        repo.updateItem(item.id, patch);
        break;
      }
    }
  } catch (const std::exception& error) {
    qWarning("Could not move the games of a duplicate emulator to the kept one: %s", error.what());
  }
  saveEmulators(kept);
}

void SettingsBridge::reload() {
  if (auto* store = sharedSettingsStoreOrNull()) settings_ = store->get();
}

void SettingsBridge::save(const char* key, const nlohmann::json& value) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    settings_ = store->update(nlohmann::json{{key, value}});
  } catch (const std::exception& error) {
    qWarning("Could not save the settings: %s", error.what());
  }
  emit changed();
}

void SettingsBridge::setUiScale(int value) { save("uiScale", value); }
void SettingsBridge::setCardSize(int value) { save("cardSize", value); }
QVariantMap SettingsBridge::sectionViewModes() const {
  QVariantMap out;
  for (const auto& [key, mode] : settings_.sectionViewModes)
    out.insert(QString::fromStdString(key), QString::fromStdString(mode));
  return out;
}
QVariantMap SettingsBridge::sectionCardSizes() const {
  QVariantMap out;
  for (const auto& [key, size] : settings_.sectionCardSizes)
    out.insert(QString::fromStdString(key), size);
  return out;
}
void SettingsBridge::setSectionViewMode(const QString& key, const QString& mode) {
  if (key.trimmed().isEmpty()) return;
  if (mode != QLatin1String("covers") && mode != QLatin1String("compact") && mode != QLatin1String("list")) return;
  nlohmann::json modes = nlohmann::json::object();
  for (const auto& entry : settings_.sectionViewModes) modes[entry.first] = entry.second;
  modes[key.toStdString()] = mode.toStdString();
  save("sectionViewModes", modes);
}
void SettingsBridge::setSectionCardSize(const QString& key, int value) {
  if (key.trimmed().isEmpty()) return;
  nlohmann::json sizes = nlohmann::json::object();
  for (const auto& entry : settings_.sectionCardSizes) sizes[entry.first] = entry.second;
  sizes[key.toStdString()] = value;
  save("sectionCardSizes", sizes);
}
void SettingsBridge::setSounds(bool value) { save("sounds", value); }
void SettingsBridge::setSidebarCollapsed(bool value) { save("sidebarCollapsed", value); }
QStringList SettingsBridge::sidebarHiddenSections() const {
  QStringList out;
  for (const auto& id : settings_.sidebarHiddenSections) out << QString::fromStdString(id);
  return out;
}
void SettingsBridge::setSectionHidden(const QString& id, bool hidden) {
  static const QStringList builtIns = {QStringLiteral("games"), QStringLiteral("reading"), QStringLiteral("video"),
                                       QStringLiteral("apps"), QStringLiteral("music")};
  if (!builtIns.contains(id)) return;
  std::vector<std::string> list = settings_.sidebarHiddenSections;
  const std::string key = id.toStdString();
  const auto at = std::find(list.begin(), list.end(), key);
  if (hidden) {
    if (at == list.end()) list.push_back(key);
  } else if (at != list.end()) {
    list.erase(at);
  }
  nlohmann::json array = nlohmann::json::array();
  for (const auto& entry : list) array.push_back(entry);
  save("sidebarHiddenSections", array);
}
void SettingsBridge::setSoundPack(const QString& value) { save("soundPack", value.toStdString()); }
void SettingsBridge::setAutoBackup(bool value) { save("autoBackup", value); }
void SettingsBridge::setCleanOldDownloads(bool value) { save("cleanOldDownloads", value); }
void SettingsBridge::setUpdateAutoCheck(bool value) { save("updateAutoCheck", value); }
void SettingsBridge::setReaderLayout(const QString& value) { save("readerLayout", value.toStdString()); }
void SettingsBridge::setReaderFit(const QString& value) { save("readerFit", value.toStdString()); }
void SettingsBridge::setReaderDirection(const QString& value) { save("readerDirection", value.toStdString()); }
void SettingsBridge::setReaderPageTurn(const QString& value) { save("readerPageTurn", value.toStdString()); }
void SettingsBridge::setReaderPageTurnSpeed(const QString& value) { save("readerPageTurnSpeed", value.toStdString()); }
void SettingsBridge::setReaderPageTurnEffects(bool value) { save("readerPageTurnEffects", value); }
void SettingsBridge::setReaderCoverAlone(bool value) { save("readerCoverAlone", value); }
void SettingsBridge::setReaderHideBars(bool value) { save("readerHideBars", value); }
void SettingsBridge::setMusicOverlay(const QString& value) { save("musicOverlay", value.toStdString()); }
void SettingsBridge::setMusicCorner(const QString& value) { save("musicCorner", value.toStdString()); }
void SettingsBridge::setMusicAutoplayNext(bool value) { save("musicAutoplayNext", value); }
// Playback options are read by the player from the same settings store; tell it to pick them up at once.
static void reloadMusicPlayer() {
  if (MusicPlayer* player = MusicPlayer::instance()) player->reloadSettings();
}
void SettingsBridge::setMusicReplayGain(const QString& value) { save("musicReplayGain", value.toStdString()); reloadMusicPlayer(); }
void SettingsBridge::setMusicLyricSize(const QString& value) { save("musicLyricSize", value.toStdString()); }
void SettingsBridge::setMusicGapless(bool value) { save("musicGapless", value); reloadMusicPlayer(); }
void SettingsBridge::setMusicShowQueue(bool value) { save("musicShowQueue", value); }
void SettingsBridge::setMusicShowLyrics(bool value) { save("musicShowLyrics", value); }
void SettingsBridge::setBigPictureShowLyrics(bool value) { save("bigPictureShowLyrics", value); }
void SettingsBridge::setMiniPlayerOn(bool value) { save("miniPlayerOn", value); }
void SettingsBridge::setMusicPlayerHidden(bool value) { save("musicPlayerHidden", value); }
void SettingsBridge::setMusicUseQueue(bool value) { save("musicUseQueue", value); }
void SettingsBridge::setMusicQueueWidth(int value) { save("musicQueueWidth", value); }
void SettingsBridge::setMusicNowWidth(int value) { save("musicNowWidth", value); }
void SettingsBridge::setMusicCrossfade(int value) { save("musicCrossfade", value); reloadMusicPlayer(); }
void SettingsBridge::setMusicAudioDevice(const QString& value) { save("musicAudioDevice", value.toStdString()); reloadMusicPlayer(); }
void SettingsBridge::setMusicAudioExclusive(bool value) { save("musicAudioExclusive", value); reloadMusicPlayer(); }
void SettingsBridge::setMusicEqualizer(const QString& value) { save("musicEqualizer", value.toStdString()); reloadMusicPlayer(); }
void SettingsBridge::setGamepadNavigation(bool value) { save("gamepadNavigation", value); }
void SettingsBridge::setGamepadOpenBigPicture(bool value) { save("gamepadOpenBigPicture", value); }
void SettingsBridge::setGamepadGlyphs(const QString& value) { save("gamepadGlyphs", value.toStdString()); }
void SettingsBridge::setGamepadConfirm(const QString& value) { save("gamepadConfirm", value.toStdString()); }
void SettingsBridge::setGamepadPreset(const QString& value) { save("gamepadPreset", value.toStdString()); }
void SettingsBridge::setGamepadMapping(const QString& value) { save("gamepadMapping", value.toStdString()); }
void SettingsBridge::setGamepadVibration(bool value) { save("gamepadVibration", value); }
void SettingsBridge::setGamepadVibrationStrength(int value) { save("gamepadVibrationStrength", value); }
void SettingsBridge::setGamepadDeadzone(int value) { save("gamepadDeadzone", value); }
void SettingsBridge::setMusicLyricsAutoFetch(bool value) { save("musicLyricsAutoFetch", value); }
void SettingsBridge::setMusicWatchFolders(bool value) { save("musicWatchFolders", value); }
void SettingsBridge::setMusicTrackNotifications(bool value) { save("musicTrackNotifications", value); }
void SettingsBridge::setMusicRowHeight(int value) { save("musicRowHeight", value); }
void SettingsBridge::setMusicRowStripes(bool value) { save("musicRowStripes", value); }

QStringList SettingsBridge::musicLyricSources() const {
  QStringList ids;
  for (const auto& id : settings_.musicLyricSources) ids.append(QString::fromStdString(id));
  return ids;
}

void SettingsBridge::setMusicLyricSources(const QStringList& value) {
  nlohmann::json array = nlohmann::json::array();
  for (const QString& id : value) array.push_back(id.toStdString());
  save("musicLyricSources", array);  // the store keeps known ids only, each once
}

QVariantList SettingsBridge::lyricSourceChoices() const {
  QVariantList list;
  for (const auto& id : rancha::defaultLyricSourceOrder()) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(id);
    m[QStringLiteral("name")] = QString::fromStdString(rancha::lyricSourceName(id));
    list.append(m);
  }
  return list;
}
void SettingsBridge::setCloseToTray(bool value) { save("closeToTray", value); }
void SettingsBridge::setMinimizeToTray(bool value) { save("minimizeToTray", value); }
void SettingsBridge::setStartInTray(bool value) {
  save("startInTray", value);
  if (settings_.startWithSystem) Autostart::apply(true, settings_.startInTray || settings_.startMinimized);
}
void SettingsBridge::setStartMinimized(bool value) {
  save("startMinimized", value);
  if (settings_.startWithSystem) Autostart::apply(true, settings_.startInTray || settings_.startMinimized);
}
void SettingsBridge::setStartWithSystem(bool value) {
  save("startWithSystem", value);
  Autostart::apply(settings_.startWithSystem, settings_.startInTray || settings_.startMinimized);
}
void SettingsBridge::setShowTrayIcon(bool value) {
  save("showTrayIcon", value);
  if (TrayBridge* tray = TrayBridge::instance()) tray->applySettings();
}
void SettingsBridge::setGameEndNotifications(bool value) { save("gameEndNotifications", value); }
void SettingsBridge::setSteamGridDbKey(const QString& value) { save("steamGridDbKey", value.toStdString()); }
void SettingsBridge::setTmdbKey(const QString& value) { save("tmdbKey", value.toStdString()); }
void SettingsBridge::setVideoPlayerChoice(const QString& value) { save("videoPlayerChoice", value.toStdString()); }
void SettingsBridge::setVideoExternalPlayer(const QString& value) { save("videoExternalPlayer", value.toStdString()); }
void SettingsBridge::setVideoExternalArgs(const QString& value) { save("videoExternalArgs", value.toStdString()); }
void SettingsBridge::setSubdlApiKey(const QString& value) { save("subdlApiKey", value.toStdString()); }

void SettingsBridge::resetAppearance() {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  settings_ = store->reset();
  emit changed();
}

// ---- Settings > Emulators (EmulatorsPanel.tsx)

QVariantList SettingsBridge::emulators() const {
  QVariantList list;
  for (const auto& p : settings_.emulators) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(p.id);
    m[QStringLiteral("name")] = QString::fromStdString(p.name);
    m[QStringLiteral("preset")] = QString::fromStdString(p.preset);
    m[QStringLiteral("exe")] = QString::fromStdString(p.exe);
    m[QStringLiteral("args")] = QString::fromStdString(p.args);
    m[QStringLiteral("retroarch")] = p.retroarch;
    m[QStringLiteral("entry")] = QString::fromStdString(p.entry);
    list.append(m);
  }
  return list;
}

QVariantList SettingsBridge::emulatorPresets() const {
  QVariantList list;
  for (const auto& preset : rancha::emulatorPresets()) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(preset.id);
    m[QStringLiteral("name")] = QString::fromStdString(preset.name);
    m[QStringLiteral("systems")] = QString::fromStdString(preset.systems);
    list.append(m);
  }
  return list;
}

QString SettingsBridge::saveEmulators(const std::vector<rancha::EmulatorProfile>& profiles) {
  nlohmann::json array = nlohmann::json::array();
  for (const auto& p : profiles) array.push_back(profileJson(p));
  // The store silently drops a profile it cannot keep (an empty name, a line break, a ".." in the main file...):
  // checked first, so a typo never removes an emulator.
  if (rancha::sanitizeEmulators(array, {}).size() != profiles.size()) {
    emit changed();  // the fields show the saved values again
    return QStringLiteral(
        "This value cannot be used: the name may not be empty, nothing may contain a line break, and the main file "
        "must be a plain path inside the game folder (no drive letter, no leading slash, no \"..\").");
  }
  save("emulators", array);
  return {};
}

QString SettingsBridge::addEmulator(const QString& presetId, const QString& exe) {
  if (settings_.emulators.size() >= rancha::kMaxEmulators)
    return QStringLiteral("There can be at most %1 emulators.").arg(static_cast<int>(rancha::kMaxEmulators));
  const std::string key = programKey(exe.toStdString());
  const std::string presetKey = presetId.toStdString();
  for (const auto& p : settings_.emulators) {
    if (!key.empty() && programKey(p.exe) == key) return QStringLiteral("This emulator is already in the list.");
    // One waiting entry per preset, so cancelling the program picker twice does not pile up empty rows.
    if (key.empty() && p.preset == presetKey && p.exe.empty()) return {};
  }
  const rancha::EmulatorPreset* preset = rancha::findPreset(presetId.toStdString());
  if (!preset) preset = &rancha::emulatorPresets().front();
  rancha::EmulatorProfile profile = rancha::newProfile(*preset, settings_.emulators);
  profile.exe = exe.toStdString();
  auto profiles = settings_.emulators;
  profiles.push_back(profile);
  return saveEmulators(profiles);
}

QString SettingsBridge::changeEmulator(const QString& id, const QString& field, const QString& value) {
  auto profiles = settings_.emulators;
  const auto found = std::find_if(profiles.begin(), profiles.end(),
                                  [&](const rancha::EmulatorProfile& p) { return p.id == id.toStdString(); });
  if (found == profiles.end()) return {};
  const std::string text = value.toStdString();
  if (field == QLatin1String("name")) found->name = text;
  else if (field == QLatin1String("exe")) {
    const std::string key = programKey(text);
    if (!key.empty()) {
      for (const auto& p : profiles) {
        if (p.id == found->id) continue;
        if (!p.exe.empty() && programKey(p.exe) == key)
          return QStringLiteral("This program is already used by another emulator.");
      }
    }
    found->exe = text;
  }
  else if (field == QLatin1String("args")) found->args = text;
  else if (field == QLatin1String("entry")) found->entry = text;
  else return {};
  if (profiles == settings_.emulators) return {};
  return saveEmulators(profiles);
}

void SettingsBridge::removeEmulator(const QString& id) {
  auto profiles = settings_.emulators;
  profiles.erase(std::remove_if(profiles.begin(), profiles.end(),
                                [&](const rancha::EmulatorProfile& p) { return p.id == id.toStdString(); }),
                 profiles.end());
  if (profiles.size() != settings_.emulators.size()) saveEmulators(profiles);
}

QVariantList SettingsBridge::detectEmulators() const { return detectEmulatorPaths(settings_); }

QString SettingsBridge::addDetectedEmulators() {
  reload();
  for (const QVariant& item : detectEmulatorPaths(settings_)) {
    const QVariantMap map = item.toMap();
    if (map.value(QStringLiteral("added")).toBool()) continue;
    const QString preset = map.value(QStringLiteral("preset")).toString();
    const QString path = map.value(QStringLiteral("path")).toString();
    const rancha::EmulatorPreset* known = rancha::findPreset(preset.toStdString());
    if (!known) continue;
    // An emulator of the same kind that has no program yet gets it; otherwise a new one is added.
    const auto waiting = std::find_if(settings_.emulators.begin(), settings_.emulators.end(),
                                      [&](const rancha::EmulatorProfile& p) {
                                        return p.preset == known->id && p.exe.empty();
                                      });
    const QString problem = waiting != settings_.emulators.end()
                                ? changeEmulator(QString::fromStdString(waiting->id), QStringLiteral("exe"), path)
                                : addEmulator(preset, path);
    if (problem != QString()) return problem;
    reload();
  }
  return {};
}

int SettingsBridge::uiScaleAtStart() const {
  const QVariant v = QCoreApplication::instance() ? QCoreApplication::instance()->property("ranchaStartScale")
                                                  : QVariant();
  return v.isValid() ? v.toInt() : settings_.uiScale;
}

void SettingsBridge::restartApp() {
  // Interface size is Qt's QT_SCALE_FACTOR, read only while the app starts: start a new copy, then quit.
  const QString exe = AppInstall::programPath();  // an installed AppImage: start the image, not its mounted copy
  SingleInstance::releaseForHandoff();
  if (AppInstall::launchDetached(exe, QFileInfo(exe).absolutePath())) {
    QCoreApplication::quit();
  } else {
    SingleInstance::reclaimAfterFailedHandoff();
  }
}
