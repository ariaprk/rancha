#include "rancha/steam_library.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_set>

#include "rancha/file_kinds.h"  // pathFromUtf8

namespace rancha::steam {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

char lowerChar(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool equalNoCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (lowerChar(a[i]) != lowerChar(b[i])) return false;
  }
  return true;
}

bool startsWithNoCase(std::string_view text, std::string_view prefix) {
  return text.size() >= prefix.size() && equalNoCase(text.substr(0, prefix.size()), prefix);
}

bool endsWithNoCase(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && equalNoCase(text.substr(text.size() - suffix.size()), suffix);
}

bool allDigits(std::string_view text) {
  return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

std::string trim(std::string_view text) {
  std::size_t from = 0;
  std::size_t to = text.size();
  while (from < to && isSpace(text[from])) ++from;
  while (to > from && isSpace(text[to - 1])) --to;
  return std::string(text.substr(from, to - from));
}

std::string join(const std::string& base, std::string_view name) {
  if (base.empty()) return std::string(name);
  const char last = base.back();
  if (last == '/' || last == '\\') return base + std::string(name);
  return base + "/" + std::string(name);
}

template <class Number>
std::optional<Number> parseNumber(const std::string* text) {
  if (!text) return std::nullopt;
  const std::string value = trim(*text);
  if (!allDigits(value) || value.size() > 19) return std::nullopt;
  std::istringstream in(value);
  Number number{};
  in >> number;
  if (in.fail()) return std::nullopt;
  return number;
}

// ---- tokens of a KeyValues file
struct Token {
  enum class Type { Text, Open, Close } type = Type::Text;
  std::string text;
};

std::vector<Token> tokenize(std::string_view input) {
  if (input.size() >= 3 && static_cast<unsigned char>(input[0]) == 0xEF && static_cast<unsigned char>(input[1]) == 0xBB &&
      static_cast<unsigned char>(input[2]) == 0xBF) {
    input.remove_prefix(3);  // a UTF-8 byte order mark
  }
  std::vector<Token> out;
  std::size_t i = 0;
  const std::size_t n = input.size();
  while (i < n) {
    const char c = input[i];
    if (isSpace(c)) {
      ++i;
    } else if (c == '/' && i + 1 < n && input[i + 1] == '/') {  // a comment to the end of the line
      while (i < n && input[i] != '\n') ++i;
    } else if (c == '{') {
      out.push_back({Token::Type::Open, {}});
      ++i;
    } else if (c == '}') {
      out.push_back({Token::Type::Close, {}});
      ++i;
    } else if (c == '[') {  // a condition such as [$WIN32]: ignored
      while (i < n && input[i] != ']') ++i;
      if (i < n) ++i;
    } else if (c == '"') {
      ++i;
      std::string text;
      while (i < n && input[i] != '"') {
        if (input[i] == '\\' && i + 1 < n) {
          const char next = input[i + 1];
          if (next == '\\' || next == '"') {
            text += next;
          } else if (next == 'n') {
            text += '\n';
          } else if (next == 't') {
            text += '\t';
          } else {  // not an escape Steam writes (an unescaped Windows path): keep both characters
            text += '\\';
            text += next;
          }
          i += 2;
        } else {
          text += input[i++];
        }
      }
      if (i < n) ++i;  // the closing quote
      out.push_back({Token::Type::Text, std::move(text)});
    } else {  // a word without quotes
      std::string text;
      while (i < n && !isSpace(input[i]) && input[i] != '{' && input[i] != '}' && input[i] != '"') text += input[i++];
      out.push_back({Token::Type::Text, std::move(text)});
    }
  }
  return out;
}

void parseObject(const std::vector<Token>& tokens, std::size_t& pos, Vdf& into, int depth) {
  while (pos < tokens.size()) {
    const Token& token = tokens[pos];
    if (token.type == Token::Type::Close) {
      ++pos;
      return;
    }
    if (token.type == Token::Type::Open) {  // a "{" without a key: skipped
      ++pos;
      continue;
    }
    ++pos;
    if (pos >= tokens.size()) return;
    const Token& next = tokens[pos];
    if (next.type == Token::Type::Text) {
      Vdf value;
      value.text = next.text;
      into.children.emplace_back(token.text, std::move(value));
      ++pos;
    } else if (next.type == Token::Type::Open) {
      ++pos;
      Vdf child;
      child.isObject = true;
      if (depth < 64) {
        parseObject(tokens, pos, child, depth + 1);
      } else {  // far too deep for a real Steam file: skip the rest of this object
        int open = 1;
        while (pos < tokens.size() && open > 0) {
          if (tokens[pos].type == Token::Type::Open) ++open;
          if (tokens[pos].type == Token::Type::Close) --open;
          ++pos;
        }
      }
      into.children.emplace_back(token.text, std::move(child));
    } else {
      return;  // a key followed by "}": the file is broken here
    }
  }
}

std::optional<std::string> libraryPath(std::string_view raw) {
  std::string path = trim(raw);
  if (path.empty()) return std::nullopt;
  if (path.size() == 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':') path += '\\';
  return path;
}

std::string utf8Of(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

constexpr std::array<std::string_view, 6> kToolIds = {
    "228980",   // Steamworks Common Redistributables
    "250820",   // SteamVR
    "1070560",  // Steam Linux Runtime 1.0 (scout)
    "1391110",  // Steam Linux Runtime 2.0 (soldier)
    "1628350",  // Steam Linux Runtime 3.0 (sniper)
    "1826330",  // Proton EasyAntiCheat Runtime
};
constexpr std::array<std::string_view, 4> kToolNames = {"Proton ", "Steam Linux Runtime",
                                                       "Steamworks Common Redistributables", "SteamVR"};
constexpr std::uint64_t kFullyInstalled = 1u << 2;  // StateFlags: stays set while an update downloads
constexpr std::array<std::string_view, 3> kCoverNames = {"library_600x900_2x.jpg", "library_600x900.jpg",
                                                        "library_capsule.jpg"};
constexpr std::string_view kRunLink = "steam://rungameid/";

}  // namespace

const Vdf* Vdf::get(std::string_view key) const {
  for (const auto& [name, child] : children) {
    if (equalNoCase(name, key)) return &child;
  }
  return nullptr;
}

const std::string* Vdf::value(std::string_view key) const {
  const Vdf* child = get(key);
  return child && !child->isObject ? &child->text : nullptr;
}

Vdf parseVdf(std::string_view text) {
  const std::vector<Token> tokens = tokenize(text);
  Vdf root;
  root.isObject = true;
  std::size_t pos = 0;
  while (pos < tokens.size()) {
    parseObject(tokens, pos, root, 0);  // a stray "}" at the top ends one pass; the rest is read too
  }
  return root;
}

std::optional<std::string> normalizeWindowsPath(std::string_view raw) {
  std::string path = trim(raw);
  while (!path.empty() && path.front() == '"') path.erase(path.begin());
  while (!path.empty() && path.back() == '"') path.pop_back();
  path = trim(path);
  std::replace(path.begin(), path.end(), '/', '\\');
  const auto isDriveRoot = [](const std::string& p) {
    return p.size() == 3 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':' && p[2] == '\\';
  };
  while (path.size() > 1 && path.back() == '\\' && !isDriveRoot(path)) path.pop_back();
  if (path.size() == 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':') path += '\\';
  if (path.find_first_not_of('\\') == std::string::npos) return std::nullopt;
  return path;
}

std::vector<std::string> windowsSteamCandidates(const std::vector<std::string>& registryValues,
                                                const std::string& programFilesX86, const std::string& programFiles) {
  std::vector<std::string> out;
  std::unordered_set<std::string> seen;
  const auto add = [&](std::string_view raw) {
    const auto path = normalizeWindowsPath(raw);
    if (!path) return;
    std::string key = *path;
    std::transform(key.begin(), key.end(), key.begin(), lowerChar);
    if (seen.insert(key).second) out.push_back(*path);
  };
  for (const std::string& value : registryValues) add(value);
  if (!trim(programFilesX86).empty()) add(join(*normalizeWindowsPath(programFilesX86), "Steam"));
  if (!trim(programFiles).empty()) add(join(*normalizeWindowsPath(programFiles), "Steam"));
  if (out.empty()) add("C:\\Program Files (x86)\\Steam");
  return out;
}

SteamFs realSteamFs() {
  namespace fs = std::filesystem;
  SteamFs out;
  out.isDir = [](const std::string& path) {
    std::error_code error;
    return fs::is_directory(pathFromUtf8(path), error);
  };
  const auto list = [](const std::string& path, bool wantFolders) {
    std::vector<std::string> names;
    std::error_code error;
    fs::directory_iterator it(pathFromUtf8(path), error);
    if (error) return names;
    for (const fs::directory_entry& entry : it) {
      std::error_code kindError;
      const bool folder = entry.is_directory(kindError);
      if (kindError) continue;
      const bool file = !folder && entry.is_regular_file(kindError);
      if ((wantFolders && folder) || (!wantFolders && file && !kindError)) names.push_back(utf8Of(entry.path().filename()));
      if (names.size() >= 10000) break;  // a sane cap for one folder
    }
    return names;
  };
  out.files = [list](const std::string& path) { return list(path, false); };
  out.folders = [list](const std::string& path) { return list(path, true); };
  out.readText = [](const std::string& path) -> std::optional<std::string> {
    std::error_code error;
    const auto size = fs::file_size(pathFromUtf8(path), error);
    if (error || size > 16 * 1024 * 1024) return std::nullopt;  // Steam's text files are small
    std::ifstream file(pathFromUtf8(path), std::ios::binary);
    if (!file) return std::nullopt;
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
  };
  out.canonical = [](const std::string& path) {
    std::error_code error;
    const fs::path real = fs::canonical(pathFromUtf8(path), error);
    return error ? path : utf8Of(real);
  };
  return out;
}

std::vector<std::string> steamInstalls(const std::vector<std::string>& candidates, const SteamFs& fs) {
  std::vector<std::string> out;
  std::unordered_set<std::string> seen;
  for (const std::string& dir : candidates) {
    if (!fs.isDir(dir) || !fs.isDir(join(dir, "steamapps"))) continue;
    if (seen.insert(fs.canonical ? fs.canonical(dir) : dir).second) out.push_back(dir);
  }
  return out;
}

std::vector<std::string> libraryFolders(const Vdf& doc) {
  std::vector<std::string> out;
  const Vdf* root = doc.get("libraryfolders");
  if (!root || !root->isObject) return out;
  for (const auto& [key, entry] : root->children) {
    if (!allDigits(key)) continue;
    const std::string* raw = entry.isObject ? entry.value("path") : &entry.text;
    if (!raw) continue;
    if (auto path = libraryPath(*raw)) out.push_back(std::move(*path));
  }
  return out;
}

std::vector<std::string> configLibraryFolders(const Vdf& doc) {
  std::vector<std::string> out;
  const Vdf* node = &doc;
  for (const char* key : {"InstallConfigStore", "Software", "Valve", "Steam"}) {
    node = node->get(key);
    if (!node) return out;
  }
  constexpr std::string_view prefix = "BaseInstallFolder_";
  for (const auto& [key, entry] : node->children) {
    if (!startsWithNoCase(key, prefix) || !allDigits(std::string_view(key).substr(prefix.size())) || entry.isObject) continue;
    if (auto path = libraryPath(entry.text)) out.push_back(std::move(*path));
  }
  return out;
}

std::vector<std::string> steamLibraries(const std::vector<std::string>& installs, const SteamFs& fs) {
  std::vector<std::string> candidates;
  for (const std::string& install : installs) {
    candidates.push_back(install);
    for (const char* file : {"config/libraryfolders.vdf", "steamapps/libraryfolders.vdf"}) {
      if (const auto text = fs.readText(join(install, file))) {
        for (std::string& dir : libraryFolders(parseVdf(*text))) candidates.push_back(std::move(dir));
      }
    }
    if (const auto text = fs.readText(join(install, "config/config.vdf"))) {
      for (std::string& dir : configLibraryFolders(parseVdf(*text))) candidates.push_back(std::move(dir));
    }
  }
  std::vector<std::string> out;
  std::unordered_set<std::string> seen;
  for (const std::string& dir : candidates) {
    if (!fs.isDir(join(dir, "steamapps"))) continue;
    std::string key = fs.canonical ? fs.canonical(dir) : dir;
#ifdef _WIN32
    std::replace(key.begin(), key.end(), '/', '\\');
    while (key.size() > 3 && key.back() == '\\') key.pop_back();
    std::transform(key.begin(), key.end(), key.begin(), lowerChar);
#endif
    if (seen.insert(key).second) out.push_back(dir);
  }
  return out;
}

bool isSteamTool(std::string_view appId, std::string_view name) {
  if (std::find(kToolIds.begin(), kToolIds.end(), appId) != kToolIds.end()) return true;
  return std::any_of(kToolNames.begin(), kToolNames.end(), [&](std::string_view p) { return name.substr(0, p.size()) == p; });
}

std::optional<SteamGame> parseManifest(std::string_view text, const std::string& library) {
  const Vdf doc = parseVdf(text);
  const Vdf* state = doc.get("AppState");
  if (!state || !state->isObject) return std::nullopt;
  const auto field = [&](std::string_view key) -> std::string {
    const std::string* value = state->value(key);
    return value ? trim(*value) : std::string();
  };
  SteamGame game;
  game.appId = field("appid");
  game.name = field("name");
  const std::string installDir = field("installdir");
  if (!allDigits(game.appId) || game.name.empty() || installDir.empty()) return std::nullopt;
  // The folder name comes from a file: it must stay inside steamapps/common.
  if (installDir == "." || installDir == ".." || installDir.find('/') != std::string::npos ||
      installDir.find('\\') != std::string::npos) {
    return std::nullopt;
  }
  const auto flags = parseNumber<std::uint64_t>(state->value("StateFlags"));
  if (!flags || (*flags & kFullyInstalled) == 0 || isSteamTool(game.appId, game.name)) return std::nullopt;
  game.installPath = join(join(join(library, "steamapps"), "common"), installDir);
  game.sizeOnDisk = parseNumber<std::uint64_t>(state->value("SizeOnDisk")).value_or(0);
  if (const auto updated = parseNumber<std::int64_t>(state->value("LastUpdated")); updated && *updated > 0) {
    game.lastUpdated = *updated;
  }
  return game;
}

std::vector<SteamGame> installedGames(const std::vector<std::string>& libraries, const SteamFs& fs) {
  std::map<std::string, SteamGame> byId;
  for (const std::string& library : libraries) {
    const std::string steamapps = join(library, "steamapps");
    for (const std::string& file : fs.files(steamapps)) {
      if (!startsWithNoCase(file, "appmanifest_") || !endsWithNoCase(file, ".acf")) continue;
      const auto text = fs.readText(join(steamapps, file));
      if (!text) continue;
      auto game = parseManifest(*text, library);
      if (!game) continue;
      const auto kept = byId.find(game->appId);
      if (kept == byId.end()) {
        byId.emplace(game->appId, std::move(*game));
      } else if (!fs.isDir(kept->second.installPath) && fs.isDir(game->installPath)) {
        kept->second = std::move(*game);
      }
    }
  }
  std::vector<SteamGame> out;
  out.reserve(byId.size());
  for (auto& entry : byId) out.push_back(std::move(entry.second));
  std::sort(out.begin(), out.end(), [](const SteamGame& a, const SteamGame& b) {
    std::string left = a.name;
    std::string right = b.name;
    std::transform(left.begin(), left.end(), left.begin(), lowerChar);
    std::transform(right.begin(), right.end(), right.begin(), lowerChar);
    return left != right ? left < right : a.appId < b.appId;
  });
  return out;
}

std::optional<std::string> cachedCover(const std::vector<std::string>& installs, std::string_view appId, const SteamFs& fs) {
  if (!allDigits(appId)) return std::nullopt;
  for (const std::string_view wanted : kCoverNames) {
    for (const std::string& install : installs) {
      const std::string root = join(join(join(install, "appcache"), "librarycache"), appId);
      // Newer Steam keeps the pictures one folder down; the folder itself comes first.
      std::vector<std::string> places{root};
      for (const std::string& folder : fs.folders(root)) places.push_back(join(root, folder));
      for (const std::string& place : places) {
        for (const std::string& file : fs.files(place)) {
          if (equalNoCase(file, wanted)) return join(place, file);
        }
      }
    }
  }
  return std::nullopt;
}

std::string gameLink(std::string_view appId) { return std::string(kRunLink) + std::string(appId); }

std::optional<std::string> appIdOfLink(std::string_view target) {
  if (!startsWithNoCase(target, kRunLink)) return std::nullopt;
  std::string_view id = target.substr(kRunLink.size());
  while (!id.empty() && id.back() == '/') id.remove_suffix(1);
  if (!allDigits(id)) return std::nullopt;
  return std::string(id);
}

}  // namespace rancha::steam
