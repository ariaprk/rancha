#include "rancha/game_imports.h"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>

#include <nlohmann/json.hpp>

namespace rancha::imports {

namespace {

namespace fs = std::filesystem;

std::string readText(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

bool isAbsolutePath(std::string_view path) {
  if (path.empty()) return false;
  if (path[0] == '/' || path[0] == '\\') return true;
  return path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':';
}

std::string expandHome(std::string value, const std::string& home) {
  if (value.size() >= 2 && value[0] == '~' && (value[1] == '/' || value[1] == '\\')) return home + value.substr(1);
  if (value == "~") return home;
  if (!home.empty() && value.rfind("$HOME", 0) == 0 && (value.size() == 5 || value[5] == '/' || value[5] == '\\'))
    return home + value.substr(5);
  return value;
}

std::string joinPath(const std::string& base, const std::string& child) {
  if (child.empty()) return base;
  if (isAbsolutePath(child) || base.empty()) return child;
  std::string out = base;
  if (out.back() != '/' && out.back() != '\\') out += '/';
  std::string rel = child;
  while (!rel.empty() && (rel.front() == '/' || rel.front() == '\\')) rel.erase(rel.begin());
  return out + rel;
}

std::string stringField(const nlohmann::json& object, const char* key) {
  if (!object.is_object()) return {};
  const auto it = object.find(key);
  if (it == object.end() || !it->is_string()) return {};
  return it->get<std::string>();
}

std::string trim(std::string_view text) {
  size_t a = 0, b = text.size();
  while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) --b;
  return std::string(text.substr(a, b - a));
}

std::string unquote(const std::string& text) {
  if (text.size() >= 2 && ((text.front() == '"' && text.back() == '"') || (text.front() == '\'' && text.back() == '\'')))
    return text.substr(1, text.size() - 2);
  return text;
}

}  // namespace

std::vector<StoreGame> parseHeroicLegendary(std::string_view installedJson) {
  std::vector<StoreGame> out;
  const nlohmann::json doc = nlohmann::json::parse(installedJson.begin(), installedJson.end(), nullptr, false);
  if (doc.is_discarded()) return out;
  auto add = [&](const std::string& appName, const nlohmann::json& info) {
    if (!info.is_object()) return;
    const std::string installPath = stringField(info, "install_path");
    const std::string executable = stringField(info, "executable");
    if (installPath.empty() || executable.empty()) return;
    std::string name = stringField(info, "title");
    if (name.empty()) name = appName;
    if (name.empty()) return;
    out.push_back({"Epic Games (Heroic)", name, joinPath(installPath, executable), ""});
  };
  if (doc.is_object()) {
    for (const auto& [appName, info] : doc.items()) add(appName, info);
  } else if (doc.is_array()) {
    for (const auto& info : doc) add(stringField(info, "app_name"), info);
  }
  return out;
}

std::vector<StoreGame> parseHeroicGog(std::string_view installedJson, std::string_view libraryJson) {
  std::vector<StoreGame> out;
  const nlohmann::json doc = nlohmann::json::parse(installedJson.begin(), installedJson.end(), nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) return out;
  std::map<std::string, std::string> titles;
  const nlohmann::json library = nlohmann::json::parse(libraryJson.begin(), libraryJson.end(), nullptr, false);
  if (!library.is_discarded() && library.is_object()) {
    const auto it = library.find("games");
    if (it != library.end() && it->is_array()) {
      for (const auto& game : *it) {
        const std::string app = stringField(game, "app_name");
        const std::string title = stringField(game, "title");
        if (!app.empty() && !title.empty()) titles[app] = title;
      }
    }
  }
  const auto installed = doc.find("installed");
  if (installed == doc.end() || !installed->is_array()) return out;
  for (const auto& info : *installed) {
    if (!info.is_object()) continue;
    const std::string appName = stringField(info, "appName");
    const std::string installPath = stringField(info, "install_path");
    std::string executable = stringField(info, "executable");
    if (appName.empty() || installPath.empty()) continue;
    if (executable.empty()) executable = installPath;
    std::string name = stringField(info, "title");
    if (name.empty()) {
      const auto title = titles.find(appName);
      name = title != titles.end() ? title->second : appName;
    }
    out.push_back({"GOG (Heroic)", name, joinPath(installPath, executable), ""});
  }
  return out;
}

std::string lutrisConfigValue(std::string_view yaml, std::string_view section, std::string_view key) {
  bool inSection = false;
  size_t start = 0;
  while (start <= yaml.size()) {
    size_t end = yaml.find('\n', start);
    if (end == std::string_view::npos) end = yaml.size();
    std::string_view line = yaml.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    start = end + 1;
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed[0] == '#') continue;
    const bool indented = !line.empty() && (line.front() == ' ' || line.front() == '\t');
    if (!indented) {
      inSection = trimmed.rfind(std::string(section) + ":", 0) == 0;
      continue;
    }
    if (!inSection) continue;
    const size_t colon = trimmed.find(':');
    if (colon == std::string::npos) continue;
    if (trim(trimmed.substr(0, colon)) != key) continue;
    std::string value = trim(trimmed.substr(colon + 1));
    // A trailing comment outside quotes is dropped.
    if (!value.empty() && value.front() != '"' && value.front() != '\'') {
      const size_t hash = value.find(" #");
      if (hash != std::string::npos) value = trim(value.substr(0, hash));
    }
    return unquote(value);
  }
  return {};
}

std::vector<StoreGame> lutrisGames(const std::vector<LutrisRow>& rows) {
  std::vector<StoreGame> out;
  for (const LutrisRow& row : rows) {
    if (row.runner != "wine" && row.runner != "linux") continue;
    std::string exe = unquote(trim(lutrisConfigValue(row.yaml, "game", "exe")));
    if (exe.empty()) exe = row.executable;
    if (exe.empty()) continue;
    if (isAbsolutePath(exe)) {
      // absolute
    } else if (!row.directory.empty() && (row.runner == "linux" || row.runner == "wine")) {
      exe = joinPath(row.directory, exe);
    }
    std::string prefix = row.runner == "wine" ? lutrisConfigValue(row.yaml, "wine", "prefix") : std::string();
    if (prefix.empty() && row.runner == "wine") prefix = lutrisConfigValue(row.yaml, "game", "prefix");
    out.push_back({"Lutris", row.name.empty() ? fs::path(exe).filename().string() : row.name, exe, prefix});
  }
  return out;
}

std::vector<StoreGame> scanHeroic(const std::string& home, const std::string& configHome) {
  std::vector<StoreGame> out;
  const fs::path configRoot = configHome.empty() ? fs::path(home) / ".config" : fs::path(configHome);
  std::vector<fs::path> folders = {configRoot / "heroic",
                                   fs::path(home) / ".config" / "heroic",
                                   fs::path(home) / ".var" / "app" / "com.heroicgameslauncher.hgl" / "config" / "heroic"};
  std::vector<fs::path> seen;
  for (const fs::path& folder : folders) {
    std::error_code ec;
    const fs::path canonical = fs::weakly_canonical(folder, ec);
    if (ec || !fs::is_directory(canonical, ec)) continue;
    if (std::find(seen.begin(), seen.end(), canonical) != seen.end()) continue;
    seen.push_back(canonical);
    const std::string epicJson = readText(canonical / "legendaryConfig" / "legendary" / "installed.json");
    if (!epicJson.empty()) {
      for (StoreGame& game : parseHeroicLegendary(epicJson)) {
        game.target = expandHome(game.target, home);
        out.push_back(std::move(game));
      }
    }
    const std::string gogJson = readText(canonical / "gog_store" / "installed.json");
    if (!gogJson.empty()) {
      const std::string libraryJson = readText(canonical / "store_cache" / "gog_library.json");
      for (StoreGame& game : parseHeroicGog(gogJson, libraryJson)) {
        game.target = expandHome(game.target, home);
        out.push_back(std::move(game));
      }
    }
  }
  return out;
}

std::vector<StoreGame> scanLutris(const std::string& home, const std::string& configHome, const std::string& dataHome) {
  std::vector<StoreGame> out;
  const fs::path configRoot = configHome.empty() ? fs::path(home) / ".config" : fs::path(configHome);
  const fs::path dataRoot = dataHome.empty() ? fs::path(home) / ".local" / "share" : fs::path(dataHome);
  const fs::path flatpak = fs::path(home) / ".var" / "app" / "net.lutris.Lutris";
  const std::vector<fs::path> databases = {
      dataRoot / "lutris" / "pga.db",
      fs::path(home) / ".local" / "share" / "lutris" / "pga.db",
      flatpak / "data" / "lutris" / "pga.db",
  };
  const std::vector<fs::path> configFolders = {
      configRoot / "lutris" / "games",
      fs::path(home) / ".config" / "lutris" / "games",
      dataRoot / "lutris" / "games",
      fs::path(home) / ".local" / "share" / "lutris" / "games",
      flatpak / "config" / "lutris" / "games",
      flatpak / "data" / "lutris" / "games",
  };
  for (const fs::path& database : databases) {
    std::error_code ec;
    if (!fs::is_regular_file(database, ec)) continue;
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(database.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
      if (db) sqlite3_close(db);
      continue;
    }
    auto query = [&](const char* sql, std::vector<LutrisRow>& rows) {
      sqlite3_stmt* stmt = nullptr;
      if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
      while (sqlite3_step(stmt) == SQLITE_ROW) {
        auto text = [&](int column) -> std::string {
          const unsigned char* value = sqlite3_column_text(stmt, column);
          return value ? reinterpret_cast<const char*>(value) : "";
        };
        LutrisRow row;
        row.name = text(0);
        row.runner = text(1);
        row.directory = text(2);
        row.configpath = text(3);
        row.executable = text(4);
        rows.push_back(std::move(row));
      }
      sqlite3_finalize(stmt);
      return true;
    };
    std::vector<LutrisRow> rows;
    if (!query("SELECT name, runner, COALESCE(directory, ''), COALESCE(configpath, ''), COALESCE(executable, '') "
               "FROM games WHERE installed = 1",
               rows)) {
      rows.clear();
      query("SELECT name, runner, COALESCE(directory, ''), COALESCE(configpath, ''), '' FROM games WHERE installed = 1",
            rows);
    }
    sqlite3_close(db);
    for (LutrisRow& row : rows) {
      if (row.runner != "wine" && row.runner != "linux") continue;
      if (!row.configpath.empty()) {
        for (const fs::path& folder : configFolders) {
          const fs::path file = folder / (row.configpath + ".yml");
          std::error_code fileEc;
          if (!fs::is_regular_file(file, fileEc)) continue;
          row.yaml = readText(file);
          break;
        }
      }
      row.directory = expandHome(row.directory, home);
    }
    for (StoreGame& game : lutrisGames(rows)) {
      game.target = expandHome(game.target, home);
      game.prefix = expandHome(game.prefix, home);
      out.push_back(std::move(game));
    }
  }
  return out;
}

}  // namespace rancha::imports
