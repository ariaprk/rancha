#include "PlaylistModel.h"

#include <QDateTime>
#include <QDir>
#include <QRandomGenerator>

#include <algorithm>

#include "rancha/data_paths.h"

namespace {

std::vector<std::string> toStd(const QStringList& ids) {
  std::vector<std::string> out;
  out.reserve(ids.size());
  for (const QString& id : ids) {
    const QString t = id.trimmed();
    if (!t.isEmpty()) out.push_back(t.toStdString());
  }
  return out;
}

}  // namespace

PlaylistModel::PlaylistModel(QObject* parent) : QAbstractListModel(parent) {
  file_ = rancha::dataPaths().playlists();
  lists_ = rancha::loadPlaylists(file_);
}

int PlaylistModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(lists_.size());
}

QVariant PlaylistModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= count()) return {};
  const rancha::Playlist& p = lists_[static_cast<size_t>(index.row())];
  switch (role) {
    case IdRole: return QString::fromStdString(p.id);
    case Qt::DisplayRole:
    case NameRole: return QString::fromStdString(p.name);
    case SongCountRole: return static_cast<int>(p.items.size());
    default: return {};
  }
}

QHash<int, QByteArray> PlaylistModel::roleNames() const {
  return {{IdRole, "playlistId"}, {NameRole, "name"}, {SongCountRole, "songCount"}};
}

QString PlaylistModel::currentName() const {
  const int i = indexOf(currentId_);
  return i < 0 ? QString() : QString::fromStdString(lists_[static_cast<size_t>(i)].name);
}

int PlaylistModel::indexOf(const QString& id) const {
  if (id.isEmpty()) return -1;
  return rancha::findPlaylist(lists_, id.toStdString());
}

void PlaylistModel::save() {
  const QString was = error_;
  error_ = rancha::savePlaylists(file_, lists_) ? QString() : tr("Could not save the playlists");
  if (error_ != was) emit errorChanged();
}

void PlaylistModel::showCurrent() { emit currentChanged(); }

void PlaylistModel::bumpRevision() {
  ++revision_;
  emit revisionChanged();
}

void PlaylistModel::select(const QString& id) {
  const QString next = indexOf(id) < 0 ? QString() : id;
  if (next == currentId_) return;
  currentId_ = next;
  showCurrent();
}

QString PlaylistModel::create(const QString& name, const QStringList& itemIds) {
  const std::uint64_t seed =
      (static_cast<std::uint64_t>(QDateTime::currentMSecsSinceEpoch()) << 8) ^ QRandomGenerator::global()->generate();
  rancha::Playlist p;
  p.id = rancha::newPlaylistId(lists_, seed);
  p.name = rancha::uniquePlaylistName(lists_, name.trimmed().isEmpty() ? std::string("Playlist") : name.toStdString());
  rancha::insertSongs(p, toStd(itemIds), -1);  // one entry per song
  const int row = count();
  beginInsertRows({}, row, row);
  lists_.push_back(std::move(p));
  endInsertRows();
  emit countChanged();
  bumpRevision();
  save();
  return QString::fromStdString(lists_.back().id);
}

void PlaylistModel::rename(const QString& id, const QString& name) {
  const int i = indexOf(id);
  if (i < 0) return;
  const std::string wanted = name.trimmed().toStdString();
  if (wanted.empty() || wanted == lists_[static_cast<size_t>(i)].name) return;
  // Unique among the others (renaming to its own name in other letter case is fine).
  std::vector<rancha::Playlist> others = lists_;
  others.erase(others.begin() + i);
  lists_[static_cast<size_t>(i)].name = rancha::uniquePlaylistName(others, wanted);
  emit dataChanged(index(i), index(i), {NameRole, Qt::DisplayRole});
  if (id == currentId_) showCurrent();
  save();
}

void PlaylistModel::remove(const QString& id) {
  const int i = indexOf(id);
  if (i < 0) return;
  beginRemoveRows({}, i, i);
  lists_.erase(lists_.begin() + i);
  endRemoveRows();
  emit countChanged();
  if (id == currentId_) {
    currentId_.clear();
    showCurrent();
  }
  bumpRevision();
  save();
}

void PlaylistModel::moveTab(int from, int to) {
  const int n = count();
  if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
  // beginMoveRows wants the row the item lands before.
  if (!beginMoveRows({}, from, from, {}, to > from ? to + 1 : to)) return;
  rancha::Playlist p = std::move(lists_[static_cast<size_t>(from)]);
  lists_.erase(lists_.begin() + from);
  lists_.insert(lists_.begin() + to, std::move(p));
  endMoveRows();
  save();
}

void PlaylistModel::addSongs(const QString& id, const QStringList& itemIds, int at) {
  const int i = indexOf(id);
  if (i < 0) return;
  const auto ids = toStd(itemIds);
  if (ids.empty()) return;
  const std::vector<std::string> before = lists_[static_cast<size_t>(i)].items;
  rancha::insertSongs(lists_[static_cast<size_t>(i)], ids, at);
  if (lists_[static_cast<size_t>(i)].items == before) return;  // all of them were already there
  emit dataChanged(index(i), index(i), {SongCountRole});
  if (id == currentId_) showCurrent();
  bumpRevision();
  save();
}

QStringList PlaylistModel::foldersOf(const QString& id) const {
  QStringList out;
  const int i = indexOf(id);
  if (i < 0) return out;
  for (const std::string& folder : lists_[static_cast<size_t>(i)].folders) out << QString::fromStdString(folder);
  return out;
}

void PlaylistModel::addFolders(const QString& id, const QStringList& folders) {
  const int i = indexOf(id);
  if (i < 0) return;
  auto& have = lists_[static_cast<size_t>(i)].folders;
  bool changed = false;
  for (const QString& raw : folders) {
    QString clean = QDir::cleanPath(QDir::fromNativeSeparators(raw.trimmed()));
    if (clean.isEmpty() || clean == QLatin1String(".")) continue;
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/'))) clean.chop(1);
    const std::string folder = clean.toStdString();
    if (std::find(have.begin(), have.end(), folder) != have.end()) continue;
    have.push_back(folder);
    changed = true;
  }
  if (!changed) return;
  emit dataChanged(index(i), index(i), {SongCountRole});  // also tells the folder watcher to refresh
  bumpRevision();
  save();
}

void PlaylistModel::forgetSongs(const QStringList& itemIds) {
  const auto ids = toStd(itemIds);
  if (ids.empty()) return;
  bool changed = false;
  for (std::size_t i = 0; i < lists_.size(); ++i) {
    if (rancha::forgetSongs(lists_[i], ids) == 0) continue;
    changed = true;
    emit dataChanged(index(static_cast<int>(i)), index(static_cast<int>(i)), {SongCountRole});
  }
  if (!changed) return;
  if (indexOf(currentId_) >= 0) showCurrent();
  bumpRevision();
  save();
}

bool PlaylistModel::containsSong(const QString& id, const QString& itemId) const {
  const int i = indexOf(id);
  if (i < 0 || itemId.isEmpty()) return false;
  const auto& items = lists_[static_cast<size_t>(i)].items;
  return std::find(items.begin(), items.end(), itemId.toStdString()) != items.end();
}

bool PlaylistModel::hasAll(const QString& id, const QStringList& itemIds) const {
  const int i = indexOf(id);
  if (i < 0) return false;
  const auto ids = toStd(itemIds);
  if (ids.empty()) return false;
  const auto& items = lists_[static_cast<size_t>(i)].items;
  return std::all_of(ids.begin(), ids.end(), [&](const std::string& song) {
    return std::find(items.begin(), items.end(), song) != items.end();
  });
}

void PlaylistModel::toggleSongs(const QString& id, const QStringList& itemIds) {
  const int i = indexOf(id);
  if (i < 0) return;
  if (hasAll(id, itemIds))
    removeSongs(id, itemIds);
  else
    addSongs(id, itemIds);
}

void PlaylistModel::removeSongsAt(const QString& id, const QVariantList& indexes) {
  const int i = indexOf(id);
  if (i < 0 || indexes.isEmpty()) return;
  std::vector<int> rows;
  for (const QVariant& v : indexes) rows.push_back(v.toInt());
  const auto before = lists_[static_cast<size_t>(i)].items;
  rancha::removeSongsAt(lists_[static_cast<size_t>(i)], rows);
  if (lists_[static_cast<size_t>(i)].items == before) return;
  emit dataChanged(index(i), index(i), {SongCountRole});
  if (id == currentId_) showCurrent();
  bumpRevision();
  save();
}

void PlaylistModel::removeSongs(const QString& id, const QStringList& itemIds) {
  const int i = indexOf(id);
  if (i < 0) return;
  if (rancha::forgetSongs(lists_[static_cast<size_t>(i)], toStd(itemIds)) == 0) return;
  emit dataChanged(index(i), index(i), {SongCountRole});
  if (id == currentId_) showCurrent();
  bumpRevision();
  save();
}

void PlaylistModel::moveSong(const QString& id, int from, int to) {
  const int i = indexOf(id);
  if (i < 0) return;
  const auto before = lists_[static_cast<size_t>(i)].items;
  rancha::moveSong(lists_[static_cast<size_t>(i)], from, to);
  if (before == lists_[static_cast<size_t>(i)].items) return;
  if (id == currentId_) showCurrent();
  bumpRevision();
  save();
}

QStringList PlaylistModel::songsOf(const QString& id) const {
  QStringList out;
  const int i = indexOf(id);
  if (i < 0) return out;
  for (const std::string& s : lists_[static_cast<size_t>(i)].items) out << QString::fromStdString(s);
  return out;
}

QVariantList PlaylistModel::all() const {
  QVariantList out;
  for (const rancha::Playlist& p : lists_) {
    QStringList folders;
    for (const std::string& folder : p.folders) folders << QString::fromStdString(folder);
    out << QVariantMap{{"id", QString::fromStdString(p.id)},
                       {"name", QString::fromStdString(p.name)},
                       {"count", static_cast<int>(p.items.size())},
                       {"folders", folders}};
  }
  return out;
}
