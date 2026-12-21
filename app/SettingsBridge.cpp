#include "SettingsBridge.h"

#include <QCoreApplication>
#include <QProcess>
#include <QVariant>

#include <QVariantMap>

#include <algorithm>

#include "Autostart.h"
#include "SettingsAccess.h"
#include "TrayBridge.h"
#include "rancha/emulators.h"
#include "rancha/lyric_sources.h"

namespace {

nlohmann::json profileJson(const rancha::EmulatorProfile& p) {
  return nlohmann::json{{"id", p.id},     {"name", p.name},           {"preset", p.preset}, {"exe", p.exe},
                        {"args", p.args}, {"retroarch", p.retroarch}, {"entry", p.entry}};
}

}  // namespace

SettingsBridge::SettingsBridge(QObject* parent) : QObject(parent) { reload(); }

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
void SettingsBridge::setSounds(bool value) { save("sounds", value); }
void SettingsBridge::setSidebarCollapsed(bool value) { save("sidebarCollapsed", value); }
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
void SettingsBridge::setMusicOverlay(const QString& value) { save("musicOverlay", value.toStdString()); }
void SettingsBridge::setMusicCorner(const QString& value) { save("musicCorner", value.toStdString()); }
void SettingsBridge::setMusicAutoplayNext(bool value) { save("musicAutoplayNext", value); }
void SettingsBridge::setMusicReplayGain(const QString& value) { save("musicReplayGain", value.toStdString()); }
void SettingsBridge::setMusicLyricSize(const QString& value) { save("musicLyricSize", value.toStdString()); }
void SettingsBridge::setMusicGapless(bool value) { save("musicGapless", value); }
void SettingsBridge::setMusicShowQueue(bool value) { save("musicShowQueue", value); }
void SettingsBridge::setMusicShowLyrics(bool value) { save("musicShowLyrics", value); }
void SettingsBridge::setMusicUseQueue(bool value) { save("musicUseQueue", value); }
void SettingsBridge::setMusicQueueWidth(int value) { save("musicQueueWidth", value); }
void SettingsBridge::setMusicNowWidth(int value) { save("musicNowWidth", value); }
void SettingsBridge::setMusicCrossfade(int value) { save("musicCrossfade", value); }
void SettingsBridge::setMusicLyricsAutoFetch(bool value) { save("musicLyricsAutoFetch", value); }
void SettingsBridge::setMusicWatchFolders(bool value) { save("musicWatchFolders", value); }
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
  if (settings_.startWithSystem) Autostart::apply(true, settings_.startInTray);
}
void SettingsBridge::setStartWithSystem(bool value) {
  save("startWithSystem", value);
  Autostart::apply(settings_.startWithSystem, settings_.startInTray);
}
void SettingsBridge::setShowTrayIcon(bool value) {
  save("showTrayIcon", value);
  if (TrayBridge* tray = TrayBridge::instance()) tray->applySettings();
}
void SettingsBridge::setSteamGridDbKey(const QString& value) { save("steamGridDbKey", value.toStdString()); }
void SettingsBridge::setTmdbKey(const QString& value) { save("tmdbKey", value.toStdString()); }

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
  else if (field == QLatin1String("exe")) found->exe = text;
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

int SettingsBridge::uiScaleAtStart() const {
  const QVariant v = QCoreApplication::instance() ? QCoreApplication::instance()->property("ranchaStartScale")
                                                  : QVariant();
  return v.isValid() ? v.toInt() : settings_.uiScale;
}

void SettingsBridge::restartApp() {
  // Interface size is Qt's QT_SCALE_FACTOR, read only while the app starts: start a new copy, then quit.
  QString exe = qEnvironmentVariable("APPIMAGE");  // an AppImage: start the image, not its mounted copy
  if (exe.isEmpty()) exe = QCoreApplication::applicationFilePath();
  if (QProcess::startDetached(exe, QCoreApplication::arguments().mid(1))) QCoreApplication::quit();
}
