#include "SettingsBridge.h"

#include "SettingsAccess.h"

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
void SettingsBridge::setAutoBackup(bool value) { save("autoBackup", value); }
void SettingsBridge::setReaderLayout(const QString& value) { save("readerLayout", value.toStdString()); }
void SettingsBridge::setReaderFit(const QString& value) { save("readerFit", value.toStdString()); }
void SettingsBridge::setReaderDirection(const QString& value) { save("readerDirection", value.toStdString()); }
void SettingsBridge::setMusicOverlay(const QString& value) { save("musicOverlay", value.toStdString()); }
void SettingsBridge::setMusicCorner(const QString& value) { save("musicCorner", value.toStdString()); }
void SettingsBridge::setMusicAutoplayNext(bool value) { save("musicAutoplayNext", value); }
void SettingsBridge::setSteamGridDbKey(const QString& value) { save("steamGridDbKey", value.toStdString()); }
void SettingsBridge::setTmdbKey(const QString& value) { save("tmdbKey", value.toStdString()); }

void SettingsBridge::resetAppearance() {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  settings_ = store->reset();
  emit changed();
}
