// Linux gaming (R10a): Wine/Proton builds and launching Windows games. See wine.h.
// Written from scratch (ideas from Irori, which is GPL-3.0: no code copied).
#include "rancha/wine.h"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <set>
#include <system_error>

#include "rancha/file_kinds.h"  // pathFromUtf8, utf8Of
#include "rancha/launch.h"      // tokenize

namespace rancha {
namespace {

constexpr auto npos = std::string_view::npos;

char lowerChar(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = lowerChar(c);
  return out;
}
bool isDigit(char c) { return c >= '0' && c <= '9'; }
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

std::string join(const std::string& dir, std::string_view name) {
  if (dir.empty()) return std::string(name);
  if (dir.back() == '/') return dir + std::string(name);
  return dir + "/" + std::string(name);
}
std::string parentOf(std::string_view path) {
  const auto slash = path.find_last_of('/');
  if (slash == npos) return {};
  if (slash == 0) return "/";
  return std::string(path.substr(0, slash));
}
std::string lastPart(std::string_view path) {
  while (path.size() > 1 && path.back() == '/') path.remove_suffix(1);
  const auto slash = path.find_last_of('/');
  return std::string(slash == npos ? path : path.substr(slash + 1));
}
std::string expandHome(const std::string& path, const std::string& home) {
  if (path == "~") return home;
  if (startsWith(path, "~/")) return join(home, path.substr(2));
  return path;
}
void addUnique(std::vector<std::string>& list, std::string value) {
  if (std::find(list.begin(), list.end(), value) == list.end()) list.push_back(std::move(value));
}
/// A value in double quotes loses them (people paste "value" into the variables list).
std::string unquote(std::string_view value) {
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
    while (!value.empty() && value.front() == '"') value.remove_prefix(1);
    while (!value.empty() && value.back() == '"') value.remove_suffix(1);
  }
  return std::string(value);
}

std::vector<std::string> sortedFolders(const WineFs& fs, const std::string& dir) {
  std::vector<std::string> names = fs.folders ? fs.folders(dir) : std::vector<std::string>{};
  std::sort(names.begin(), names.end());
  return names;
}
bool isFile(const WineFs& fs, const std::string& path) { return !path.empty() && fs.isFile && fs.isFile(path); }

void scanProtonDir(const std::string& dir, WineSource source, const WineFs& fs, std::vector<WineBuild>& out) {
  for (const std::string& name : sortedFolders(fs, dir)) {
    if (startsWith(name, "UMU-Latest")) continue;  // umu's own copy, used through umu-run
    const std::string bin = join(join(dir, name), "proton");
    if (isFile(fs, bin)) out.push_back(WineBuild{bin, name, WineKind::Proton, "", source});
  }
}

std::optional<WineBuild> wineBuildAt(const std::string& root, const std::string& name, WineSource source,
                                     const WineFs& fs) {
  for (const char* program : {"bin/wine", "bin/wine64"}) {
    const std::string bin = join(root, program);
    if (!isFile(fs, bin)) continue;
    const std::string server = join(root, "bin/wineserver");
    return WineBuild{bin, name, WineKind::Wine, isFile(fs, server) ? server : std::string(), source};
  }
  return std::nullopt;
}

void scanWineDir(const std::string& dir, WineSource source, const WineFs& fs, std::vector<WineBuild>& out) {
  for (const std::string& name : sortedFolders(fs, dir)) {
    if (auto build = wineBuildAt(join(dir, name), name, source, fs)) out.push_back(std::move(*build));
  }
}

std::vector<std::string> heroicDirs(const WineHost& host) {
  std::vector<std::string> dirs;
  if (!host.configHome.empty()) addUnique(dirs, join(host.configHome, "heroic"));
  addUnique(dirs, join(host.home, ".config/heroic"));
  addUnique(dirs, join(host.home, ".var/app/com.heroicgameslauncher.hgl/config/heroic"));
  return dirs;
}

int kindRank(WineKind kind) { return kind == WineKind::Proton ? 0 : 1; }

}  // namespace

const char* toString(WineKind kind) { return kind == WineKind::Proton ? "proton" : "wine"; }

const char* toString(WineSource source) {
  switch (source) {
    case WineSource::Rancha: return "Rancha";
    case WineSource::Heroic: return "Heroic";
    case WineSource::Steam: return "Steam";
    case WineSource::Lutris: return "Lutris";
    case WineSource::Bottles: return "Bottles";
    case WineSource::System: return "System";
    case WineSource::Custom: return "Custom";
  }
  return "Custom";
}

WineFs realWineFs() {
  WineFs fs;
  fs.folders = [](const std::string& dir) {
    std::vector<std::string> names;
    if (dir.empty()) return names;
    std::error_code error;
    std::filesystem::directory_iterator it(pathFromUtf8(dir), error);
    if (error) return names;
    const std::filesystem::directory_iterator end;
    while (it != end) {
      std::error_code kind;
      if (it->is_directory(kind)) names.push_back(utf8Of(it->path().filename()));
      it.increment(error);
      if (error) break;
    }
    return names;
  };
  fs.isFile = [](const std::string& path) {
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(pathFromUtf8(path), error);
  };
  fs.canonical = [](const std::string& path) {
    std::error_code error;
    const auto real = std::filesystem::canonical(pathFromUtf8(path), error);
    return error ? path : utf8Of(real);
  };
  return fs;
}

WineHost wineHost(const std::string& home, const std::string& xdgDataHome, const std::string& xdgConfigHome,
                  const std::string& extraCompatTools) {
  WineHost host;
  host.home = home;
  host.dataHome = startsWith(xdgDataHome, "/") ? xdgDataHome : join(home, ".local/share");
  host.configHome = startsWith(xdgConfigHome, "/") ? xdgConfigHome : join(home, ".config");
  host.toolsFolder = join(home, "Rancha/.data/tools");
  host.prefixesFolder = join(home, "Rancha/.data/prefixes");
  host.extraCompatTools = extraCompatTools;
  return host;
}

std::string defaultPrefixesFolder(const WineHost& host) {
  return host.prefixesFolder.empty() ? join(host.home, "Rancha/.data/prefixes") : host.prefixesFolder;
}

std::vector<std::string> linuxSteamDirs(const std::string& home) {
  const std::string flatpak = join(home, ".var/app/com.valvesoftware.Steam");
  return {join(home, ".steam/steam"),          join(home, ".local/share/Steam"),
          join(home, ".steam/debian-installation"), join(flatpak, ".steam/steam"),
          join(flatpak, ".local/share/Steam"), join(flatpak, "data/Steam"),
          join(home, "snap/steam/common/.local/share/Steam")};
}

std::vector<std::string> steamCompatDirs(const std::string& home, std::string_view extraPaths) {
  const std::string flatpak = join(home, ".var/app/com.valvesoftware.Steam");
  std::vector<std::string> dirs;
  for (std::string dir : {join(home, ".steam/root/compatibilitytools.d"),
                          join(home, ".local/share/Steam/compatibilitytools.d"),
                          join(flatpak, "data/Steam/compatibilitytools.d"),
                          join(flatpak, ".local/share/Steam/compatibilitytools.d"),
                          join(home, "snap/steam/common/.local/share/Steam/compatibilitytools.d")}) {
    addUnique(dirs, std::move(dir));
  }
  std::size_t start = 0;
  while (start <= extraPaths.size()) {
    const auto colon = extraPaths.find(':', start);
    const auto part = trim(extraPaths.substr(start, colon == npos ? npos : colon - start));
    if (!part.empty()) addUnique(dirs, expandHome(part, home));
    if (colon == npos) break;
    start = colon + 1;
  }
  addUnique(dirs, "/usr/share/steam/compatibilitytools.d");
  addUnique(dirs, "/usr/local/share/steam/compatibilitytools.d");
  return dirs;
}

WineScanRoots linuxScanRoots(const WineHost& host, bool showValveProton, std::vector<std::string> custom) {
  WineScanRoots roots;
  roots.ranchaProton = {join(host.toolsFolder, "proton")};
  roots.ranchaWine = {join(host.toolsFolder, "wine")};
  for (const std::string& dir : heroicDirs(host)) {
    roots.heroicProton.push_back(join(dir, "tools/proton"));
    roots.heroicWine.push_back(join(dir, "tools/wine"));
  }
  roots.steamLibraries = linuxSteamDirs(host.home);
  roots.steamCompatDirs = steamCompatDirs(host.home, host.extraCompatTools);
  roots.showValveProton = showValveProton;
  roots.lutris = {join(host.dataHome, "lutris"), join(host.home, ".var/app/net.lutris.Lutris/data/lutris")};
  roots.bottles = {join(host.dataHome, "bottles/runners"),
                   join(host.home, ".var/app/com.usebottles.bottles/data/bottles/runners")};
  roots.custom = std::move(custom);
  return roots;
}

std::vector<WineBuild> scanWineBuilds(const WineScanRoots& roots, const WineFs& fs) {
  std::vector<WineBuild> out;
  for (const auto& dir : roots.ranchaProton) scanProtonDir(dir, WineSource::Rancha, fs, out);
  for (const auto& dir : roots.heroicProton) scanProtonDir(dir, WineSource::Heroic, fs, out);
  for (const auto& library : roots.steamLibraries) {
    if (roots.showValveProton) scanProtonDir(join(library, "steamapps/common"), WineSource::Steam, fs, out);
    scanProtonDir(join(library, "compatibilitytools.d"), WineSource::Steam, fs, out);
  }
  for (const auto& dir : roots.steamCompatDirs) {
    // STEAM_EXTRA_COMPAT_TOOLS_PATHS may name a build itself instead of a folder of them.
    if (isFile(fs, join(dir, "proton"))) {
      out.push_back(WineBuild{join(dir, "proton"), lastPart(dir), WineKind::Proton, "", WineSource::Steam});
    } else {
      scanProtonDir(dir, WineSource::Steam, fs, out);
    }
  }
  for (const auto& dir : roots.ranchaWine) scanWineDir(dir, WineSource::Rancha, fs, out);
  for (const auto& dir : roots.heroicWine) scanWineDir(dir, WineSource::Heroic, fs, out);
  for (const auto& dir : roots.lutris) {
    scanWineDir(join(dir, "runners/wine"), WineSource::Lutris, fs, out);
    scanProtonDir(join(dir, "runners/proton"), WineSource::Lutris, fs, out);
  }
  for (const auto& dir : roots.bottles) {
    scanProtonDir(dir, WineSource::Bottles, fs, out);
    scanWineDir(dir, WineSource::Bottles, fs, out);
  }
  for (const auto& raw : roots.custom) {
    const std::string path = trim(raw);
    if (path.empty()) continue;
    if (endsWith(path, "proton")) {
      out.push_back(WineBuild{path, "Custom Proton - " + path, WineKind::Proton, "", WineSource::Custom});
    } else {
      const std::string server = join(parentOf(path), "wineserver");
      out.push_back(WineBuild{path, "Custom Wine - " + path, WineKind::Wine, isFile(fs, server) ? server : std::string(),
                              WineSource::Custom});
    }
  }
  return out;
}

std::optional<WineBuild> systemWineBuild(const std::string& bin, std::string_view versionOutput,
                                         const std::string& wineserverOnPath, const WineFs& fs) {
  if (bin.empty()) return std::nullopt;
  const auto newline = versionOutput.find('\n');
  const std::string name = trim(versionOutput.substr(0, newline));
  if (name.empty()) return std::nullopt;
  std::string server;
  for (const std::string& candidate :
       {join(parentOf(bin), "wineserver"), wineserverOnPath, std::string("/usr/lib/wine/wineserver64"),
        std::string("/usr/lib/wine/wineserver"), std::string("/usr/lib64/wine/wineserver")}) {
    if (isFile(fs, candidate)) {
      server = candidate;
      break;
    }
  }
  return WineBuild{bin, name, WineKind::Wine, server, WineSource::System};
}

bool isUsableBuild(const WineBuild& build, const WineFs& fs) {
  if (!isFile(fs, build.bin)) return false;
  return build.kind != WineKind::Wine || isFile(fs, build.wineserver);
}

std::vector<WineBuild> finalizeWineBuilds(std::vector<WineBuild> found, const WineFs& fs) {
  std::vector<std::string> seen;
  std::vector<WineBuild> out;
  for (WineBuild& build : found) {
    if (!isUsableBuild(build, fs)) continue;
    std::string real = fs.canonical ? fs.canonical(build.bin) : build.bin;
    if (std::find(seen.begin(), seen.end(), real) != seen.end()) continue;
    seen.push_back(std::move(real));
    out.push_back(std::move(build));
  }
  std::stable_sort(out.begin(), out.end(), [](const WineBuild& a, const WineBuild& b) {
    if (kindRank(a.kind) != kindRank(b.kind)) return kindRank(a.kind) < kindRank(b.kind);
    if (a.source != b.source) return a.source < b.source;
    return versionCompare(a.name, b.name) > 0;  // newest first
  });
  return out;
}

int versionCompare(std::string_view a, std::string_view b) {
  const bool latestA = lower(a).find("latest") != std::string::npos;
  const bool latestB = lower(b).find("latest") != std::string::npos;
  if (latestA != latestB) return latestA ? 1 : -1;
  std::size_t i = 0;
  std::size_t j = 0;
  while (true) {
    if (i >= a.size() && j >= b.size()) return 0;
    if (i >= a.size()) return -1;
    if (j >= b.size()) return 1;
    if (isDigit(a[i]) && isDigit(b[j])) {
      const std::size_t startA = i;
      const std::size_t startB = j;
      while (i < a.size() && isDigit(a[i])) ++i;
      while (j < b.size() && isDigit(b[j])) ++j;
      std::string_view numberA = a.substr(startA, i - startA);
      std::string_view numberB = b.substr(startB, j - startB);
      while (!numberA.empty() && numberA.front() == '0') numberA.remove_prefix(1);
      while (!numberB.empty() && numberB.front() == '0') numberB.remove_prefix(1);
      if (numberA.size() != numberB.size()) return numberA.size() < numberB.size() ? -1 : 1;
      if (numberA != numberB) return numberA < numberB ? -1 : 1;
      continue;
    }
    const auto ca = static_cast<unsigned char>(lowerChar(a[i]));
    const auto cb = static_cast<unsigned char>(lowerChar(b[j]));
    if (ca != cb) return ca < cb ? -1 : 1;
    ++i;
    ++j;
  }
}

const WineBuild* recommendedBuild(const std::vector<WineBuild>& builds) {
  const auto score = [](const WineBuild& build) {
    if (build.kind == WineKind::Wine) return 2;
    const std::string name = lower(build.name);
    return name.find("ge-proton") != std::string::npos || name.find("cachyos") != std::string::npos ? 0 : 1;
  };
  const WineBuild* best = nullptr;
  for (const WineBuild& build : builds) {
    if (!best || score(build) < score(*best)) best = &build;
  }
  return best;
}

const WineBuild* findBuild(const std::vector<WineBuild>& builds, std::string_view bin) {
  for (const WineBuild& build : builds) {
    if (build.bin == bin) return &build;
  }
  return nullptr;
}

const WineBuild* pickBuild(const std::vector<WineBuild>& builds, const std::string& gameChoice,
                           const std::string& defaultChoice) {
  if (!gameChoice.empty()) return findBuild(builds, gameChoice);
  if (!defaultChoice.empty()) {
    if (const WineBuild* chosen = findBuild(builds, defaultChoice)) return chosen;
  }
  return recommendedBuild(builds);
}

std::string buildLabel(const WineBuild& build, const std::vector<WineBuild>& all) {
  const auto same = std::count_if(all.begin(), all.end(), [&](const WineBuild& other) { return other.name == build.name; });
  return same > 1 ? build.name + " (" + toString(build.source) + ")" : build.name;
}

std::string findUmuRun(const std::string& onPath, const WineHost& host, const WineFs& fs) {
  if (isFile(fs, onPath)) return onPath;
  const std::string own = join(host.toolsFolder, "umu/umu_run.py");
  if (isFile(fs, own)) return own;
  for (const std::string& dir : heroicDirs(host)) {
    const std::string theirs = join(dir, "tools/runtimes/umu/umu_run.py");
    if (isFile(fs, theirs)) return theirs;
  }
  return {};
}

bool runsWithWine(std::string_view path) { return endsWith(lower(path), ".exe"); }

std::string safeFolderName(std::string_view name) {
  std::string clean;
  for (char c : name) {
    const bool bad = c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
                     c == '>' || c == '|' || static_cast<unsigned char>(c) < 0x20;
    clean += bad ? '_' : c;
  }
  // Long names are cut, never in the middle of a UTF-8 character.
  constexpr std::size_t kMaxName = 100;
  if (clean.size() > kMaxName) {
    std::size_t cut = kMaxName;
    while (cut > 0 && (static_cast<unsigned char>(clean[cut]) & 0xC0) == 0x80) --cut;
    clean.resize(cut);
  }
  const bool onlyDots = std::all_of(clean.begin(), clean.end(), [](char c) { return c == '.' || c == ' '; });
  return onlyDots ? std::string("_") : clean;
}

std::string defaultPrefix(const std::string& prefixesFolder, std::string_view gameName, std::string_view itemId) {
  std::string tag;
  for (char c : itemId.substr(0, 8)) {
    if (isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-') tag += c;
  }
  const std::string name = safeFolderName(gameName);
  return join(prefixesFolder, tag.empty() ? name : name + "-" + tag);
}

bool usesUmu(const WineBuild& build, const WineOptions& options, const std::string& umuRun) {
  return build.kind == WineKind::Proton && options.useUmu && !umuRun.empty();
}

std::string winePrefixFolder(const std::string& prefix, const WineBuild& build, bool umu) {
  return build.kind == WineKind::Proton && !umu ? join(prefix, "pfx") : prefix;
}

namespace {

std::vector<std::string> overrideParts(std::string_view text) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto semi = text.find(';', start);
    std::string part = trim(text.substr(start, semi == npos ? npos : semi - start));
    if (!part.empty()) parts.push_back(std::move(part));
    if (semi == npos) break;
    start = semi + 1;
  }
  return parts;
}

std::string overrideKey(std::string_view part) {
  const auto eq = part.find('=');
  return lower(trim(eq == npos ? part : part.substr(0, eq)));
}

/// The native overrides for the chosen DXVK / VKD3D-Proton versions, unless the user chose their own value for
/// that DLL (the user's variables win).
std::string dxvkOverrides(const WineOptions& options, const std::string& userRaw) {
  std::set<std::string> userKeys;
  for (const std::string& part : overrideParts(userRaw)) userKeys.insert(overrideKey(part));
  std::string out;
  auto add = [&](const std::string& name) {
    if (userKeys.count(name)) return;
    if (!out.empty()) out += ';';
    out += name + "=n";
  };
  if (!options.dxvkVersion.empty()) {
    for (const char* name : {"d3d8", "d3d9", "d3d10core", "d3d11", "dxgi"}) add(name);
  }
  if (!options.vkd3dVersion.empty()) {
    for (const char* name : {"d3d12", "d3d12core"}) add(name);
  }
  return out;
}

}  // namespace

EnvVars wineEnv(const WineBuild& build, const WineOptions& options, const std::string& prefix,
                const std::string& steamClient, bool umu) {
  EnvVars env;
  const bool proton = build.kind == WineKind::Proton;
  env["WINEPREFIX"] = prefix;
  if (proton) {
    env["STEAM_COMPAT_CLIENT_INSTALL_PATH"] = steamClient;
    env["STEAM_COMPAT_DATA_PATH"] = prefix;
    env["PROTONPATH"] = parentOf(build.bin);
    env["PROTON_VERB"] = "waitforexitandrun";
    if (umu) env["GAMEID"] = "umu-0";
  }
  if (options.showFps) env["DXVK_HUD"] = "fps";
  env["WINE_FULLSCREEN_FSR"] = options.fsr ? "1" : "0";
  if (options.fsr) env["WINE_FULLSCREEN_FSR_STRENGTH"] = std::to_string(options.fsrStrength);
  if (proton) {
    if (!options.esync) env["PROTON_NO_ESYNC"] = "1";
    if (!options.fsync) env["PROTON_NO_FSYNC"] = "1";
  } else {
    if (options.esync) env["WINEESYNC"] = "1";
    if (options.fsync) env["WINEFSYNC"] = "1";
    if (options.ntsync) env["WINENTSYNC"] = "1";
  }
  // Proton-GE, Proton-CachyOS and some Wine builds read this one themselves.
  if (!options.ntsync) env["PROTON_NO_NTSYNC"] = "1";
  // R10 extras: vsync, HDR, NVIDIA Prime offload, the Proton Wayland driver, WoW64 and detailed logs.
  if (!options.vsync) {
    env["vblank_mode"] = "0";
    env["__GL_SYNC_TO_VBLANK"] = "0";
    env["DXVK_CONFIG"] = "dxgi.syncInterval = 0; d3d9.presentInterval = 0";  // DXVK's own Vsync switch
  }
  if (options.nvidiaOffload) {
    env["__NV_PRIME_RENDER_OFFLOAD"] = "1";
    env["__GLX_VENDOR_LIBRARY_NAME"] = "nvidia";
    env["__VK_LAYER_NV_optimus"] = "NVIDIA_only";
  }
  if (options.hdr) env[proton ? "PROTON_FORCE_HDR" : "DXVK_HDR"] = "1";
  if (options.wayland && proton) env["PROTON_ENABLE_WAYLAND"] = "1";
  if (options.wow64 && proton) env["PROTON_USE_WOW64"] = "1";
  if (options.verboseLogs) {
    if (proton) {
      env["PROTON_LOG"] = "1";
    } else {
      env["WINEDEBUG"] = "+timestamp,+pid,+tid,+seh,+loaddll,+err,+warn,+fixme";
    }
  }

  // The user's own variables come last and win (they know their game), except that plain Wine always keeps
  // winemenubuilder off, so games do not fill the desktop menu with Wine entries.
  std::optional<std::string> userOverrides;
  for (const auto& [rawKey, rawValue] : options.env) {
    const std::string key = trim(rawKey);
    if (key.empty()) continue;
    if (lower(key) == "winedlloverrides") {
      userOverrides = unquote(rawValue);
      continue;
    }
    env[key] = unquote(rawValue);
  }
  const std::string layerOverrides = dxvkOverrides(options, userOverrides.value_or(""));
  if (!proton) {
    std::string value = userOverrides.value_or("");
    while (!value.empty() && (value.back() == ';' || isBlank(value.back()))) value.pop_back();
    if (layerOverrides.empty()) {
      env["WINEDLLOVERRIDES"] = value.empty() ? "winemenubuilder.exe=d" : value + ";winemenubuilder.exe=d";
    } else {
      env["WINEDLLOVERRIDES"] =
          layerOverrides + (value.empty() ? "" : ";" + value) + ";winemenubuilder.exe=d";
    }
  } else if (userOverrides) {
    env["WINEDLLOVERRIDES"] = layerOverrides.empty() ? *userOverrides : layerOverrides + ";" + *userOverrides;
  } else if (!layerOverrides.empty()) {
    env["WINEDLLOVERRIDES"] = layerOverrides;
  }
  return env;
}

WineLaunch buildWineLaunch(const std::string& exe, const WineBuild& build, const WineOptions& options,
                           const std::string& prefix, const std::string& steamClient, const std::string& umuRun,
                           const WrapperTools& tools) {
  if (trim(exe).empty()) throw LaunchError("This game has no program to start.");
  if (build.bin.empty()) {
    throw LaunchError("Choose a Wine or Proton version for this game first (Settings > Linux gaming).");
  }
  if (prefix.empty()) throw LaunchError("This game has no Wine prefix folder.");
  const bool umu = usesUmu(build, options, umuRun);
  WineLaunch launch;
  launch.command = umu ? umuRun : build.bin;
  if (build.kind == WineKind::Proton && !umu) launch.args.push_back("waitforexitandrun");
  launch.args.push_back(exe);
  for (std::string& word : tokenize(options.args)) launch.args.push_back(std::move(word));
  launch.cwd = parentOf(exe);
  launch.env = wineEnv(build, options, prefix, steamClient, umu);

  // gamescope, the user's wrappers, MangoHud and GameMode around the command; the user's own variables stay theirs.
  std::set<std::string> userKeys;
  for (const auto& pair : options.env) {
    const std::string key = trim(pair.first);
    if (!key.empty()) userKeys.insert(lower(key) == "winedlloverrides" ? "WINEDLLOVERRIDES" : key);
  }
  WrappedLaunch inner{std::move(launch.command), std::move(launch.args), std::move(launch.env), {}};
  WrappedLaunch wrapped = wrapLaunch(std::move(inner), userKeys, options.wrappers, tools, true, options.fsr,
                                     options.fsrStrength, options.hdr);
  launch.command = std::move(wrapped.command);
  launch.args = std::move(wrapped.args);
  launch.env = std::move(wrapped.env);
  launch.notes = std::move(wrapped.notes);
  return launch;
}

}  // namespace rancha
