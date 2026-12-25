#pragma once
// PLAYLISTS (R11, Qt app only): the user's playlists of the Music page (the tabs at the top, like Tauon's playlist
// bar). Kept in the data folder as playlists.json:
//   {"version": 1, "playlists": [{"id": "pl-…", "name": "Road trip", "items": ["<item id>", …], "folders": ["/music/…"]}]}
// A playlist holds library item ids in its own order, each song at most once. "folders" are the folder roots
// the playlist was given: rescanning them finds added songs (and drops songs whose files are gone).
// Songs that were removed from the library are left in the file (the list hides them), so restoring a backup brings them back.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rancha {

struct Playlist {
  std::string id;
  std::string name;
  std::vector<std::string> items;
  std::vector<std::string> folders;  // folder roots this playlist watches (music folders)
  bool operator==(const Playlist&) const = default;
};

// The JSON text of the file, and back. A broken body gives no playlists; entries without an id are skipped, a
// repeated id keeps only the first one, an empty name becomes "Playlist".
std::string playlistsToJson(const std::vector<Playlist>& lists);
std::vector<Playlist> playlistsFromJson(const std::string& body);

// Reads / writes the file (written to a .tmp first, then renamed). A missing file gives no playlists.
std::vector<Playlist> loadPlaylists(const std::filesystem::path& file);
bool savePlaylists(const std::filesystem::path& file, const std::vector<Playlist>& lists);

// "pl-" + 12 hex digits from `seed`, made unique among `lists`.
std::string newPlaylistId(const std::vector<Playlist>& lists, std::uint64_t seed);

// Legacy cleanup (files saved before version 2): the old Music page copied a folder-source playlist's
// folder list onto every playlist that held songs from that folder. Keep each folder only on its real
// source (name matching the folder, otherwise the first playlist that had it) so manual playlists are
// not treated as folder imports.
void migrateLegacyFolderSources(std::vector<Playlist>& lists);

// "Playlist", "Playlist 2", … : the first name no playlist uses yet (case-insensitive).
std::string uniquePlaylistName(const std::vector<Playlist>& lists, const std::string& base);

// Edits of one playlist. `at` < 0 or past the end = at the end. `insertSongs` skips empty ids and songs already
// in the list (so a song can never appear twice). Out-of-range indexes change nothing.
void insertSongs(Playlist& list, const std::vector<std::string>& ids, int at);
void removeSongsAt(Playlist& list, std::vector<int> indexes);
void moveSong(Playlist& list, int from, int to);
// Drops every entry whose id is in `ids` (the songs were deleted from the library for good).
int forgetSongs(Playlist& list, const std::vector<std::string>& ids);

// The index of the playlist with this id, or -1.
int findPlaylist(const std::vector<Playlist>& lists, const std::string& id);

}  // namespace rancha
