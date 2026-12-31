// Storage layout of Rancha: one folder (~/Rancha or %USERPROFILE%\Rancha) with .data inside,
// plus the one-time move from the old XDG / AppData folders.
#include "rancha/data_paths.h"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "rancha/file_kinds.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace rancha {

namespace {

namespace fs = std::filesystem;

bool usable(const std::optional<fs::path>& value) { return value && !value->empty(); }

#ifndef _WIN32
std::optional<fs::path> env(const char* name) {
  const char* value = std::getenv(name);
  if (!value || !*value) return std::nullopt;
  return pathFromUtf8(value);
}
#else
std::optional<fs::path> knownFolder(REFKNOWNFOLDERID id) {
  PWSTR known = nullptr;
  std::optional<fs::path> result;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &known)) && known) {
    result = fs::path(std::wstring(known));
  }
  CoTaskMemFree(known);
  return result;
}

std::optional<fs::path> envWide(const wchar_t* name) {
  const wchar_t* value = _wgetenv(name);
  if (!value || !*value) return std::nullopt;
  return fs::path(std::wstring(value));
}
#endif

bool pathPresent(const fs::path& path) {
  if (path.empty()) return false;
  std::error_code ec;
  const fs::file_status status = fs::symlink_status(path, ec);
  return !ec && status.type() != fs::file_type::not_found;
}

bool moveEntry(const fs::path& source, const fs::path& target) {
  if (!pathPresent(source) || source.empty() || target.empty()) return false;
  std::error_code ec;
  if (fs::equivalent(source, target, ec)) return false;
  ec.clear();
  if (!pathPresent(target)) {
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);
    ec.clear();
    fs::rename(source, target, ec);
    if (!ec) return true;
    // Different volume (or a rename Windows refused): copy, then remove the old copy.
    ec.clear();
    const fs::file_status status = fs::symlink_status(source, ec);
    if (ec) return false;
    if (fs::is_symlink(status)) {
      fs::copy_symlink(source, target, ec);
    } else if (fs::is_directory(status)) {
      fs::copy(source, target, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
    } else {
      fs::copy_file(source, target, fs::copy_options::none, ec);
    }
    if (ec) {
      std::error_code cleanup;
      if (fs::is_directory(status)) fs::remove_all(target, cleanup);
      else fs::remove(target, cleanup);
      return false;
    }
    std::error_code removeError;
    fs::remove_all(source, removeError);
    return true;
  }
  // Both exist: merge folders without overwriting newer/current files. Conflicting files stay
  // at their old place, so a user can decide what to keep.
  const fs::file_status sourceStatus = fs::symlink_status(source, ec);
  if (ec) return false;
  const fs::file_status targetStatus = fs::symlink_status(target, ec);
  if (ec) return false;
  if (!fs::is_directory(sourceStatus) || !fs::is_directory(targetStatus)) return false;
  bool movedAny = false;
  std::vector<fs::path> children;
  ec.clear();
  for (fs::directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec)) {
    children.push_back(it->path());
  }
  for (const fs::path& child : children) {
    if (moveEntry(child, target / child.filename())) movedAny = true;
  }
  std::error_code removeError;
  fs::remove(source, removeError);  // only when it is empty now
  return movedAny;
}

std::string genericPath(std::string text) {
  std::replace(text.begin(), text.end(), '\\', '/');
  return text;
}

bool startsAtBoundary(const std::string& text, std::size_t position, std::size_t oldLength) {
  const std::size_t after = position + oldLength;
  if (after >= text.size()) return true;
  const char c = text[after];
  return c == '/' || c == '\\';
}

std::string replacePrefix(const std::string& text, const std::string& oldPrefix, const std::string& newPrefix) {
  if (oldPrefix.empty()) return text;
  std::string out;
  out.reserve(text.size());
  std::size_t pos = 0;
  while (pos < text.size()) {
    const std::size_t found = text.find(oldPrefix, pos);
    if (found == std::string::npos) {
      out.append(text, pos, std::string::npos);
      break;
    }
    if (!startsAtBoundary(text, found, oldPrefix.size())) {
      out.append(text, pos, found - pos + oldPrefix.size());
      pos = found + oldPrefix.size();
      continue;
    }
    out.append(text, pos, found - pos);
    out.append(newPrefix);
    pos = found + oldPrefix.size();
  }
  return out;
}

struct PathRule {
  std::string oldNative;
  std::string newNative;
  std::string oldGeneric;
  std::string newGeneric;
};

void rewriteJsonValue(nlohmann::json& value, const std::vector<PathRule>& rules, bool& changed) {
  if (value.is_string()) {
    std::string text = value.get<std::string>();
    std::string rewritten = text;
    for (const PathRule& rule : rules) {
      rewritten = replacePrefix(rewritten, rule.oldNative, rule.newNative);
      if (!rule.oldGeneric.empty() && (rule.oldGeneric != rule.oldNative || rule.newGeneric != rule.newNative)) {
        rewritten = replacePrefix(rewritten, rule.oldGeneric, rule.newGeneric);
      }
    }
    if (rewritten != text) {
      value = std::move(rewritten);
      changed = true;
    }
    return;
  }
  if (value.is_array()) {
    for (auto& item : value) rewriteJsonValue(item, rules, changed);
    return;
  }
  if (value.is_object()) {
    for (auto& item : value.items()) rewriteJsonValue(item.value(), rules, changed);
  }
}

void rewriteJsonFile(const fs::path& file, const std::vector<PathRule>& rules) {
  std::error_code ec;
  const auto size = fs::file_size(file, ec);
  if (ec || size == 0 || size > 64ull * 1024 * 1024) return;
  std::ifstream in(file, std::ios::binary);
  if (!in) return;
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  if (text.empty() || text.size() > 64ull * 1024 * 1024) return;
  nlohmann::json document = nlohmann::json::parse(text, nullptr, false);
  if (document.is_discarded()) return;
  bool changed = false;
  rewriteJsonValue(document, rules, changed);
  if (!changed) return;
  const std::string output = document.dump(2) + "\n";
  const fs::path temp = file.string() + ".migrating";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out.write(output.data(), static_cast<std::streamsize>(output.size()));
    if (!out) return;
  }
  std::error_code removeError;
  fs::remove(file, removeError);
  fs::rename(temp, file, ec);
  if (ec) {
    std::error_code copyError;
    fs::copy_file(temp, file, fs::copy_options::overwrite_existing, copyError);
    fs::remove(temp, removeError);
  }
}

void rewriteJsonPaths(const fs::path& newRoot, const std::vector<std::pair<fs::path, fs::path>>& moved) {
  std::vector<PathRule> rules;
  rules.reserve(moved.size());
  for (const auto& [source, target] : moved) {
    PathRule rule;
    rule.oldNative = utf8Of(source);
    rule.newNative = utf8Of(target);
    rule.oldGeneric = genericPath(rule.oldNative);
    rule.newGeneric = genericPath(rule.newNative);
    if (!rule.oldNative.empty()) rules.push_back(std::move(rule));
  }
  if (rules.empty()) return;
  std::sort(rules.begin(), rules.end(), [](const PathRule& a, const PathRule& b) {
    return a.oldNative.size() > b.oldNative.size();
  });
  std::error_code ec;
  for (fs::directory_iterator it(newRoot, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code statusError;
    if (!it->is_regular_file(statusError)) continue;
    if (it->path().extension() != ".json") continue;
    rewriteJsonFile(it->path(), rules);
  }
}

std::vector<fs::path> legacyDataRoots() {
  std::vector<fs::path> roots;
#ifdef _WIN32
  auto base = knownFolder(FOLDERID_LocalAppData);
  if (!base) base = envWide(L"LOCALAPPDATA");
  if (base && !base->empty()) roots.push_back(*base / kAppId);
#else
  auto home = env("HOME");
  auto xdgData = env("XDG_DATA_HOME");
  if (usable(xdgData)) roots.push_back(*xdgData / kAppId);
  if (usable(home)) {
    const fs::path fallback = *home / ".local" / "share" / kAppId;
    if (roots.empty() || roots.front() != fallback) roots.push_back(fallback);
  }
#endif
  return roots;
}

std::vector<fs::path> legacyCacheRoots() {
  std::vector<fs::path> roots;
  auto add = [&roots](const fs::path& path) {
    if (path.empty()) return;
    if (std::find(roots.begin(), roots.end(), path) == roots.end()) roots.push_back(path);
  };
#ifdef _WIN32
  auto local = knownFolder(FOLDERID_LocalAppData);
  if (!local) local = envWide(L"LOCALAPPDATA");
  if (local && !local->empty()) {
    add(*local / "cache" / kAppId);
    add(*local / "rancha" / "cache");
    add(*local / "rancha");
    add(*local / "Rancha" / "Rancha");
    add(*local / "Rancha");
  }
#else
  auto home = env("HOME");
  auto xdgCache = env("XDG_CACHE_HOME");
  const std::optional<fs::path> cacheHome =
      usable(xdgCache) ? xdgCache : (usable(home) ? std::optional<fs::path>(*home / ".cache") : std::nullopt);
  if (usable(cacheHome)) {
    add(*cacheHome / "rancha" / "notification-covers");
    add(*cacheHome / "rancha" / "previews");
    // The old Qt CacheLocation ("~/.cache/Rancha/Rancha/previews") plus the fallback path.
    add(*cacheHome / "Rancha" / "Rancha");
    add(*cacheHome / "Rancha");
    add(*cacheHome / "rancha");
  }
#endif
  // cache roots above are narrowed to the subfolders below by the migration; "notification-covers"
  // and "previews" entries are also accepted directly when passed as a root.
  return roots;
}

}  // namespace

std::filesystem::path appDataFolder(const std::optional<std::filesystem::path>& appdata,
                                    const std::optional<std::filesystem::path>& xdgConfigHome,
                                    const std::optional<std::filesystem::path>& home) {
#ifdef _WIN32
  (void)xdgConfigHome;
  (void)home;
  return usable(appdata) ? *appdata : std::filesystem::path();
#else
  // Electron on Linux: $XDG_CONFIG_HOME when it is set and not empty, otherwise ~/.config.
  (void)appdata;
  if (usable(xdgConfigHome)) return *xdgConfigHome;
  if (usable(home)) return *home / ".config";
  return {};
#endif
}

std::filesystem::path ranchaFolder() {
  if (const char* overrideRoot = std::getenv("RANCHA_MANAGED_ROOT"); overrideRoot && *overrideRoot) {
    return pathFromUtf8(overrideRoot);
  }
#ifdef _WIN32
  auto profile = knownFolder(FOLDERID_Profile);
  if (!profile) profile = envWide(L"USERPROFILE");
  if (profile && !profile->empty()) return *profile / "Rancha";
  auto drive = envWide(L"HOMEDRIVE");
  auto homePath = envWide(L"HOMEPATH");
  if (drive && homePath && !drive->empty() && !homePath->empty()) {
    return fs::path((drive->wstring() + homePath->wstring())) / "Rancha";
  }
  return {};
#else
  auto home = env("HOME");
  if (usable(home)) return *home / "Rancha";
  return {};
#endif
}

std::filesystem::path legacyConfigFolder() {
#ifdef _WIN32
  auto base = knownFolder(FOLDERID_RoamingAppData);
  if (!base) base = envWide(L"APPDATA");
  if (!base || base->empty()) return {};
  return *base / kAppId;
#else
  const fs::path base = appDataFolder(std::nullopt, env("XDG_CONFIG_HOME"), env("HOME"));
  if (base.empty()) return {};
  return base / kAppId;
#endif
}

DataPaths dataPaths() {
  const fs::path folder = ranchaFolder();
  if (folder.empty()) throw std::runtime_error("Could not find the Rancha folder (no home folder).");
  return DataPaths{folder / kDataFolderName};
}

std::size_t migrateLegacyFolders(const std::filesystem::path& legacyConfigRoot,
                                 const std::vector<std::filesystem::path>& legacyDataRoots,
                                 const std::vector<std::filesystem::path>& legacyCacheRoots,
                                 const std::filesystem::path& newRoot) {
  if (newRoot.empty()) return 0;
  std::size_t movedCount = 0;
  std::vector<std::pair<fs::path, fs::path>> moved;
  auto moveAndRemember = [&](const fs::path& source, const fs::path& target) {
    if (source.empty() || target.empty() || !pathPresent(source)) return;
    if (moveEntry(source, target)) {
      moved.emplace_back(source, target);
      ++movedCount;
    }
  };

  // Main app data folder first: when the destination does not exist yet this is one rename.
  if (!legacyConfigRoot.empty() && pathPresent(legacyConfigRoot)) {
    moveAndRemember(legacyConfigRoot, newRoot);
  }

  // Downloads, themes, sound packs and prefixes from the old <data home>/rancha folder.
  for (const fs::path& dataRoot : legacyDataRoots) {
    if (dataRoot.empty() || !pathPresent(dataRoot)) continue;
    for (const char* name : {"themes", "sounds", "tools", "prefixes", "store-cache"}) {
      const fs::path source = dataRoot / name;
      if (!pathPresent(source)) continue;
      moveAndRemember(source, newRoot / name);
    }
    // The old folder may also hold the direct cache folders in some builds.
    for (const char* cacheName : {"previews", "notification-covers"}) {
      const fs::path source = dataRoot / cacheName;
      if (!pathPresent(source)) continue;
      moveAndRemember(source, newRoot / "cache" / cacheName);
    }
  }

  // Qt cache folders (notification covers and video previews).
  for (const fs::path& cacheRoot : legacyCacheRoots) {
    if (cacheRoot.empty() || !pathPresent(cacheRoot)) continue;
    // A root may itself be the old previews/notification-covers folder.
    const std::string name = utf8Of(cacheRoot.filename());
    if (name == "previews" || name == "notification-covers") {
      moveAndRemember(cacheRoot, newRoot / "cache" / name);
      continue;
    }
    for (const char* cacheName : {"previews", "notification-covers"}) {
      const fs::path source = cacheRoot / cacheName;
      if (!pathPresent(source)) continue;
      moveAndRemember(source, newRoot / "cache" / cacheName);
    }
  }

  if (!moved.empty()) {
    try {
      rewriteJsonPaths(newRoot, moved);
    } catch (...) {
      // A damaged config must never block startup; the folders themselves are already in place.
    }
  }
  return movedCount;
}

void migrateLegacyData() {
  try {
    const fs::path folder = ranchaFolder();
    if (folder.empty()) return;
    const fs::path newRoot = folder / kDataFolderName;
    migrateLegacyFolders(legacyConfigFolder(), legacyDataRoots(), legacyCacheRoots(), newRoot);
  } catch (...) {
    // Startup must keep working even when an old folder cannot be read or moved.
  }
}

}  // namespace rancha
