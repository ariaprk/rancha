#include "SongListModel.h"
#include <algorithm>
#include <unordered_set>
#include <vector>

#include "rancha/folder_watch.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include "rancha/file_kinds.h"
#include "rancha/item.h"

#include <QFile>

#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "SettingsAccess.h"
#include "rancha/data_paths.h"
#include "rancha/database.h"
#include "rancha/item_repository.h"
#include "rancha/lyrics.h"
#include "rancha/settings.h"

namespace {

SongListModel* g_instance = nullptr;

QString q(const std::string& s) { return QString::fromStdString(s); }

// The header names, in kMusicColumns order.
struct ColumnName {
  const char* id;
  const char* name;
};
constexpr ColumnName kNames[] = {
    {"cover", "Cover"},      {"title", "Title"},   {"artist", "Artist"},     {"album", "Album"},
    {"albumArtist", "Album artist"}, {"genre", "Genre"}, {"duration", "Length"}, {"fileName", "File name"},
    {"added", "Added"},      {"tags", "Tags"},     {"lyrics", "Lyrics"},     {"rating", "Rating"},
    {"plays", "Plays"},      {"lastPlayed", "Last played"},
};

bool knownColumn(const std::string& id) {
  return std::any_of(std::begin(rancha::kMusicColumns), std::end(rancha::kMusicColumns),
                     [&](const char* c) { return id == c; });
}

// Default widths (px) of columns the user never resized.
int defaultWidth(const std::string& c) {
  if (c == "cover") return 44;
  if (c == "title") return 260;
  if (c == "artist" || c == "album" || c == "albumArtist") return 180;
  if (c == "fileName" || c == "tags" || c == "genre") return 150;
  if (c == "added" || c == "lastPlayed") return 100;
  if (c == "rating") return 90;
  if (c == "lyrics") return 70;
  return 64;  // duration, plays
}

std::string readSmallFile(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  std::string text;
  text.resize(256 * 1024);  // a .lrc is a few KB; more than this is not a lyric file
  in.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<std::size_t>(in.gcount()));
  return text;
}

}  // namespace

SongListModel* SongListModel::instance() { return g_instance; }

SongListModel::SongListModel(QObject* parent) : QAbstractListModel(parent) {
  g_instance = this;
  if (auto* store = sharedSettingsStoreOrNull()) {
    const rancha::Settings& s = store->get();
    columns_ = s.musicColumns;
    widths_ = s.musicColumnWidths;
    sortColumn_ = s.musicSort.column;
    sortDesc_ = s.musicSort.desc;
  } else {
    columns_ = rancha::Settings{}.musicColumns;
  }
  try {
    const auto paths = rancha::dataPaths();
    infoCache_ = std::make_unique<rancha::SongInfoCache>(paths.songInfo());
    stats_ = std::make_unique<rancha::SongStatsStore>(paths.songStats());
  } catch (const std::exception& e) {
    error_ = QString::fromUtf8(e.what());
  }
  reload();
}

SongListModel::~SongListModel() {
  if (infoCache_) infoCache_->save();
  if (stats_) stats_->save();
  if (g_instance == this) g_instance = nullptr;
}

// ---- reading ---------------------------------------------------------------------------------------------------

void SongListModel::reload() {
  std::vector<rancha::Item> items;
  try {
    const auto paths = rancha::dataPaths();
    rancha::db::Database db(paths.library());
    rancha::ItemRepository repo(db);
    items = repo.listItems();
    error_.clear();
  } catch (const std::exception& e) {
    error_ = QString::fromUtf8(e.what());
  }

  std::vector<rancha::SongRow> rows;
  std::vector<std::string> keep;
  for (const auto& item : items) {
    if (item.kind != rancha::ItemKind::Audio || !item.target || item.target->empty()) continue;
    rancha::SongRow row;
    row.itemId = item.id;
    row.path = *item.target;
    row.fileName = rancha::baseName(row.path);
    row.name = item.name;
    row.tags = item.tags;
    row.addedMs = item.createdAt;
    std::error_code ec;
    row.missing = !std::filesystem::exists(rancha::pathFromUtf8(row.path), ec);
    if (!row.missing && infoCache_) {
      if (auto info = infoCache_->lookup(row.itemId, row.path)) row.info = *info;
    }
    if (stats_) row.stats = stats_->get(row.itemId);
    refreshLyricFlags(row);
    keep.push_back(row.itemId);
    rows.push_back(std::move(row));
  }
  if (infoCache_) {
    if (error_.isEmpty()) infoCache_->sweep(keep);  // never forget songs because the library could not be read
    infoCache_->save();
  }
  if (stats_ && error_.isEmpty()) {
    stats_->sweep(keep);
    stats_->save();
  }

  beginResetModel();
  rows_ = std::move(rows);
  rowById_.clear();
  rowById_.reserve(rows_.size());
  for (std::size_t i = 0; i < rows_.size(); ++i) rowById_.emplace(rows_[i].itemId, i);
  rebuildView();
  endResetModel();
  emit viewChanged();
}

// Lyrics count when any of these has them: a .lrc next to the song, the lyrics in the tags (read once
// with the other tags and kept in the song info cache), or the app's own copy of found lyrics.
void SongListModel::refreshLyricFlags(rancha::SongRow& row) const {
  row.hasLyrics = row.syncedLyrics = row.wordSynced = false;
  if (row.missing) return;
  const auto fromFile = [&row](const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return false;
    const std::string text = readSmallFile(file);
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) return false;
    row.hasLyrics = true;
    const auto parsed = rancha::parseLyrics(text);
    row.syncedLyrics = parsed.synced;
    row.wordSynced = parsed.wordSynced;
    return true;
  };
  if (fromFile(rancha::pathFromUtf8(rancha::lyricFileFor(row.path)))) return;
  if (row.info.hasLyrics) {
    row.hasLyrics = true;
    row.syncedLyrics = row.info.syncedLyrics;
    row.wordSynced = row.info.wordSynced;
    return;
  }
  fromFile(rancha::dataPaths().lyrics() / (row.itemId + ".lrc"));
}

void SongListModel::rebuildView() {
  view_.clear();
  searchTextDirty_ = true;  // the rows may have changed: the search text is built again
  const std::string needle = query_.toStdString();
  if (playlistId_.isEmpty()) {
    for (std::size_t i = 0; i < rows_.size(); ++i)
      if (rancha::songMatches(rows_[i], needle)) view_.push_back(i);
  } else {
    // A playlist: its songs, in its order (a song may be in it twice), then sorted when a header is chosen.
    std::unordered_map<std::string, std::size_t> byId;
    for (std::size_t i = 0; i < rows_.size(); ++i) byId.emplace(rows_[i].itemId, i);
    for (const auto& id : playlistItems_)
      if (auto it = byId.find(id); it != byId.end() && rancha::songMatches(rows_[it->second], needle))
        view_.push_back(it->second);
  }
  if (sortColumn_.empty()) return;  // the playlist's own order
  // sortedSongOrder sorts a vector of rows; sort the shown subset through it.
  std::vector<rancha::SongRow> subset;
  subset.reserve(view_.size());
  for (std::size_t i : view_) subset.push_back(rows_[i]);
  const auto order = rancha::sortedSongOrder(subset, sortColumn_, sortDesc_);
  std::vector<std::size_t> sorted;
  sorted.reserve(order.size());
  for (std::size_t k : order) sorted.push_back(view_[k]);
  view_ = std::move(sorted);
}

// ---- the list --------------------------------------------------------------------------------------------------

int SongListModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(view_.size());
}

QVariant SongListModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(view_.size())) return {};
  const rancha::SongRow& row = rows_[view_[static_cast<std::size_t>(index.row())]];
  switch (role) {
    case ItemIdRole: return q(row.itemId);
    case PathRole: return q(row.path);
    case Qt::DisplayRole:
    case TitleRole: return q(rancha::songTitle(row));
    case ArtistRole: return q(row.info.artist);
    case AlbumRole: return q(row.info.album);
    case DurationRole: return row.info.duration;
    case CellsRole: {
      QStringList cells;
      for (const auto& c : columns_) cells << q(rancha::songColumnText(row, c));
      return cells;
    }
    case HasLyricsRole: return row.hasLyrics;
    case SyncedLyricsRole: return row.syncedLyrics;
    case RatingRole: return row.stats.rating;
    case PlayCountRole: return row.stats.playCount;
    case MissingRole: return row.missing;
    case HasCoverRole: return row.info.hasPicture;
    default: return {};
  }
}

QHash<int, QByteArray> SongListModel::roleNames() const {
  return {{ItemIdRole, "itemId"},         {PathRole, "path"},           {TitleRole, "title"},
          {ArtistRole, "artist"},         {AlbumRole, "album"},         {DurationRole, "duration"},
          {CellsRole, "cells"},           {HasLyricsRole, "hasLyrics"}, {SyncedLyricsRole, "syncedLyrics"},
          {RatingRole, "rating"},         {PlayCountRole, "playCount"}, {MissingRole, "missing"},
          {HasCoverRole, "hasCover"}};
}

void SongListModel::setQuery(const QString& value) {
  if (value == query_) return;
  beginResetModel();
  query_ = value;
  rebuildView();
  endResetModel();
  emit viewChanged();
}

// ---- columns and sort ------------------------------------------------------------------------------------------

QStringList SongListModel::columns() const {
  QStringList out;
  for (const auto& c : columns_) out << q(c);
  return out;
}

QVariantList SongListModel::allColumns() const {
  QVariantList out;
  for (const auto& n : kNames) out << QVariantMap{{"id", QString::fromLatin1(n.id)}, {"name", QString::fromLatin1(n.name)}};
  return out;
}

QString SongListModel::columnName(const QString& column) const {
  for (const auto& n : kNames)
    if (column == QLatin1String(n.id)) return QString::fromLatin1(n.name);
  return column;
}

int SongListModel::widthOf(const std::string& column) const {
  if (auto it = widths_.find(column); it != widths_.end()) return it->second;
  return defaultWidth(column);
}

QVariantMap SongListModel::columnWidths() const {
  QVariantMap out;
  for (const auto& c : columns_) out.insert(q(c), widthOf(c));
  return out;
}

bool SongListModel::columnShown(const QString& column) const {
  return std::find(columns_.begin(), columns_.end(), column.toStdString()) != columns_.end();
}

void SongListModel::toggleColumn(const QString& column) {
  const std::string c = column.toStdString();
  if (!knownColumn(c)) return;
  if (auto it = std::find(columns_.begin(), columns_.end(), c); it != columns_.end()) {
    if (c == "title" || columns_.size() <= 1) return;  // the title always stays
    columns_.erase(it);
  } else {
    // Put it back at its place in the fixed order, among the shown ones.
    std::vector<std::string> next;
    for (const char* id : rancha::kMusicColumns)
      if (c == id || std::find(columns_.begin(), columns_.end(), id) != columns_.end()) next.emplace_back(id);
    // Keep the user's own order for the others: insert only the new one.
    const auto pos = std::find(next.begin(), next.end(), c) - next.begin();
    columns_.insert(columns_.begin() + std::min<std::ptrdiff_t>(pos, static_cast<std::ptrdiff_t>(columns_.size())), c);
  }
  saveColumns();
  if (!view_.empty()) emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1), {CellsRole});
  emit columnsChanged();
}

void SongListModel::moveColumn(const QString& column, int toIndex) {
  const auto it = std::find(columns_.begin(), columns_.end(), column.toStdString());
  if (it == columns_.end()) return;
  const std::string c = *it;
  columns_.erase(it);
  toIndex = std::clamp(toIndex, 0, static_cast<int>(columns_.size()));
  columns_.insert(columns_.begin() + toIndex, c);
  saveColumns();
  if (!view_.empty()) emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1), {CellsRole});
  emit columnsChanged();
}

void SongListModel::setColumnWidth(const QString& column, int width) {
  const std::string c = column.toStdString();
  if (!knownColumn(c) || !rancha::isResizableColumn(c)) return;
  width = std::clamp(width, rancha::kMusicColumnWidthRange.min, rancha::kMusicColumnWidthRange.max);
  if (widthOf(c) == width) return;
  widths_[c] = width;
  saveColumns();
  emit columnsChanged();
}

bool SongListModel::columnWidthSaved(const QString& column) const {
  return widths_.count(column.toStdString()) > 0;
}

void SongListModel::clearColumnWidths() {
  if (widths_.empty()) return;
  widths_.clear();
  saveColumns();
  emit columnsChanged();
}

void SongListModel::sortBy(const QString& column) {
  const std::string c = column.toStdString();
  if (!c.empty() && (c == "cover" || !knownColumn(c))) return;
  if (c == sortColumn_) {
    if (c.empty()) return;
    sortDesc_ = !sortDesc_;
  } else {
    sortColumn_ = c;
    sortDesc_ = false;
  }
  beginResetModel();
  rebuildView();
  endResetModel();
  // The playlist's own order ("") is not a setting: the library always has a column order.
  if (!sortColumn_.empty())
    if (auto* store = sharedSettingsStoreOrNull()) {
      try {
        store->update(nlohmann::json{{"musicSort", {{"column", sortColumn_}, {"desc", sortDesc_}}}});
      } catch (const std::exception&) {
      }
    }
  emit sortChanged();
}

void SongListModel::saveColumns() {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  nlohmann::json widths = nlohmann::json::object();
  for (const auto& [k, v] : widths_) widths[k] = v;
  try {
    store->update(nlohmann::json{{"musicColumns", columns_}, {"musicColumnWidths", widths}});
  } catch (const std::exception&) {
  }
}

void SongListModel::showPlaylist(const QString& id, const QStringList& itemIds) {
  beginResetModel();
  playlistId_ = id;
  playlistItems_.clear();
  for (const auto& s : itemIds) playlistItems_.push_back(s.toStdString());
  // The sort the user picked in a header is kept for playlists too, and across launches: it is saved in
  // settings (sortBy), so opening a playlist again shows the same order.
  if (sortColumn_.empty()) {
    if (auto* store = sharedSettingsStoreOrNull()) {
      sortColumn_ = store->get().musicSort.column;
      sortDesc_ = store->get().musicSort.desc;
    } else {
      sortColumn_ = "title";
    }
  }
  rebuildView();
  endResetModel();
  emit viewChanged();
  emit sortChanged();
}

// ---- songs for the player --------------------------------------------------------------------------------------

namespace {
QVariantMap songMap(const rancha::SongRow& row) {
  return {{"path", q(row.path)},
          {"itemId", q(row.itemId)},
          {"title", q(rancha::songTitle(row))},
          {"artist", q(row.info.artist)},
          {"album", q(row.info.album)},
          {"duration", row.info.duration},
          {"rating", row.stats.rating},
          {"hasLyrics", row.hasLyrics},
          {"hasCover", row.info.hasPicture},
          {"missing", row.missing}};
}
}  // namespace

QVariantMap SongListModel::songAt(int row) const {
  if (row < 0 || row >= static_cast<int>(view_.size())) return {};
  return songMap(rows_[view_[static_cast<std::size_t>(row)]]);
}

QVariantMap SongListModel::songById(const QString& itemId) const {
  const auto it = rowById_.find(itemId.toStdString());
  if (it != rowById_.end()) return songMap(rows_[it->second]);
  return {};
}

QVariantList SongListModel::songsAt(const QVariantList& rows) const {
  QVariantList out;
  for (const QVariant& v : rows) {
    const QVariantMap m = songAt(v.toInt());
    if (!m.isEmpty() && !m.value("missing").toBool()) out << m;
  }
  return out;
}

QVariantList SongListModel::allShown() const {
  QVariantList out;
  for (std::size_t i : view_)
    if (!rows_[i].missing) out << songMap(rows_[i]);
  return out;
}

QVariantList SongListModel::allSongs() const {
  QVariantList out;
  const auto order = rancha::sortedSongOrder(rows_, "title", false);
  out.reserve(static_cast<int>(order.size()));
  for (std::size_t i : order) out << songMap(rows_[i]);
  return out;
}

QVariantList SongListModel::searchOrdered(const std::vector<std::size_t>& order, const QString& text) const {
  QVariantList out;
  const std::string needle = text.trimmed().toStdString();
  if (needle.empty()) return out;
  // The lower-cased text of every song is built once and kept until the library changes: each keystroke then only
  // compares strings.
  if (searchTextDirty_ || searchText_.size() != rows_.size()) {
    searchText_.clear();
    searchText_.reserve(rows_.size());
    for (const rancha::SongRow& row : rows_) searchText_.push_back(rancha::songSearchText(row));
    searchTextDirty_ = false;
  }
  struct Hit {
    std::size_t row;
    int score;
    std::size_t order;
  };
  std::vector<Hit> hits;
  for (std::size_t at = 0; at < order.size(); ++at) {
    const std::size_t i = order[at];
    const rancha::SongRow& row = rows_[i];
    if (row.missing || !rancha::searchTextMatches(searchText_[i], needle)) continue;
    const int score = rancha::songSearchScore(row, needle);
    if (score <= 0) continue;
    hits.push_back({i, score, at});
  }
  // Best match first (title before artist before album); equal scores keep the order the list is shown in, so
  // typing the same query always returns the same list.
  std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
    return a.score != b.score ? a.score > b.score : a.order < b.order;
  });
  out.reserve(static_cast<int>(hits.size()));
  for (const Hit& hit : hits) out << songMap(rows_[hit.row]);
  return out;
}

QVariantList SongListModel::searchSongs(const QString& text) const { return searchOrdered(view_, text); }

QVariantList SongListModel::searchAllSongs(const QString& text) const {
  return searchOrdered(rancha::sortedSongOrder(rows_, "title", false), text);
}

int SongListModel::rowOfItem(const QString& itemId) const {
  const std::string id = itemId.toStdString();
  for (std::size_t r = 0; r < view_.size(); ++r)
    if (rows_[view_[r]].itemId == id) return static_cast<int>(r);
  return -1;
}

// ---- changes ---------------------------------------------------------------------------------------------------

void SongListModel::emitRowChanged(const std::string& itemId) {
  for (std::size_t r = 0; r < view_.size(); ++r)
    if (rows_[view_[r]].itemId == itemId) emit dataChanged(index(static_cast<int>(r)), index(static_cast<int>(r)));
}

void SongListModel::setRating(const QString& itemId, int stars) {
  if (!stats_) return;
  const std::string id = itemId.toStdString();
  stats_->setRating(id, stars);
  stats_->save();
  for (auto& r : rows_)
    if (r.itemId == id) r.stats = stats_->get(id);
  emitRowChanged(id);
}

void SongListModel::recordPlay(const QString& itemId) {
  if (!stats_ || itemId.isEmpty()) return;
  const std::string id = itemId.toStdString();
  stats_->recordPlay(id, rancha::db::nowMs());
  stats_->save();
  for (auto& r : rows_)
    if (r.itemId == id) r.stats = stats_->get(id);
  emitRowChanged(id);
}

void SongListModel::refreshSong(const QString& itemId) {
  const std::string id = itemId.toStdString();
  const auto it = std::find_if(rows_.begin(), rows_.end(),
                               [&id](const rancha::SongRow& r) { return r.itemId == id; });
  if (it == rows_.end()) return;
  const std::size_t rowIndex = static_cast<std::size_t>(it - rows_.begin());
  rancha::SongRow& r = *it;
  const rancha::SongRow before = r;
  if (infoCache_) {
    infoCache_->forget(id);
    std::error_code ec;
    r.missing = !std::filesystem::exists(rancha::pathFromUtf8(r.path), ec);
    r.info = {};
    if (!r.missing)
      if (auto info = infoCache_->lookup(id, r.path)) r.info = *info;
    infoCache_->save();
  }
  refreshLyricFlags(r);

  // Nothing the list shows changed: do not touch the model at all (a lyric search that found the same
  // thing, or nothing, must leave the list, its selection and its scroll position alone).
  const bool changed = r.missing != before.missing || !(r.info == before.info) ||
                       r.hasLyrics != before.hasLyrics || r.syncedLyrics != before.syncedLyrics ||
                       r.wordSynced != before.wordSynced;
  if (!changed) return;

  const std::vector<std::size_t> oldView = view_;
  rebuildView();
  if (view_ == oldView) {
    // Same place in the list: only this song's row is repainted, the rest of the view (and its scroll
    // position) stays untouched.
    for (std::size_t pos = 0; pos < view_.size(); ++pos)
      if (view_[pos] == rowIndex)
        emit dataChanged(index(static_cast<int>(pos)), index(static_cast<int>(pos)));
    return;
  }

  // The song moved or stopped/started matching the search. Prefer moving just this row over resetting the
  // whole model, so the song list does not jump back to the top.
  std::vector<int> oldPositions;
  std::vector<int> newPositions;
  for (std::size_t pos = 0; pos < oldView.size(); ++pos)
    if (oldView[pos] == rowIndex) oldPositions.push_back(static_cast<int>(pos));
  for (std::size_t pos = 0; pos < view_.size(); ++pos)
    if (view_[pos] == rowIndex) newPositions.push_back(static_cast<int>(pos));
  view_ = oldView;

  if (oldPositions.size() == 1 && newPositions.size() == 1) {
    const int from = oldPositions.front();
    const int to = newPositions.front();
    if (from != to) {
      const int destination = to > from ? to + 1 : to;
      beginMoveRows(QModelIndex(), from, from, QModelIndex(), destination);
      const std::size_t moved = view_[static_cast<std::size_t>(from)];
      view_.erase(view_.begin() + from);
      view_.insert(view_.begin() + to, moved);
      endMoveRows();
    }
  } else {
    // A playlist may hold the same song more than once: take out its old places from the bottom up,
    // then put it back at its new places from the top down.
    for (auto p = oldPositions.rbegin(); p != oldPositions.rend(); ++p) {
      const int pos = *p;
      beginRemoveRows(QModelIndex(), pos, pos);
      view_.erase(view_.begin() + pos);
      endRemoveRows();
    }
    for (const int pos : newPositions) {
      beginInsertRows(QModelIndex(), pos, pos);
      view_.insert(view_.begin() + pos, rowIndex);
      endInsertRows();
    }
  }
  for (const int pos : newPositions)
    emit dataChanged(index(pos), index(pos));
  emit viewChanged();
}

int SongListModel::rescanTags(const QStringList& itemIds) {
  std::unordered_set<std::string> wanted;
  for (const auto& id : itemIds) wanted.insert(id.toStdString());
  int read = 0;
  for (auto& r : rows_) {
    if (!wanted.empty() && wanted.count(r.itemId) == 0) continue;
    std::error_code ec;
    r.missing = !std::filesystem::exists(rancha::pathFromUtf8(r.path), ec);
    if (infoCache_) {
      infoCache_->forget(r.itemId);
      r.info = {};
      if (!r.missing)
        if (auto info = infoCache_->lookup(r.itemId, r.path)) r.info = *info;
    }
    refreshLyricFlags(r);
    ++read;
  }
  if (infoCache_) infoCache_->save();
  beginResetModel();
  rebuildView();
  endResetModel();
  emit viewChanged();
  return read;
}

QStringList SongListModel::songFolders(const QStringList& itemIds) const {
  std::unordered_set<std::string> wanted;
  for (const auto& id : itemIds) wanted.insert(id.toStdString());
  QStringList folders;
  std::unordered_set<std::string> seen;
  for (const auto& r : rows_) {
    if (!wanted.empty() && wanted.count(r.itemId) == 0) continue;
    const std::filesystem::path parent = rancha::pathFromUtf8(r.path).parent_path();
    std::error_code ec;
    if (parent.empty() || !std::filesystem::is_directory(parent, ec)) continue;
    const QString folder = QString::fromStdU16String(parent.u16string());
    if (seen.insert(folder.toStdString()).second) folders << folder;
  }
  return folders;
}

int SongListModel::refreshChanged() {
  if (!infoCache_) return 0;
  int changed = 0;
  for (auto& r : rows_) {
    std::error_code ec;
    const bool missing = !std::filesystem::exists(rancha::pathFromUtf8(r.path), ec);
    rancha::SongInfo info;
    if (!missing)
      if (auto found = infoCache_->lookup(r.itemId, r.path)) info = *found;  // reads only a changed file
    const bool same = missing == r.missing && info.title == r.info.title && info.artist == r.info.artist &&
                      info.album == r.info.album && info.duration == r.info.duration &&
                      info.hasLyrics == r.info.hasLyrics && info.syncedLyrics == r.info.syncedLyrics &&
                      info.wordSynced == r.info.wordSynced && info.hasPicture == r.info.hasPicture;
    if (same) continue;
    r.missing = missing;
    r.info = missing ? rancha::SongInfo{} : info;
    refreshLyricFlags(r);
    ++changed;
  }
  if (changed > 0) {
    infoCache_->save();
    beginResetModel();
    rebuildView();
    endResetModel();
    emit viewChanged();
  } else if (!view_.empty()) {
    // Lyrics saved next to the songs (the lyric cache) can change too: repaint the marks.
    for (auto& r : rows_) refreshLyricFlags(r);
    emit dataChanged(index(0, 0), index(rowCount() - 1, 0));
  }
  return changed;
}

QStringList SongListModel::songsUnder(const QStringList& paths) const {
  std::vector<std::string> roots;
  for (const auto& p : paths) {
    std::string r = p.toStdString();
    while (r.size() > 1 && (r.back() == '/' || r.back() == '\\')) r.pop_back();
    if (!r.empty()) roots.push_back(std::move(r));
  }
  QStringList ids;
  for (const auto& row : rows_) {
    for (const auto& r : roots) {
      const bool same = row.path == r;
      const bool inside = row.path.size() > r.size() && row.path.compare(0, r.size(), r) == 0 &&
                          (row.path[r.size()] == '/' || row.path[r.size()] == '\\');
      if (same || inside) {
        ids << QString::fromStdString(row.itemId);
        break;
      }
    }
  }
  return ids;
}

// ---- Watching the playlists' folders (Settings > Music > watch folders) ----
void SongListModel::watchFolders(const QStringList& roots) {
  if (!watcher_) {
    watcher_ = new QFileSystemWatcher(this);
    watchTimer_ = new QTimer(this);
    watchTimer_->setSingleShot(true);
    watchTimer_->setInterval(1500);  // a copy of many files settles first
    connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString& dir) {
      if (!dirtyDirs_.contains(dir)) dirtyDirs_ << dir;
      watchTimer_->start();
    });
    connect(watchTimer_, &QTimer::timeout, this, [this] { scanWatched(); });
  }
  const QStringList old = watcher_->directories();
  if (!old.isEmpty()) watcher_->removePaths(old);
  watchRoots_ = roots;
  watchRootOf_.clear();
  constexpr int kMaxDirs = 4000;
  QStringList dirs;
  for (const QString& root : roots) {
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(root));
    if (clean.isEmpty() || !QDir(clean).exists()) continue;
    auto add = [&](const QString& d) {
      if (dirs.size() < kMaxDirs && !watchRootOf_.contains(d)) {
        watchRootOf_.insert(d, root);
        dirs << d;
      }
    };
    add(clean);
    QDirIterator it(clean, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && dirs.size() < kMaxDirs) add(QDir::cleanPath(it.next()));
  }
  if (!dirs.isEmpty()) watcher_->addPaths(dirs);
}

void SongListModel::scanWatched() {
  const QStringList dirty = dirtyDirs_;
  dirtyDirs_.clear();
  auto clean = [](const std::string& p) {
    return QDir::cleanPath(QDir::fromNativeSeparators(QString::fromStdString(p))).toStdString();
  };
  std::unordered_set<std::string> known;
  QStringList gone;  // songs gone from a changed folder: marked missing, as Rescan folder does
  for (const auto& row : rows_) {
    const std::string p = clean(row.path);
    known.insert(p);
    for (const QString& dir : dirty) {
      if (rancha::isUnderFolder(p, dir.toStdString())) {
        if (!QFileInfo::exists(QString::fromStdString(p))) gone << QString::fromStdString(row.itemId);
        break;
      }
    }
  }
  constexpr std::size_t kMaxNew = 2000;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  QStringList roots;
  QVariantList files;
  bool again = false;
  for (const QString& dir : dirty) {
    const QString root = watchRootOf_.value(dir);
    if (root.isEmpty() || !QDir(dir).exists()) continue;
    const std::size_t have = static_cast<std::size_t>(files.size());
    const std::size_t room = have >= kMaxNew ? 0 : kMaxNew - have;  // no std::min: windows.h max/min macros
    if (room == 0) break;
    std::vector<rancha::WatchCandidate> cands;
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext() && cands.size() < 20000) {
      it.next();
      const QFileInfo fi = it.fileInfo();
      cands.push_back({QDir::cleanPath(fi.filePath()).toStdString(),
                       now - fi.lastModified().toMSecsSinceEpoch()});
    }
    const rancha::WatchPick pick = rancha::pickNewSongs(cands, known, 3000, room);
    if (pick.waiting) {  // still being copied: look again soon
      again = true;
      if (!dirtyDirs_.contains(dir)) dirtyDirs_ << dir;
    }
    for (const auto& f : pick.ready) {
      known.insert(f);
      files << QUrl::fromLocalFile(QString::fromStdString(f));
    }
    if (!pick.ready.empty() && !roots.contains(root)) roots << root;
  }
  if (!gone.isEmpty()) {
    rescanTags(gone);
    emit songsMissing();  // the library drops the gone songs (and the playlists forget them)
  }
  watchFolders(watchRoots_);  // new folders inside are watched too
  if (again) watchTimer_->start();
  if (!files.isEmpty()) emit newSongsFound(roots, files);
}
