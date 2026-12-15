#pragma once
// One SettingsStore shared by every bridge class (ThemeBridge, SettingsBridge, BackupBridge),
// so a change saved by one is immediately visible to the others — two independent copies of
// settings.json in memory would let one bridge's update silently undo another's.
#include <memory>

#include "rancha/settings.h"

/// The app's one SettingsStore. Built on first use (reads settings.json, or the data folder
/// cannot be used and a null store stands in - see sharedSettingsStoreOrNull()).
rancha::SettingsStore* sharedSettingsStoreOrNull();
