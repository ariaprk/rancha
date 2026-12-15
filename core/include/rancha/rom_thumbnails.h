#pragma once
// ROM covers (R10): pictures of one game from libretro-thumbnails (github.com/libretro-thumbnails, one repo per
// console). Three kinds: box art, title screen and in-game snap. The pictures are fetched at runtime, one at a time,
// the way RetroArch does; nothing is bundled (the repos carry no licence file). Plain URL building, no networking.
#include <string>
#include <string_view>
#include <vector>

namespace rancha {

enum class RomThumbKind { Boxart, Title, Snap };

struct RomThumb {
  RomThumbKind kind;
  std::string repo;  // "Sony_-_PlayStation"
  std::string name;  // "Crash Bandicoot (USA)"
  std::string url;   // https://raw.githubusercontent.com/libretro-thumbnails/<repo>/master/Named_Boxarts/<name>.png
};

inline constexpr const char* kRomThumbHost = "raw.githubusercontent.com";
inline constexpr std::size_t kMaxRomThumbBytes = 8 * 1024 * 1024;

// The libretro-thumbnails repos for a RetroArch system id ("psx"), best first; empty when there is none (or the
// thumbnails are named in a way a ROM file name can't match, like arcade romsets).
std::vector<std::string> romThumbRepos(std::string_view systemId);

// "Crash Bandicoot (USA).cue" -> "Crash Bandicoot (USA)": the file name without folder and extension.
std::string romThumbGameName(std::string_view romPath);

// libretro's rule: each of & * / : ` < > ? \ | becomes _ ("Q*bert" -> "Q_bert").
std::string romThumbFileName(std::string_view gameName);

const char* romThumbFolder(RomThumbKind kind);  // "Named_Boxarts", "Named_Titles", "Named_Snaps"
const char* romThumbKindId(RomThumbKind kind);  // "boxart", "title", "snap"

// Every URL to try for this ROM: each repo x each kind, exact name first, then the name without [..] tags
// ("Game (USA) [b]" -> "Game (USA)"). Empty when the system has no repo or the name is empty.
std::vector<RomThumb> romThumbCandidates(std::string_view systemId, std::string_view romPath);

}  // namespace rancha
