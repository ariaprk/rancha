#include "SettingsAccess.h"

#include <QDebug>

#include "rancha/data_paths.h"

rancha::SettingsStore* sharedSettingsStoreOrNull() {
  static std::unique_ptr<rancha::SettingsStore> store = [] {
    try {
      return std::make_unique<rancha::SettingsStore>(rancha::dataPaths().settings());
    } catch (const std::exception& error) {
      qWarning("Could not open the settings file, using the defaults: %s", error.what());
      return std::unique_ptr<rancha::SettingsStore>();
    }
  }();
  return store.get();
}
