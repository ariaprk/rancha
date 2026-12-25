// Playlists of the Music page (R11), see rancha/playlists.h.
#include "rancha/playlists.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>

namespace rancha {

namespace {

using nlohmann::json;

std::string trimmed(const std::string& s) {
  std::size_t a = 0;
  std::size_t b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) --b;
  return s.substr(a, b - a);
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

}  // namespace

std::string playlistsToJson(const std::vector<Playlist>& lists) {
  json arr = json::array();
  for (const auto& p : lists)
    arr.push_back({{"id", p.id}, {"name", p.name}, {"items", p.items}, {"folders", p.folders}});
  return json{{"version", 2}, {"playlists", arr}}.dump(2);
}

std::vector<Playlist> playlistsFromJson(const std::string& body) {
  std::vector<Playlist> out;
  const json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return out;
  const auto it = j.find("playlists");
  if (it == j.end() || !it->is_array()) return out;
  std::set<std::string> seen;
  for (const auto& e : *it) {
    if (!e.is_object()) continue;
    const auto id = e.find("id");
    if (id == e.end() || !id->is_string()) continue;
    Playlist p;
    p.id = trimmed(id->get<std::string>());
    if (p.id.empty() || !seen.insert(p.id).second) continue;
    const auto name = e.find("name");
    if (name != e.end() && name->is_string()) p.name = trimmed(name->get<std::string>());
    if (p.name.empty()) p.name = "Playlist";
    const auto items = e.find("items");
    if (items != e.end() && items->is_array()) {
      std::set<std::string> songs;
      for (const auto& s : *items)
        if (s.is_string() && !s.get<std::string>().empty()) {
          const std::string id = s.get<std::string>();
          if (songs.insert(id).second) p.items.push_back(id);
        }
    }
    const auto folders = e.find("folders");
    if (folders != e.end() && folders->is_array()) {
      std::set<std::string> seenFolders;
      for (const auto& f : *folders)
        if (f.is_string()) {
          const std::string folder = trimmed(f.get<std::string>());
          if (!folder.empty() && seenFolders.insert(folder).second) p.folders.push_back(folder);
        }
    }
    out.push_back(std::move(p));
  }
  return out;
}

void migrateLegacyFolderSources(std::vector<Playlist>& lists) {
  auto baseName = [](const std::string& folder) {
    std::size_t end = folder.size();
    while (end > 1 && (folder[end - 1] == '/' || folder[end - 1] == '\\')) --end;
    std::size_t start = end;
    while (start > 0 && folder[start - 1] != '/' && folder[start - 1] != '\\') --start;
    return lower(folder.substr(start, end - start));
  };
  // Every folder root found in the file is a candidate; keep it only on the playlist that imported it.
  std::vector<std::string> seen;
  for (const Playlist& p : lists)
    for (const std::string& f : p.folders)
      if (std::find(seen.begin(), seen.end(), f) == seen.end()) seen.push_back(f);
  for (const std::string& folder : seen) {
    int winner = -1;
    const std::string base = baseName(folder);
    for (int i = 0; i < static_cast<int>(lists.size()); ++i) {
      const Playlist& p = lists[static_cast<size_t>(i)];
      if (std::find(p.folders.begin(), p.folders.end(), folder) == p.folders.end()) continue;
      if (lower(p.name) == base) { winner = i; break; }
      if (winner < 0) winner = i;
    }
    if (winner < 0) continue;
    for (int i = 0; i < static_cast<int>(lists.size()); ++i) {
      if (i == winner) continue;
      auto& f = lists[static_cast<size_t>(i)].folders;
      f.erase(std::remove(f.begin(), f.end(), folder), f.end());
    }
  }
}

std::vector<Playlist> loadPlaylists(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  const std::string body = ss.str();
  std::vector<Playlist> lists = playlistsFromJson(body);
  const json j = json::parse(body, nullptr, false);
  int version = 1;
  if (j.is_object()) {
    const auto v = j.find("version");
    if (v != j.end() && v->is_number_integer()) version = v->get<int>();
  }
  if (version < 2 && !lists.empty()) {
    migrateLegacyFolderSources(lists);
    savePlaylists(file, lists);
  }
  return lists;
}

bool savePlaylists(const std::filesystem::path& file, const std::vector<Playlist>& lists) {
  std::error_code ec;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
  std::filesystem::path tmp = file;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << playlistsToJson(lists);
    out.flush();
    if (!out) return false;
  }
  std::filesystem::rename(tmp, file, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    return false;
  }
  return true;
}

std::string newPlaylistId(const std::vector<Playlist>& lists, std::uint64_t seed) {
  for (std::uint64_t n = seed;; ++n) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "pl-%012llx", static_cast<unsigned long long>(n & 0xffffffffffffULL));
    if (findPlaylist(lists, buf) < 0) return buf;
  }
}

std::string uniquePlaylistName(const std::vector<Playlist>& lists, const std::string& base) {
  std::string b = trimmed(base);
  if (b.empty()) b = "Playlist";
  auto used = [&](const std::string& name) {
    const std::string l = lower(name);
    return std::any_of(lists.begin(), lists.end(), [&](const Playlist& p) { return lower(p.name) == l; });
  };
  if (!used(b)) return b;
  for (int i = 2;; ++i) {
    const std::string candidate = b + " " + std::to_string(i);
    if (!used(candidate)) return candidate;
  }
}

void insertSongs(Playlist& list, const std::vector<std::string>& ids, int at) {
  // A song appears in a playlist at most once: songs already there (or repeated in `ids`) are skipped.
  std::set<std::string> have(list.items.begin(), list.items.end());
  std::vector<std::string> add;
  for (const auto& id : ids)
    if (!id.empty() && have.insert(id).second) add.push_back(id);
  if (add.empty()) return;
  const int size = static_cast<int>(list.items.size());
  const int pos = at < 0 || at > size ? size : at;
  list.items.insert(list.items.begin() + pos, add.begin(), add.end());
}

void removeSongsAt(Playlist& list, std::vector<int> indexes) {
  std::sort(indexes.begin(), indexes.end());
  indexes.erase(std::unique(indexes.begin(), indexes.end()), indexes.end());
  for (auto it = indexes.rbegin(); it != indexes.rend(); ++it)
    if (*it >= 0 && *it < static_cast<int>(list.items.size())) list.items.erase(list.items.begin() + *it);
}

void moveSong(Playlist& list, int from, int to) {
  const int size = static_cast<int>(list.items.size());
  if (from < 0 || from >= size || to < 0 || to >= size || from == to) return;
  std::string id = list.items[from];
  list.items.erase(list.items.begin() + from);
  list.items.insert(list.items.begin() + to, std::move(id));
}

int forgetSongs(Playlist& list, const std::vector<std::string>& ids) {
  const std::set<std::string> drop(ids.begin(), ids.end());
  const auto before = list.items.size();
  list.items.erase(std::remove_if(list.items.begin(), list.items.end(),
                                  [&](const std::string& id) { return drop.count(id) > 0; }),
                   list.items.end());
  return static_cast<int>(before - list.items.size());
}

int findPlaylist(const std::vector<Playlist>& lists, const std::string& id) {
  for (std::size_t i = 0; i < lists.size(); ++i)
    if (lists[i].id == id) return static_cast<int>(i);
  return -1;
}

}  // namespace rancha
