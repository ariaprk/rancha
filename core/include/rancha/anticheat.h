#pragma once
// Anti-cheat warning (R10). AreWeAntiCheatYet's games.json (MIT) says whether a Windows game's anti-cheat works on
// Linux. The app downloads it at runtime and caches it on disk (dataPaths().antiCheatCache()); it is never bundled.
// This file is plain data + matching, no networking.
#include <optional>
#include <string>
#include <vector>

namespace rancha {

struct AntiCheatEntry {
  std::string name;
  std::string slug;
  std::string status;  // Supported, Running, Planned, Broken, Denied
  std::vector<std::string> antiCheats;
  std::string steamId;
};

inline constexpr const char* kAntiCheatUrl =
    "https://raw.githubusercontent.com/AreWeAntiCheatYet/AreWeAntiCheatYet/HEAD/games.json";
inline constexpr long long kAntiCheatMaxBytes = 16ll * 1024 * 1024;
// The cached copy is refreshed when older than this many days.
inline constexpr int kAntiCheatMaxAgeDays = 7;

// Parses games.json. Entries without a name or status are skipped; text that isn't a JSON list gives an empty list.
std::vector<AntiCheatEntry> parseAntiCheatList(const std::string& json);

// Lowercase ASCII letters and digits only ("Halo: The Master Chief Collection" -> "halothemasterchiefcollection").
std::string antiCheatKey(const std::string& name);

// Finds a game by Steam app id first, then by exact name key (no fuzzy matching, so no false warnings).
std::optional<AntiCheatEntry> findAntiCheat(const std::vector<AntiCheatEntry>& list, const std::string& name,
                                            const std::string& steamId = {});

// True when the status means online play probably doesn't work on Linux (Broken, Denied, Planned).
bool antiCheatBlocks(const std::string& status);

}  // namespace rancha
