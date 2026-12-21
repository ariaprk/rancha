// Gaming settings (R10): gaming.json, checked like settings.json. See gaming_settings.h.
#include "rancha/gaming_settings.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>

#include "rancha/settings.h"  // jsTrim, Range

namespace rancha {
namespace {

using nlohmann::json;
using nlohmann::ordered_json;

constexpr std::size_t kMaxPathText = 4096;
constexpr std::size_t kMaxEnvKey = 128;
constexpr std::size_t kMaxEnvValue = 4000;
constexpr std::size_t kMaxArgs = 1000;
constexpr std::size_t kMaxGameId = 64;

const json* field(const json& object, const char* key) {
  if (!object.is_object()) return nullptr;
  const auto it = object.find(key);
  return it == object.end() ? nullptr : &*it;
}

bool flag(const json* value, bool fallback) { return value && value->is_boolean() ? value->get<bool>() : fallback; }

/// A string of at most `max` bytes without NUL characters, or nothing.
std::optional<std::string> text(const json* value, std::size_t max) {
  if (!value || !value->is_string()) return std::nullopt;
  std::string out = value->get<std::string>();
  if (out.size() > max || out.find('\0') != std::string::npos) return std::nullopt;
  return out;
}

/// A finite number, rounded (halves up, like JavaScript's Math.round), then kept inside the range.
int whole(const json* value, Range range, int fallback) {
  if (!value || !value->is_number()) return fallback;
  const double raw = value->get<double>();
  if (!std::isfinite(raw)) return fallback;
  const double down = std::floor(raw);
  const double rounded = raw - down >= 0.5 ? down + 1 : down;
  return static_cast<int>(std::clamp(rounded, static_cast<double>(range.min), static_cast<double>(range.max)));
}

bool isLetter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

/// An environment variable name: a letter or "_" first, then letters, digits and "_".
bool isEnvKey(std::string_view key) {
  if (key.empty() || key.size() > kMaxEnvKey) return false;
  if (!isLetter(key.front()) && key.front() != '_') return false;
  return std::all_of(key.begin(), key.end(), [](char c) { return isLetter(c) || isDigit(c) || c == '_'; });
}

/// Item ids are UUIDs; anything that could leave a folder or break a file name is refused.
bool isGameId(std::string_view id) {
  if (id.empty() || id.size() > kMaxGameId) return false;
  return std::all_of(id.begin(), id.end(), [](char c) { return isLetter(c) || isDigit(c) || c == '_' || c == '-'; });
}

std::string pathText(const json* value) {
  const auto raw = text(value, kMaxPathText);
  return raw ? jsTrim(*raw) : std::string();
}

/// A DXVK / VKD3D version folder name: letters, digits, '.', '_' and '-', never "." / ".." or a path.
std::string versionText(const json* value, const std::string& fallback) {
  const auto raw = text(value, 64);
  if (!raw) return fallback;
  const std::string clean = jsTrim(*raw);
  if (clean.empty()) return std::string();
  if (clean == "." || clean == "..") return fallback;
  const bool ok = std::all_of(clean.begin(), clean.end(), [](char c) {
    return isLetter(c) || isDigit(c) || c == '.' || c == '_' || c == '-';
  });
  return ok ? clean : fallback;
}

WineOptions optionsFrom(const json* raw, const WineOptions& base) {
  if (!raw || !raw->is_object()) return base;
  WineOptions options = base;
  options.esync = flag(field(*raw, "esync"), base.esync);
  options.fsync = flag(field(*raw, "fsync"), base.fsync);
  options.ntsync = flag(field(*raw, "ntsync"), base.ntsync);
  options.fsr = flag(field(*raw, "fsr"), base.fsr);
  options.fsrStrength = whole(field(*raw, "fsrStrength"), kFsrStrengthRange, base.fsrStrength);
  options.showFps = flag(field(*raw, "showFps"), base.showFps);
  options.useUmu = flag(field(*raw, "useUmu"), base.useUmu);
  options.vsync = flag(field(*raw, "vsync"), base.vsync);
  options.hdr = flag(field(*raw, "hdr"), base.hdr);
  options.nvidiaOffload = flag(field(*raw, "nvidiaOffload"), base.nvidiaOffload);
  options.wayland = flag(field(*raw, "wayland"), base.wayland);
  options.wow64 = flag(field(*raw, "wow64"), base.wow64);
  options.verboseLogs = flag(field(*raw, "verboseLogs"), base.verboseLogs);
  options.dxvkVersion = versionText(field(*raw, "dxvkVersion"), base.dxvkVersion);
  options.vkd3dVersion = versionText(field(*raw, "vkd3dVersion"), base.vkd3dVersion);
  if (const json* env = field(*raw, "env"); env && env->is_array()) {
    options.env.clear();
    for (const json& row : *env) {
      if (options.env.size() >= kMaxEnvVars) break;
      if (!row.is_object()) continue;
      const auto key = text(field(row, "key"), kMaxEnvKey * 2);
      const auto value = text(field(row, "value"), kMaxEnvValue);
      if (!key || !value) continue;
      std::string name = jsTrim(*key);
      if (!isEnvKey(name)) continue;
      const bool known = std::any_of(options.env.begin(), options.env.end(),
                                     [&](const auto& pair) { return pair.first == name; });
      if (known) continue;  // the first one counts, like the list shows it
      options.env.emplace_back(std::move(name), *value);
    }
  }
  if (const auto args = text(field(*raw, "args"), kMaxArgs)) options.args = *args;
  if (const auto verbs = text(field(*raw, "verbs"), kMaxArgs)) options.verbs = *verbs;
  if (const json* w = field(*raw, "wrappers"); w && w->is_object()) {
    WrapperOptions& out = options.wrappers;
    const WrapperOptions& was = base.wrappers;
    constexpr Range size{0, kMaxGamescopeSize};
    out.gamescope = flag(field(*w, "gamescope"), was.gamescope);
    out.gamescopeWidth = whole(field(*w, "gamescopeWidth"), size, was.gamescopeWidth);
    out.gamescopeHeight = whole(field(*w, "gamescopeHeight"), size, was.gamescopeHeight);
    out.gamescopeGameWidth = whole(field(*w, "gamescopeGameWidth"), size, was.gamescopeGameWidth);
    out.gamescopeGameHeight = whole(field(*w, "gamescopeGameHeight"), size, was.gamescopeGameHeight);
    out.gamescopeFullscreen = flag(field(*w, "gamescopeFullscreen"), was.gamescopeFullscreen);
    if (const auto v = text(field(*w, "gamescopeArgs"), kMaxArgs)) out.gamescopeArgs = *v;
    out.mangohud = flag(field(*w, "mangohud"), was.mangohud);
    out.gamemode = flag(field(*w, "gamemode"), was.gamemode);
    if (const auto v = text(field(*w, "wrappers"), kMaxArgs)) out.wrappers = *v;
    out.fpsLimit = whole(field(*w, "fpsLimit"), Range{0, kMaxFpsLimit}, was.fpsLimit);
    if (const auto v = text(field(*w, "limiter"), 32)) out.limiter = fpsLimiterFromName(*v);
  }
  return options;
}

ordered_json optionsJson(const WineOptions& options) {
  ordered_json out;
  out["esync"] = options.esync;
  out["fsync"] = options.fsync;
  out["ntsync"] = options.ntsync;
  out["fsr"] = options.fsr;
  out["fsrStrength"] = options.fsrStrength;
  out["showFps"] = options.showFps;
  out["useUmu"] = options.useUmu;
  out["vsync"] = options.vsync;
  out["hdr"] = options.hdr;
  out["nvidiaOffload"] = options.nvidiaOffload;
  out["wayland"] = options.wayland;
  out["wow64"] = options.wow64;
  out["verboseLogs"] = options.verboseLogs;
  out["dxvkVersion"] = options.dxvkVersion;
  out["vkd3dVersion"] = options.vkd3dVersion;
  ordered_json env = ordered_json::array();
  for (const auto& [key, value] : options.env) {
    ordered_json row;
    row["key"] = key;
    row["value"] = value;
    env.push_back(std::move(row));
  }
  out["env"] = std::move(env);
  out["args"] = options.args;
  out["verbs"] = options.verbs;
  const WrapperOptions& w = options.wrappers;
  ordered_json wrappers;
  wrappers["gamescope"] = w.gamescope;
  wrappers["gamescopeWidth"] = w.gamescopeWidth;
  wrappers["gamescopeHeight"] = w.gamescopeHeight;
  wrappers["gamescopeGameWidth"] = w.gamescopeGameWidth;
  wrappers["gamescopeGameHeight"] = w.gamescopeGameHeight;
  wrappers["gamescopeFullscreen"] = w.gamescopeFullscreen;
  wrappers["gamescopeArgs"] = w.gamescopeArgs;
  wrappers["mangohud"] = w.mangohud;
  wrappers["gamemode"] = w.gamemode;
  wrappers["wrappers"] = w.wrappers;
  wrappers["fpsLimit"] = w.fpsLimit;
  wrappers["limiter"] = fpsLimiterName(w.limiter);
  out["wrappers"] = std::move(wrappers);
  return out;
}

}  // namespace

bool isEnvVarName(std::string_view key) { return isEnvKey(key); }

GamingSettings sanitizeGaming(const nlohmann::json& raw) {
  GamingSettings s;
  if (!raw.is_object()) return s;
  s.defaultBuild = pathText(field(raw, "defaultBuild"));
  s.prefixesFolder = pathText(field(raw, "prefixesFolder"));
  s.prefixTemplate = pathText(field(raw, "prefixTemplate"));
  s.useUmu = flag(field(raw, "useUmu"), s.useUmu);
  s.showValveProton = flag(field(raw, "showValveProton"), s.showValveProton);
  if (const json* list = field(raw, "customBuilds"); list && list->is_array()) {
    for (const json& entry : *list) {
      if (s.customBuilds.size() >= kMaxCustomBuilds) break;
      std::string path = pathText(&entry);
      if (path.empty()) continue;
      if (std::find(s.customBuilds.begin(), s.customBuilds.end(), path) == s.customBuilds.end()) {
        s.customBuilds.push_back(std::move(path));
      }
    }
  }
  s.defaults = optionsFrom(field(raw, "defaults"), WineOptions{});
  if (const json* start = field(raw, "startDefaults")) s.startDefaults = sanitizeGameOptions(*start);
  if (const json* games = field(raw, "games"); games && games->is_object()) {
    for (const auto& [id, value] : games->items()) {
      if (!isGameId(id) || !value.is_object()) continue;
      GameGaming game;
      game.build = pathText(field(value, "build"));
      game.prefix = pathText(field(value, "prefix"));
      game.options = optionsFrom(field(value, "options"), s.defaults);
      game.start = s.startDefaults;
      if (const json* start = field(value, "start")) game.start = sanitizeGameOptions(*start, s.startDefaults);
      s.games[id] = std::move(game);
    }
  }
  return s;
}

nlohmann::ordered_json toJson(const GamingSettings& settings) {
  ordered_json out;
  out["version"] = 1;
  out["defaultBuild"] = settings.defaultBuild;
  out["prefixesFolder"] = settings.prefixesFolder;
  out["prefixTemplate"] = settings.prefixTemplate;
  out["useUmu"] = settings.useUmu;
  out["showValveProton"] = settings.showValveProton;
  out["customBuilds"] = settings.customBuilds;
  out["defaults"] = optionsJson(settings.defaults);
  out["startDefaults"] = toJson(settings.startDefaults);
  ordered_json games = ordered_json::object();
  for (const auto& [id, game] : settings.games) {
    ordered_json one;
    one["build"] = game.build;
    one["prefix"] = game.prefix;
    one["options"] = optionsJson(game.options);
    one["start"] = toJson(game.start);
    games[id] = std::move(one);
  }
  out["games"] = std::move(games);
  return out;
}

GameGaming gameGaming(const GamingSettings& settings, const std::string& itemId) {
  const auto it = settings.games.find(itemId);
  if (it != settings.games.end()) return it->second;
  GameGaming fresh;
  fresh.options = settings.defaults;
  fresh.start = settings.startDefaults;
  return fresh;
}

// ---- GamingStore ----

GamingStore::GamingStore(std::filesystem::path file) : file_(std::move(file)) {
  std::error_code error;
  if (!std::filesystem::exists(file_, error)) return;
  json raw(json::value_t::discarded);
  {
    // Its own scope, so the file is closed before it is moved aside (Windows cannot move an open file).
    std::ifstream in(file_, std::ios::binary);
    if (!in) return;  // unreadable right now: keep it, start from the defaults
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    raw = json::parse(text, nullptr, false);
  }
  if (raw.is_discarded() || !raw.is_object()) {
    // Damaged: keep it for inspection, start from the defaults. If the move fails, the next save overwrites it.
    auto damaged = file_;
    damaged += ".damaged";
    std::filesystem::rename(file_, damaged, error);
    return;
  }
  current_ = sanitizeGaming(raw);
  existed_ = true;
}

const GamingSettings& GamingStore::replace(const GamingSettings& next) {
  current_ = sanitizeGaming(json::parse(toJson(next).dump()));
  save();
  return current_;
}

const GamingSettings& GamingStore::setGame(const std::string& itemId, const GameGaming& game) {
  if (!isGameId(itemId)) throw std::invalid_argument("Invalid game id.");
  GamingSettings next = current_;
  next.games[itemId] = game;
  return replace(next);
}

const GamingSettings& GamingStore::removeGame(const std::string& itemId) {
  GamingSettings next = current_;
  next.games.erase(itemId);
  return replace(next);
}

void GamingStore::save() const {
  if (file_.has_parent_path()) std::filesystem::create_directories(file_.parent_path());
  auto temporary = file_;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << toJson(current_).dump(2);
    out.close();
    if (!out) throw std::runtime_error("Could not save the gaming settings.");
  }
  std::filesystem::rename(temporary, file_);  // replaces the old file in one step
}

}  // namespace rancha
