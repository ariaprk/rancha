// Port of src/shared/emulators.ts (presets, ROM helpers), src/main/emulatorLaunch.ts and runWithEmulator of
// src/main/ipc.ts. See emulators.h.
#include "rancha/emulators.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <system_error>

#include "rancha/launch.h"
#include "rancha/wine.h"

namespace rancha {
namespace {

constexpr auto npos = std::string_view::npos;

char lowerChar(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = lowerChar(c);
  return out;
}

bool isBlank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

std::string trim(std::string_view text) {
  std::size_t start = 0;
  std::size_t stop = text.size();
  while (start < stop && isBlank(text[start])) ++start;
  while (stop > start && isBlank(text[stop - 1])) --stop;
  return std::string(text.substr(start, stop - start));
}

bool startsWith(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }
bool endsWith(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

// Stands in for String.localeCompare on file names: case is ignored first, then the exact text decides.
// (Not the full ICU order, which only matters for names that differ in punctuation.)
bool nameLess(const std::string& a, const std::string& b) {
  const std::string la = lower(a);
  const std::string lb = lower(b);
  if (la != lb) return la < lb;
  return a < b;
}

bool isSeparator(char c, Platform platform) { return c == '/' || (platform == Platform::Windows && c == '\\'); }

// node:path join for the two cases used here: a folder and one more name.
std::string join(const std::string& dir, const std::string& name, Platform platform) {
  if (dir.empty()) return name;
  if (isSeparator(dir.back(), platform)) return dir + name;
  return dir + (platform == Platform::Windows ? '\\' : '/') + name;
}

// pattern.split(/[\\/]+/).filter(segment => segment !== '')
std::vector<std::string> patternParts(std::string_view pattern) {
  std::vector<std::string> parts;
  std::string current;
  for (char c : pattern) {
    if (c == '/' || c == '\\') {
      if (!current.empty()) parts.push_back(std::move(current));
      current.clear();
    } else {
      current += c;
    }
  }
  if (!current.empty()) parts.push_back(std::move(current));
  return parts;
}

// '*' = any run of characters; everything else is compared without regard to (ASCII) case, like the /i regex.
bool globMatch(std::string_view pattern, std::string_view name) {
  std::size_t p = 0;
  std::size_t n = 0;
  std::size_t star = npos;
  std::size_t mark = 0;
  while (n < name.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      mark = n;
    } else if (p < pattern.size() && lowerChar(pattern[p]) == lowerChar(name[n])) {
      ++p;
      ++n;
    } else if (star != npos) {
      p = star + 1;
      n = ++mark;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

// /_libretro\.(dll|so|dylib)$/i: the length of the ending, 0 when there is none.
std::size_t coreSuffixLength(std::string_view name) {
  const std::string low = lower(name);
  for (std::string_view suffix : {"_libretro.dll", "_libretro.so", "_libretro.dylib"})
    if (endsWith(low, suffix)) return suffix.size();
  return 0;
}

// Which cores usually play which ROM extension (the first names are the usual choices). From memory, as in the
// original; only cores that are actually installed are suggested, matched by the start of their name.
const std::map<std::string, std::vector<std::string>>& coreHints() {
  static const std::map<std::string, std::vector<std::string>> hints = {
      {"nes", {"fceumm", "nestopia", "mesen"}},
      {"sfc", {"snes9x", "bsnes"}},
      {"smc", {"snes9x", "bsnes"}},
      {"gb", {"gambatte", "mgba"}},
      {"gbc", {"gambatte", "mgba"}},
      {"gba", {"mgba", "vba_next", "vbam"}},
      {"n64", {"mupen64plus_next", "parallel_n64"}},
      {"z64", {"mupen64plus_next", "parallel_n64"}},
      {"v64", {"mupen64plus_next", "parallel_n64"}},
      {"nds", {"melonds", "desmume"}},
      {"gcm", {"dolphin"}},
      {"rvz", {"dolphin"}},
      {"gcz", {"dolphin"}},
      {"wbfs", {"dolphin"}},
      {"wad", {"dolphin"}},
      {"cue", {"swanstation", "pcsx_rearmed", "mednafen_psx"}},
      {"chd", {"swanstation", "pcsx_rearmed", "mednafen_psx", "pcsx2", "lrps2"}},
      {"pbp", {"ppsspp", "swanstation", "pcsx_rearmed"}},
      {"cso", {"ppsspp"}},
      {"iso", {"pcsx2", "lrps2", "ppsspp", "dolphin", "swanstation", "pcsx_rearmed"}},
  };
  return hints;
}

// "{rom}" etc. replaced in one pass (/\{(rom|core|romdir|romname|entry)\}/g); any other braces stay as they are.
std::string fillWord(std::string_view word, const std::vector<std::pair<std::string_view, std::string>>& values) {
  std::string out;
  std::size_t i = 0;
  while (i < word.size()) {
    if (word[i] == '{') {
      const std::size_t close = word.find('}', i + 1);
      if (close != npos) {
        const std::string_view key = word.substr(i + 1, close - i - 1);
        const auto value = std::find_if(values.begin(), values.end(), [&](const auto& pair) { return pair.first == key; });
        if (value != values.end()) {
          out += value->second;
          i = close + 1;
          continue;
        }
      }
    }
    out += word[i++];
  }
  return out;
}

}  // namespace

// ---- presets

const std::vector<EmulatorPreset>& emulatorPresets() {
  static const std::vector<EmulatorPreset> presets = {
      {"retroarch", "RetroArch", "many consoles", "-f -L \"{core}\" \"{rom}\"", true, ""},
      {"dolphin", "Dolphin", "GameCube, Wii", "-b -e \"{rom}\"", false, ""},
      {"pcsx2", "PCSX2", "PlayStation 2", "-batch -fullscreen -- \"{rom}\"", false, ""},
      {"duckstation", "DuckStation", "PlayStation 1", "-batch -fullscreen -- \"{rom}\"", false, ""},
      {"ppsspp", "PPSSPP", "PSP", "\"{rom}\"", false, ""},
      {"rpcs3", "RPCS3", "PlayStation 3 (game folders too)", "--no-gui \"{entry}\"", false, "PS3_GAME\\USRDIR\\EBOOT.BIN"},
      {"cemu", "Cemu", "Wii U (game folders too)", "-f -g \"{entry}\"", false, "code\\*.rpx"},
      {"ryujinx", "Ryujinx / Switch emulator", "Switch", "\"{rom}\"", false, ""},
      {"melonds", "melonDS", "Nintendo DS", "\"{rom}\"", false, ""},
      {"mgba", "mGBA", "Game Boy / GBA", "-f \"{rom}\"", false, ""},
      {"azahar", "Azahar", "Nintendo 3DS", "-f \"{rom}\"", false, ""},
      {"xemu", "xemu", "Xbox", "-dvd_path \"{rom}\"", false, ""},
      {"flycast", "Flycast", "Dreamcast", "\"{rom}\"", false, ""},
      {"vita3k", "Vita3K", "PlayStation Vita", "\"{rom}\"", false, ""},
      {"custom", "Other emulator", "Anything with a command line", "\"{rom}\"", false, ""},
  };
  return presets;
}

const EmulatorPreset* findPreset(std::string_view id) {
  for (const auto& preset : emulatorPresets())
    if (preset.id == id) return &preset;
  return nullptr;
}

EmulatorProfile newProfile(const EmulatorPreset& preset, const std::vector<EmulatorProfile>& existing) {
  const auto taken = [&](const std::string& id) {
    return std::any_of(existing.begin(), existing.end(), [&](const EmulatorProfile& p) { return p.id == id; });
  };
  std::string id = preset.id;
  for (int n = 2; taken(id); ++n) id = preset.id + "-" + std::to_string(n);
  return EmulatorProfile{id, preset.name, preset.id, "", preset.args, preset.retroarch, preset.entry};
}

std::string emulatorNameFromProgram(std::string_view path) {
  const std::string stem = stemOf(baseName(path));
  std::string out;
  std::string word;
  const auto flush = [&] {
    if (word.empty()) return;
    // A word written in all lower case gets its first letter capitalized ("eden" -> "Eden"); mixed-case names
    // such as "mGBA" or "RPCS3" stay exactly as the author wrote them.
    const bool hasUpper = std::any_of(word.begin(), word.end(), [](unsigned char c) { return c >= 'A' && c <= 'Z'; });
    if (!out.empty()) out += ' ';
    if (!hasUpper && word[0] >= 'a' && word[0] <= 'z') out += static_cast<char>(word[0] - 'a' + 'A');
    else out += word[0];
    out.append(word, 1, std::string::npos);
    word.clear();
  };
  for (const unsigned char c : stem) {
    if (c == '-' || c == '_' || c == ' ' || c == '.' || c == '\t') flush();
    else word += static_cast<char>(c);
  }
  flush();
  return out;
}

// ---- ROM files

bool isAmbiguousRom(std::string_view path) {
  const std::size_t dot = path.rfind('.');
  if (dot == npos || dot == 0) return false;
  const std::string ext = lower(path.substr(dot + 1));
  return ext == "iso" || ext == "cue" || ext == "chd" || ext == "m3u" || ext == "pbp" || ext == "ciso";
}

bool isCoreFileName(std::string_view name) {
  // /^[A-Za-z0-9][A-Za-z0-9_.+-]{0,99}$/
  if (name.empty() || name.size() > 100) return false;
  const auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); };
  if (!alnum(name[0])) return false;
  return std::all_of(name.begin() + 1, name.end(),
                     [&](char c) { return alnum(c) || c == '_' || c == '.' || c == '+' || c == '-'; });
}

// ---- the command

std::optional<std::string> resolveEntry(const std::string& root, std::string_view pattern, const ListFolder& list,
                                        Platform platform) {
  const auto parts = patternParts(pattern);
  if (parts.empty() || std::find(parts.begin(), parts.end(), "..") != parts.end()) return std::nullopt;
  std::string current = root;
  for (const auto& part : parts) {
    if (part.find('*') != std::string::npos) {
      const auto names = list ? list(current) : std::nullopt;
      if (!names) return std::nullopt;
      std::vector<std::string> matches;
      for (const auto& name : *names)
        if (globMatch(part, name)) matches.push_back(name);
      if (matches.empty()) return std::nullopt;
      std::sort(matches.begin(), matches.end(), nameLess);
      current = join(current, matches.front(), platform);
    } else {
      current = join(current, part, platform);
    }
  }
  return current;
}

LaunchCommand buildLaunch(const EmulatorProfile& profile, const std::string& rom,
                          const std::optional<std::string>& corePath, const std::optional<std::string>& entryPath,
                          Platform platform) {
  if (trim(profile.exe).empty())
    throw LaunchError("Set the program of “" + profile.name + "” in Settings > Emulators first.");
  if (profile.retroarch && !corePath) throw LaunchError("This game needs a RetroArch core. Choose one in its edit window.");
  const std::vector<std::pair<std::string_view, std::string>> values = {
      {"rom", rom},
      {"core", corePath.value_or(std::string())},
      {"romdir", dirName(rom, platform)},
      {"romname", stemOf(baseName(rom, platform))},
      {"entry", entryPath.value_or(rom)},
  };
  LaunchCommand launch;
  launch.command = profile.exe;
  for (const auto& word : tokenize(profile.args)) launch.args.push_back(fillWord(word, values));
  launch.cwd = dirName(profile.exe, platform);
  return launch;
}

// ---- RetroArch cores

std::vector<std::string> coreFiles(const std::vector<std::string>& names) {
  std::vector<std::string> cores;
  for (const auto& name : names)
    if (coreSuffixLength(name) > 0) cores.push_back(name);
  std::sort(cores.begin(), cores.end(), nameLess);
  return cores;
}

std::string coresFolder(const EmulatorProfile& profile, Platform platform) {
  return join(dirName(profile.exe, platform), "cores", platform);
}

bool isBareCommand(std::string_view exe) {
  return !trim(exe).empty() && exe.find('/') == npos && exe.find('\\') == npos;
}

std::vector<std::string> ranchaCoresFolders(const std::string& root, const ListFolder& list, Platform platform) {
  std::vector<std::string> folders;
  if (root.empty() || !list) return folders;
  const auto versions = list(root);
  if (!versions) return folders;
  std::vector<std::string> names;
  for (const auto& name : *versions)
    if (startsWith(name, "retroarch-")) names.push_back(name);
  // newest first ("retroarch-1.22.2" before "retroarch-1.9.0")
  std::sort(names.begin(), names.end(),
            [](const std::string& a, const std::string& b) { return versionCompare(a, b) > 0; });
  for (const auto& name : names) {
    const std::string version = join(root, name, platform);
    const auto inside = list(version);
    if (!inside) continue;
    for (const auto& sub : *inside) {
      if (sub == "cores") {
        folders.push_back(join(version, "cores", platform));
        continue;
      }
      const std::string nested = join(version, sub, platform);
      const auto deeper = list(nested);
      if (deeper && std::find(deeper->begin(), deeper->end(), "cores") != deeper->end())
        folders.push_back(join(nested, "cores", platform));
    }
  }
  return folders;
}

std::vector<std::string> coresFolders(const EmulatorProfile& profile, Platform platform, const std::string& home,
                                      const std::vector<std::string>& ranchaCores) {
  std::vector<std::string> folders = ranchaCores;  // Rancha's own folders always come first
  const auto add = [&folders](std::string folder) {
    if (std::find(folders.begin(), folders.end(), folder) == folders.end()) folders.push_back(std::move(folder));
  };
  if (!isBareCommand(profile.exe)) add(coresFolder(profile, platform));
  // A portable RetroArch AppImage (its ".home" folder next to it) keeps its cores in there.
  constexpr std::string_view kAppImage = ".AppImage";
  const std::string_view exe = profile.exe;
  if (platform == Platform::Linux && !isBareCommand(exe) && exe.size() > kAppImage.size()
      && exe.substr(exe.size() - kAppImage.size()) == kAppImage)
    add(profile.exe + ".home/.config/retroarch/cores");
  if (platform == Platform::Linux) {
    add(home + "/.config/retroarch/cores");
    add(home + "/.var/app/org.libretro.RetroArch/config/retroarch/cores");
    add("/usr/lib/libretro");
    add("/usr/lib64/libretro");
    add("/usr/lib/x86_64-linux-gnu/libretro");
    add("/usr/local/lib/libretro");
  }
  return folders;
}

std::vector<std::pair<std::string, std::string>> installedCores(const std::vector<std::string>& folders,
                                                                const ListFolder& list, Platform platform) {
  std::vector<std::pair<std::string, std::string>> found;
  for (const auto& folder : folders) {
    const auto names = list ? list(folder) : std::nullopt;
    if (!names) continue;  // the folder does not exist
    for (const auto& core : coreFiles(*names)) {
      const bool known = std::any_of(found.begin(), found.end(), [&](const auto& pair) { return pair.first == core; });
      if (!known) found.emplace_back(core, join(folder, core, platform));
    }
  }
  return found;
}

std::vector<CoreChoice> suggestCores(std::string_view romPath, const std::vector<std::string>& cores) {
  static const std::vector<std::string> none;
  const auto hint = coreHints().find(extensionOf(baseName(romPath)));
  const auto& hints = hint == coreHints().end() ? none : hint->second;
  constexpr std::size_t kNoHint = static_cast<std::size_t>(-1);
  const auto rank = [&](const std::string& core) {
    const std::string low = lower(core);
    for (std::size_t i = 0; i < hints.size(); ++i)
      if (startsWith(low, hints[i])) return i;
    return kNoHint;
  };
  std::vector<std::pair<std::size_t, std::string>> ranked;
  for (const auto& core : cores) ranked.emplace_back(rank(core), core);
  std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
    if (a.first != b.first) return a.first < b.first;
    return nameLess(a.second, b.second);
  });
  std::vector<CoreChoice> result;
  for (const auto& [score, core] : ranked) result.push_back(CoreChoice{core, score != kNoHint});
  return result;
}

std::optional<std::string> likelyCore(std::string_view romPath, const std::vector<std::string>& cores) {
  if (isAmbiguousRom(romPath)) return std::nullopt;  // never guessed for .iso, .chd, .cue...
  const auto choices = suggestCores(romPath, cores);
  if (choices.empty() || !choices.front().likely) return std::nullopt;
  return choices.front().core;
}

std::string coreLabel(std::string_view core) {
  return std::string(core.substr(0, core.size() - coreSuffixLength(core)));
}

// ---- starting a console game

std::string runWithEmulator(const Item& item, const std::vector<EmulatorProfile>& profiles, const EmulatorDeps& deps) {
  const auto found = std::find_if(profiles.begin(), profiles.end(),
                                  [&](const EmulatorProfile& p) { return item.emulator && p.id == *item.emulator; });
  if (found == profiles.end())
    return "The emulator of this game was removed from Settings > Emulators. Edit the game and choose another.";
  const EmulatorProfile& profile = *found;
  try {
    // Checked first (the Electron app only noticed it after looking for the core, with a less clear message).
    if (trim(profile.exe).empty())
      throw LaunchError("Set the program of “" + profile.name + "” in Settings > Emulators first.");
    std::optional<std::string> corePath;
    const std::string core = item.core.value_or(std::string());
    if (profile.retroarch && !core.empty()) {
      const auto folders = coresFolders(profile, deps.platform, deps.home, deps.ranchaCores);
      for (const auto& [name, path] : installedCores(folders, deps.list, deps.platform)) {
        if (name == core) {
          corePath = path;
          break;
        }
      }
      if (!corePath) {
        std::string where;
        for (const auto& folder : folders) where += (where.empty() ? "" : ", ") + folder;
        if (where.empty()) where = "no known folder";
        return "The core “" + core + "” was not found (looked in: " + where +
               "). Download it in RetroArch (Online Updater > Core Downloader).";
      }
    }
    if (!isBareCommand(profile.exe) && !deps.exists(profile.exe)) return "The emulator program was not found: " + profile.exe;
    // A game kept as a folder: find the main file inside it (a plain file is used as it is).
    std::optional<std::string> entryPath;
    const std::string target = item.target.value_or(std::string());
    if (!profile.entry.empty() && deps.isFolder(target)) {
      entryPath = resolveEntry(target, profile.entry, deps.list, deps.platform);
      if (!entryPath || !deps.exists(*entryPath)) {
        return "Could not find “" + profile.entry + "” inside the game folder " + target +
               ". Check the “main file inside the folder” setting of " + profile.name + ".";
      }
    }
    return deps.start(buildLaunch(profile, target, corePath, entryPath, deps.platform));
  } catch (const LaunchError& error) {
    return error.what();
  } catch (const std::exception& error) {
    return std::string("Could not start the emulator: ") + error.what();
  }
}

std::optional<std::vector<std::string>> listFolderNames(const std::string& folder) {
  if (folder.empty()) return std::nullopt;
  std::error_code error;
  std::filesystem::directory_iterator it(pathFromUtf8(folder), error);
  if (error) return std::nullopt;
  std::vector<std::string> names;
  const std::filesystem::directory_iterator end;
  while (it != end) {
    names.push_back(utf8Of(it->path().filename()));
    it.increment(error);
    if (error) break;
  }
  return names;
}

}  // namespace rancha
