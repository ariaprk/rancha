#pragma once
// winetricks per prefix (R10): install verbs (vcrun2022, d3dx9, ...) in one game's prefix, with that game's own
// Wine/Proton build. Proton is driven through umu-run when the game uses umu ("umu-run winetricks ..."), otherwise
// winetricks gets WINE/WINESERVER from the build. protontricks is not used: it only knows Steam games' prefixes.
// "Known fixes" are the verbs a game lists in its options (WineOptions::verbs): the ones winetricks.log doesn't list
// yet are installed before the game starts. Nothing here runs a process; the app does.
#include <string>
#include <string_view>
#include <vector>

#include "rancha/wine.h"

namespace rancha {

inline constexpr std::size_t kMaxVerbs = 32;
inline constexpr std::size_t kMaxVerbLength = 64;

/// A winetricks verb Rancha passes on: lowercase letters, digits and _ . = - (not first), at most 64 characters
/// ("vcrun2022", "d3dx9_43", "win10", "vd=1280x720"). Anything else could be read as an option or a file.
bool isWinetricksVerb(std::string_view verb);

/// The verbs in a text, split on spaces and commas; invalid ones and repeats are dropped, at most kMaxVerbs.
std::vector<std::string> splitVerbs(std::string_view text);

/// The verbs winetricks has already installed, from the prefix's winetricks.log (one verb per line).
std::vector<std::string> installedVerbs(std::string_view winetricksLog);

/// The wanted verbs that winetricks.log doesn't list, in the wanted order.
std::vector<std::string> pendingVerbs(const std::vector<std::string>& wanted, std::string_view winetricksLog);

/// Proton's own wine/wineserver (files/bin, or dist/bin in old builds); "" when not found.
std::string protonToolBin(const WineBuild& build, const WineFs& fs, std::string_view tool);

struct WinetricksRun {
  std::string command;
  std::vector<std::string> args;
  EnvVars env;
  std::string prefixFolder;  // where winetricks.log lives (the folder that holds drive_c)
  bool operator==(const WinetricksRun&) const = default;
};

/// How to run winetricks for these verbs in this game's prefix. `winetricks` = its path ("" = not installed),
/// `umuRun` = "" when umu is off or not installed. Throws LaunchError when winetricks, the verbs or Proton's wine are
/// missing.
WinetricksRun buildWinetricksRun(const std::vector<std::string>& verbs, const WineBuild& build,
                                 const WineOptions& options, const std::string& prefix,
                                 const std::string& steamClient, const std::string& winetricks,
                                 const std::string& umuRun, const WineFs& fs);

}  // namespace rancha
