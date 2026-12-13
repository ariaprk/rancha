#pragma once
// The Wine/Proton side shared by GamingBridge (Settings > Linux gaming, the game editor) and LibraryModel::launch
// (R10a). There is ONE GamingStore for the whole app, so the prefix remembered at a game's first start is never undone
// by the settings screen saving its own older copy of gaming.json (the same reason as SettingsAccess.h).
#include <string>
#include <vector>

#include "rancha/gaming_settings.h"
#include "rancha/wine.h"

/// The app's one GamingStore (gaming.json). nullptr when the data folder cannot be used (the defaults are used then).
rancha::GamingStore* sharedGamingStoreOrNull();
/// This user's folders (home, XDG folders, STEAM_EXTRA_COMPAT_TOOLS_PATHS).
rancha::WineHost currentWineHost();
/// The Wine/Proton builds on this PC: the folders of Rancha, Heroic, Steam, Lutris and Bottles, the builds added by
/// hand, plus the distribution's own `wine` (named by `wine --version`). Usable ones only, sorted.
std::vector<rancha::WineBuild> installedWineBuilds(const rancha::WineHost& host, const rancha::GamingSettings& gaming,
                                                   const rancha::WineFs& fs);
/// Rancha's own tools folder changed (a download was installed or removed, R10b): the next ensureScanned looks again.
void noteToolsChanged();
int toolsGeneration();
/// umu-run when it is installed (PATH, Rancha's download, Heroic's copy), "" = not installed.
std::string installedUmuRun(const rancha::WineHost& host, const rancha::WineFs& fs);
