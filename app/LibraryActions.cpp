// LibraryModel, part two: the changes (adding, editing, covers, move, delete, multi-select, bulk changes).
// Port of the Electron app's App.tsx handlers (handleAdd, handleSaved, confirmMove, confirmDelete, reorder, setDone)
// and of ipc.ts importPaths. The rules themselves live in the core (ItemRepository, selection.h, crop_math.h).
#include <QTimer>
#include <QBuffer>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QFileSystemWatcher>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>

#include "LibraryModel.h"
#include "RanchaCores.h"
#include "AutoCoverProvider.h"
#include "BiosFolders.h"
#include "GameRunner.h"
#include "GamingAccess.h"
#include "rancha/graphics_tools.h"
#include "rancha/game_imports.h"
#include "MusicPlayer.h"
#include "SettingsAccess.h"
#include "VideoPlayer.h"
#include "SongListModel.h"
#include "ThemeBridge.h"
#include "rancha/folder_watch.h"
#include "rancha/file_identity.h"
#include "rancha/library_files.h"
#include "rancha/game_options.h"
#include "rancha/big_picture.h"
#include "rancha/cover.h"
#include "rancha/crop_math.h"
#include "rancha/home.h"
#include "rancha/data_paths.h"
#include "rancha/emulators.h"
#include "rancha/file_kinds.h"
#include "rancha/gaming_settings.h"
#include "rancha/launch.h"
#include "rancha/music_list.h"
#include "rancha/playlists.h"
#include "rancha/settings.h"
#include "rancha/wine.h"
#include "rancha/winetricks.h"

#include <QFile>
#include <QStandardPaths>
#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace {

// Paths compared for the "imported folder" checks: cleaned, forward slashes and lower case on Windows.
QString pathForCompare(const QString& path) {
  QString out = QDir::cleanPath(QDir::fromNativeSeparators(path));
  while (out.size() > 1 && out.endsWith(QLatin1Char('/'))) out.chop(1);
  if (rancha::kWindowsPaths) out = out.toLower();
  return out;
}

bool samePathForCompare(const QString& a, const QString& b) {
  const QString pa = pathForCompare(a);
  return !pa.isEmpty() && pa == pathForCompare(b);
}

bool pathUnderForCompare(const QString& path, const QString& folder) {
  const QString p = pathForCompare(path);
  const QString f = pathForCompare(folder);
  if (p.isEmpty() || f.isEmpty()) return false;
  if (f == QLatin1String("/")) return p.size() > 1 && p.startsWith(QLatin1Char('/'));
  return p.size() > f.size() && p.startsWith(f) && p.at(f.size()) == QLatin1Char('/');
}

std::vector<std::string> toStd(const QStringList& list) {
  std::vector<std::string> out;
  out.reserve(static_cast<std::size_t>(list.size()));
  for (const auto& s : list) out.push_back(s.toStdString());
  return out;
}

QStringList toQt(const std::vector<std::string>& list) {
  QStringList out;
  for (const auto& s : list) out << QString::fromStdString(s);
  return out;
}

QString plural(int n, const char* one, const char* many) {
  return QStringLiteral("%1 %2").arg(n).arg(QLatin1String(n == 1 ? one : many));
}

QVariant optionalText(const std::optional<std::string>& value) {
  return value ? QVariant(QString::fromStdString(*value)) : QVariant(QString());
}

// "" from the editor means "none".
rancha::Nullable nullableOf(const QVariantMap& data, const QString& key) {
  const QString text = data.value(key).toString().trimmed();
  if (text.isEmpty()) return std::nullopt;
  return text.toStdString();
}

std::vector<std::string> tagListFrom(const QVariant& value) {
  std::vector<std::string> out;
  std::vector<std::string> seen;  // lower case
  for (const auto& v : value.toList()) {
    const std::string tag = v.toString().trimmed().toStdString();
    if (tag.empty()) continue;
    const std::string lower = rancha::lowerAscii(tag);
    if (std::find(seen.begin(), seen.end(), lower) != seen.end()) continue;
    seen.push_back(lower);
    out.push_back(tag);
  }
  return out;
}

rancha::crop::Size frameOf(const QString& shape) {
  return shape == QLatin1String("wallpaper") ? rancha::crop::kWallpaperFrame : rancha::crop::kCoverFrame;
}

rancha::crop::View viewOf(const QVariantMap& map) {
  return {map.value(QStringLiteral("scale"), 1.0).toDouble(), map.value(QStringLiteral("offsetX")).toDouble(),
          map.value(QStringLiteral("offsetY")).toDouble()};
}

QVariantMap failure(const QString& error) {
  return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), error}};
}

QImage readPicture(const QString& path, QString* error) {
  QImageReader reader(path);
  reader.setAutoTransform(true);  // photos keep the way up they were taken
  QImage image = reader.read();
  if (image.isNull() && error) *error = QStringLiteral("This picture could not be opened (%1).").arg(reader.errorString());
  return image;
}

QString songCoverUrl(const QString& path) {
  if (path.isEmpty()) return {};
  return QStringLiteral("image://rancha-songcover/") + QString::fromLatin1(QUrl::toPercentEncoding(path));
}

// Plays a song in the app's own player (Big Picture, the library grid, the context menu), with every song
// of the library as the list around it so Previous / Next / Shuffle keep working.
bool playAudioItem(const rancha::Item& item) {
  MusicPlayer* player = MusicPlayer::instance();
  SongListModel* songs = SongListModel::instance();
  if (!player || !songs) return false;
  const QString wanted = QString::fromStdString(item.id);
  QVariantList playable;
  int start = -1;
  for (const QVariant& value : songs->allSongs()) {
    const QVariantMap song = value.toMap();
    if (song.value(QStringLiteral("missing")).toBool()) continue;
    if (song.value(QStringLiteral("itemId")).toString() == wanted) start = static_cast<int>(playable.size());
    playable.append(song);
  }
  if (start < 0) return false;
  player->playList(playable, start);
  return true;
}

QStringList cleanFolderList(const QStringList& paths) {
  QStringList out;
  for (const QString& raw : paths) {
    QString clean = QDir::cleanPath(QDir::fromNativeSeparators(raw.trimmed()));
    if (clean.isEmpty() || clean == QLatin1String(".")) continue;
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/'))) clean.chop(1);
    if (!out.contains(clean)) out << clean;
  }
  return out;
}

void collectMusicLeaves(const std::vector<rancha::ScanNode>& nodes, std::vector<rancha::ImportNode>& out) {
  for (const auto& node : nodes) {
    if (node.kind == rancha::ItemKind::Collection) {
      collectMusicLeaves(node.children, out);
      continue;
    }
    if (node.kind != rancha::ItemKind::Audio || !node.target || node.target->empty()) continue;
    rancha::ImportNode leaf;
    leaf.name = node.name;
    leaf.kind = rancha::ItemKind::Audio;
    leaf.target = node.target;
    out.push_back(std::move(leaf));
  }
}

// A missing file inside a scanned playlist folder is really gone. One outside all scanned folders is only
// removed when its parent folder still exists (so songs on an unplugged drive are kept).
bool missingMusicGone(const std::string& path, const QStringList& scanned) {
  for (const QString& folder : scanned)
    if (rancha::isUnderFolder(path, folder.toStdString())) return true;
  const auto parent = rancha::pathFromUtf8(path).parent_path();
  if (parent.empty()) return false;
  std::error_code ec;
  return std::filesystem::is_directory(parent, ec);
}

}  // namespace

LibraryModel::~LibraryModel() {
  musicScanPool_.waitForDone();
  syncPool_.waitForDone();
  fileOpPool_.waitForDone();
  filePreviewPool_.waitForDone();
  for (const auto& path : std::as_const(tempPictures_)) QFile::remove(path);
  // Pictures chosen in an editor that was then cancelled are not used by any item: they are removed here.
  if (repo_ && covers_) {
    try {
      const auto files = repo_->listCoverFiles();
      covers_->sweep({files.begin(), files.end()});
    } catch (const std::exception& error) {
      qWarning("Could not tidy the covers folder: %s", error.what());
    }
  }
}

// ---------------------------------------------------------------- small helpers

const rancha::Item* LibraryModel::find(const std::string& id) const {
  const auto it = byId_.find(id);
  return it == byId_.end() ? nullptr : &items_[it->second];
}

const rancha::Item* LibraryModel::shortcutSource(const rancha::Item& item) const {
  if (!item.shortcutOf) return nullptr;
  const rancha::Item* current = &item;
  std::unordered_set<std::string> seen;
  seen.insert(item.id);
  for (int guard = 0; guard < 16 && current->shortcutOf; ++guard) {
    const auto found = byId_.find(*current->shortcutOf);
    if (found == byId_.end()) return nullptr;
    current = &items_[found->second];
    if (!seen.insert(current->id).second) return nullptr;
  }
  if (current == &item || current->shortcutOf) return nullptr;
  return current;
}

rancha::Item LibraryModel::displayItem(const rancha::Item& item) const {
  if (!item.shortcutOf) return item;
  const rancha::Item* source = shortcutSource(item);
  if (!source) return item;
  rancha::Item shown = *source;
  shown.id = item.id;
  shown.parentId = item.parentId;
  shown.shortcutOf = item.shortcutOf;
  shown.sortOrder = item.sortOrder;
  shown.createdAt = item.createdAt;
  shown.fileState = item.fileState;
  shown.missingSince = item.missingSince;
  return shown;
}

QString LibraryModel::nameOrHome(const std::optional<std::string>& id) const {
  if (!id || id->empty()) return QStringLiteral("Home");
  const rancha::Item* item = find(*id);
  return item ? QString::fromStdString(item->name) : QStringLiteral("Home");
}

QString LibraryModel::notOpen() const {
  return QStringLiteral("The library is not open, so changes cannot be saved (this is the sample library).");
}

QString LibraryModel::folderName() const {
  if (viewType_ != rancha::ViewType::Folder) return QStringLiteral("Home");
  return nameOrHome(currentId_);
}

void LibraryModel::showStatus(const QString& text) { setStatus(text); }

std::vector<std::string> LibraryModel::shownIds() const {
  std::vector<std::string> ids;
  ids.reserve(view_.size());
  for (std::size_t at : view_) ids.push_back(items_[at].id);
  return ids;
}

QString LibraryModel::coverUrl(const QString& file) const {
  if (!covers_ || file.isEmpty()) return {};
  const auto path = covers_->pathOf(file.toStdString());
  if (!path) return {};
  return QUrl::fromLocalFile(QString::fromStdString(rancha::utf8Of(*path))).toString();
}

QStringList LibraryModel::playlistFolderRoots() const {
  QStringList roots;
  try {
    const auto file = rancha::dataPaths().playlists();
    const QString path = QString::fromStdString(rancha::utf8Of(file));
    const QFileInfo info(path);
    static QString cachedPath;
    static QDateTime cachedModified;
    static qint64 cachedSize = -1;
    static QStringList cached;
    const bool current = cachedPath == path && info.exists() && cachedModified.isValid() &&
                         info.lastModified() == cachedModified && info.size() == cachedSize;
    if (!current) {
      cached.clear();
      if (info.exists()) {
        for (const auto& playlist : rancha::loadPlaylists(file)) {
          for (const std::string& folder : playlist.folders) {
            const QString clean = pathForCompare(QString::fromStdString(folder));
            if (!clean.isEmpty() && !cached.contains(clean)) cached << clean;
          }
        }
      }
      cachedPath = path;
      cachedModified = info.exists() ? info.lastModified() : QDateTime();
      cachedSize = info.exists() ? info.size() : -1;
    }
    roots = cached;
  } catch (const std::exception&) {
  }
  return roots;
}

QStringList LibraryModel::importedFolderRoots() const {
  QStringList roots = playlistFolderRoots();
  for (const SyncSource& source : syncSources_) {
    if (source.managed) continue;
    const QString clean = pathForCompare(source.root);
    if (!clean.isEmpty() && !roots.contains(clean)) roots << clean;
  }
  return roots;
}

void LibraryModel::importedFolderState(const rancha::Item& item, bool* inside, bool* root) const {
  *inside = false;
  *root = false;
  const QString id = QString::fromStdString(item.id);
  for (const SyncSource& source : syncSources_) {
    if (!source.managed && !source.collectionId.isEmpty() && source.collectionId == id) {
      *root = true;
      return;
    }
  }
  QString targetPath;
  if (item.target && !item.target->empty()) {
    targetPath = pathForCompare(QString::fromStdString(rancha::splitChapterTarget(*item.target).path));
  }
  const QStringList roots = importedFolderRoots();
  if (!targetPath.isEmpty()) {
    for (const QString& folder : roots)
      if (samePathForCompare(targetPath, folder)) {
        *root = true;
        return;
      }
    for (const QString& folder : roots)
      if (pathUnderForCompare(targetPath, folder)) {
        *inside = true;
        return;
      }
  }
  if (item.kind != rancha::ItemKind::Collection) return;
  // A collection below an imported folder's root collection (or holding files under an imported folder).
  std::optional<std::string> parent = item.parentId;
  for (int guard = 0; parent && guard < 128; ++guard) {
    for (const SyncSource& source : syncSources_) {
      if (!source.managed && !source.collectionId.isEmpty() &&
          source.collectionId == QString::fromStdString(*parent)) {
        *inside = true;
        return;
      }
    }
    const auto up = byId_.find(*parent);
    if (up == byId_.end()) break;
    parent = items_[up->second].parentId;
  }
  if (roots.isEmpty()) return;
  std::vector<std::string> stack{item.id};
  std::unordered_set<std::string> seen;
  while (!stack.empty()) {
    const std::string current = stack.back();
    stack.pop_back();
    if (!seen.insert(current).second) continue;
    for (const rancha::Item& child : items_) {
      if (!child.parentId || *child.parentId != current) continue;
      if (child.target && !child.target->empty()) {
        const QString childPath =
            pathForCompare(QString::fromStdString(rancha::splitChapterTarget(*child.target).path));
        for (const QString& folder : roots)
          if (pathUnderForCompare(childPath, folder)) {
            *inside = true;
            return;
          }
      }
      stack.push_back(child.id);
    }
  }
}

bool LibraryModel::itemIsFileBacked(const rancha::Item& item, bool inside, bool root) const {
  if (item.kind == rancha::ItemKind::Collection) return true;
  if (!item.target || item.target->empty()) return false;
  const QString path = QString::fromStdString(rancha::splitChapterTarget(*item.target).path);
  const QString lower = path.toLower();
  if (lower.startsWith(QStringLiteral("steam://")) || lower.startsWith(QStringLiteral("epic://")) ||
      lower.startsWith(QStringLiteral("http://")) || lower.startsWith(QStringLiteral("https://")))
    return false;
  if (item.kind == rancha::ItemKind::Audio || item.kind == rancha::ItemKind::Video ||
      item.kind == rancha::ItemKind::Readable)
    return true;
  return (inside || root) && !path.isEmpty();
}

bool LibraryModel::detachImportedSourceForItem(const rancha::Item& item) {
  const QString id = QString::fromStdString(item.id);
  QString targetPath;
  if (item.target && !item.target->empty())
    targetPath = pathForCompare(QString::fromStdString(rancha::splitChapterTarget(*item.target).path));
  bool changed = false;
  for (int i = syncSources_.size() - 1; i >= 0; --i) {
    const SyncSource source = syncSources_.at(i);
    if (source.managed) continue;
    const bool byCollection = !source.collectionId.isEmpty() && source.collectionId == id;
    const bool byRoot = !targetPath.isEmpty() && samePathForCompare(source.root, targetPath);
    if (!byCollection && !byRoot) continue;
    try {
      const QString manifestsDir =
          QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root)));
      const QString manifestPath =
          manifestsDir + QLatin1Char('/') +
          QString::fromStdString(rancha::files::manifestKey(source.root.toStdString(), source.content.toStdString())) +
          QStringLiteral(".json");
      QFile::remove(manifestPath);
    } catch (const std::exception&) {
    }
    syncSources_.removeAt(i);
    changed = true;
  }
  if (changed) {
    QString error;
    if (!saveSyncSources(&error)) qWarning("Could not save the watched folders: %s", qPrintable(error));
    refreshFolderWatch();
  }
  return changed;
}

QVariantMap LibraryModel::itemMap(const rancha::Item& raw) const {
  const rancha::Item item = displayItem(raw);
  const bool shortcut = raw.shortcutOf.has_value();
  QVariantMap m;
  m[QStringLiteral("id")] = QString::fromStdString(raw.id);
  m[QStringLiteral("parentId")] = optionalText(raw.parentId);
  m[QStringLiteral("kind")] = QString::fromLatin1(rancha::toString(item.kind));
  m[QStringLiteral("isFolder")] = item.kind == rancha::ItemKind::Collection;
  m[QStringLiteral("name")] = QString::fromStdString(item.name);
  m[QStringLiteral("description")] = QString::fromStdString(item.description);
  m[QStringLiteral("target")] = optionalText(item.target);
  m[QStringLiteral("tags")] = toQt(item.tags);
  m[QStringLiteral("hue")] = item.hue;
  m[QStringLiteral("coverFile")] = optionalText(item.coverFile);
  const StoreUiState storeState = storeStateFor(item);
  m[QStringLiteral("coverUrl")] = item.coverFile ? coverUrl(QString::fromStdString(*item.coverFile)) : storeState.cover;
  // R8: the automatic cover (first page of a comic, manga or PDF), kept apart so the editor still shows "no image".
  m[QStringLiteral("autoCoverUrl")] = item.coverFile ? QString() : AutoCoverProvider::urlFor(item);
  m[QStringLiteral("wallpaperFile")] = optionalText(item.wallpaperFile);
  m[QStringLiteral("wallpaperUrl")] = item.wallpaperFile ? coverUrl(QString::fromStdString(*item.wallpaperFile)) : QString();
  m[QStringLiteral("emulator")] = optionalText(item.emulator);
  m[QStringLiteral("core")] = optionalText(item.core);
  m[QStringLiteral("isFavorite")] = item.isFavorite;
  m[QStringLiteral("isDone")] = item.isDone;
  const bool protectedSection = !shortcut && rancha::isProtectedSection(raw.id, raw.parentId);
  bool insideImported = false;
  bool importedRoot = false;
  if (!shortcut) importedFolderState(raw, &insideImported, &importedRoot);
  m[QStringLiteral("protected")] = protectedSection;
  m[QStringLiteral("insideImportedFolder")] = insideImported;
  m[QStringLiteral("importedFolderRoot")] = importedRoot;
  m[QStringLiteral("removable")] = shortcut || (!protectedSection && !insideImported);
  m[QStringLiteral("fileBacked")] = !shortcut && itemIsFileBacked(raw, insideImported, importedRoot);
  m[QStringLiteral("isShortcut")] = shortcut;
  m[QStringLiteral("shortcutOf")] = shortcut ? QString::fromStdString(raw.shortcutOf.value_or(std::string())) : QString();
  m[QStringLiteral("missing")] = missingIds_.count(raw.id) > 0 || (shortcut && missingIds_.count(item.id) > 0);
  m[QStringLiteral("store")] = storeState.store;
  m[QStringLiteral("storeId")] = storeState.storeId;
  m[QStringLiteral("storeNotInstalled")] = storeState.notInstalled;
  m[QStringLiteral("isRunning")] = runningIds_.contains(QString::fromStdString(shortcut ? item.id : raw.id));
  const auto at = byId_.find(raw.id);
  if (at != byId_.end()) m[QStringLiteral("location")] = QString::fromStdString(rancha::locationOf(items_, byId_, at->second));
  return m;
}

void LibraryModel::reloadVideoPositions() const {
  videoPositions_.clear();
  try {
    const QString path = QString::fromStdU16String(rancha::dataPaths().videoProgress().u16string());
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QByteArray data = file.readAll();
    videoPositions_ = rancha::sanitizeVideoPositions(
        nlohmann::json::parse(data.constData(), data.constData() + data.size()));
  } catch (const std::exception& error) {
    qWarning("Could not read the video progress: %s", error.what());
  }
}

double LibraryModel::videoProgressFor(const rancha::Item& item) const {
  if (item.kind != rancha::ItemKind::Video || !item.target) return 0.0;
  const std::string path = rancha::splitChapterTarget(*item.target).path;
  const auto found = videoPositions_.find(path);
  if (found == videoPositions_.end() || found->second.duration <= 0.0) return 0.0;
  return std::clamp(found->second.seconds / found->second.duration, 0.0, 1.0);
}

QVariantMap LibraryModel::bigPictureItemMap(const rancha::Item& item) const {
  QVariantMap m = itemMap(item);
  if (m.value(QStringLiteral("coverUrl")).toString().isEmpty()) m[QStringLiteral("coverUrl")] = m.value(QStringLiteral("autoCoverUrl"));
  // Store games without a downloaded cover yet keep their colored placeholder. (no-op comment)
  const auto count = counts_.find(item.id);
  const int children = count == counts_.end() ? 0 : count->second;
  const auto colors = rancha::coverColors(item.hue);
  m[QStringLiteral("childCount")] = children;
  m[QStringLiteral("kindText")] = QString::fromStdString(rancha::bigPictureKindLabel(item, children));
  // Continue progress only makes sense for things that are consumed part by part: reading and video.
  // Games/apps and music have no reliable progress, so Home shows no bar for them.
  double progress = 0.0;
  QString progressText;
  if (item.kind == rancha::ItemKind::Readable) {
    progress = std::clamp(item.progress.value_or(0.0), 0.0, 1.0);
    if (progress > 0.0 && progress < 1.0)
      progressText = QString::number(static_cast<int>(std::lround(progress * 100.0))) + QStringLiteral("%");
  } else if (item.kind == rancha::ItemKind::Video) {
    progress = videoProgressFor(item);
    if (progress > 0.0 && progress < 1.0)
      progressText = QString::number(static_cast<int>(std::lround(progress * 100.0))) + QStringLiteral("%");
  }
  m[QStringLiteral("progressText")] = progressText;
  m[QStringLiteral("progress")] = progress;
  const bool game = item.kind == rancha::ItemKind::Launchable && rancha::opensGameScreen(items_, byId_, item);
  m[QStringLiteral("mediaType")] =
      item.kind == rancha::ItemKind::Launchable ? (game ? QStringLiteral("game") : QStringLiteral("app"))
      : item.kind == rancha::ItemKind::Video    ? QStringLiteral("video")
      : item.kind == rancha::ItemKind::Readable ? QStringLiteral("reading")
      : item.kind == rancha::ItemKind::Audio    ? QStringLiteral("music")
                                                : QStringLiteral("collection");
  m[QStringLiteral("lastPlayed")] =
      item.lastOpenedAt ? lastPlayedText(QString::fromStdString(item.id)) : QString();
  m[QStringLiteral("initials")] = QString::fromStdString(rancha::initials(item.name));
  m[QStringLiteral("topColor")] = ThemeBridge::toQt(colors.top);
  m[QStringLiteral("bottomColor")] = ThemeBridge::toQt(colors.bottom);
  m[QStringLiteral("glowColor")] = ThemeBridge::toQt(colors.glow);
  // A song shows its tags (title, artist, album, embedded cover) like the Music page, not its file name.
  if (item.kind == rancha::ItemKind::Audio)
    if (SongListModel* songs = SongListModel::instance()) {
      const QVariantMap song = songs->songById(QString::fromStdString(item.id));
      if (!song.isEmpty()) {
        const QString title = song.value(QStringLiteral("title")).toString();
        if (!title.isEmpty()) {
          m[QStringLiteral("name")] = title;
          m[QStringLiteral("initials")] = QString::fromStdString(rancha::initials(title.toStdString()));
        }
        const QString artist = song.value(QStringLiteral("artist")).toString();
        const QString album = song.value(QStringLiteral("album")).toString();
        const double duration = song.value(QStringLiteral("duration")).toDouble();
        m[QStringLiteral("artist")] = artist;
        m[QStringLiteral("album")] = album;
        m[QStringLiteral("duration")] = duration;
        m[QStringLiteral("durationText")] =
            QString::fromStdString(rancha::formatSongDuration(duration));
        m[QStringLiteral("songPath")] = song.value(QStringLiteral("path"));
        m[QStringLiteral("missing")] = song.value(QStringLiteral("missing"));
        if (song.value(QStringLiteral("hasCover")).toBool() &&
            m.value(QStringLiteral("coverUrl")).toString().isEmpty())
          m[QStringLiteral("coverUrl")] =
              songCoverUrl(song.value(QStringLiteral("path")).toString());
      }
    }
  return m;
}

QVariantList LibraryModel::bigPictureCategories() const {
  QVariantList list;
  for (const auto& category : rancha::buildBigPictureCategories(items_)) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(category.id);
    m[QStringLiteral("kind")] = QString::fromLatin1(rancha::toString(category.kind));
    m[QStringLiteral("label")] = QString::fromStdString(category.label);
    m[QStringLiteral("sectionId")] =
        category.sectionId ? QVariant(QString::fromStdString(*category.sectionId)) : QVariant(QString());
    list.append(m);
  }
  return list;
}

QVariantList LibraryModel::bigPictureList(const QString& categoryId, const QString& folderId) const {
  reloadVideoPositions();
  const auto categories = rancha::buildBigPictureCategories(items_);
  const auto category = rancha::findBigPictureCategory(categories, categoryId.toStdString());
  if (!category) return {};
  const std::optional<std::string> folder =
      folderId.isEmpty() ? std::nullopt : std::optional(folderId.toStdString());
  // The Music section is the whole library's songs, as on the Music page: music added from a folder or
  // from another collection is not under the section in the library tree, but it still belongs here.
  if (!folder && category->kind == rancha::BigPictureCategoryKind::Section && category->sectionId &&
      *category->sectionId == "music") {
    QVariantList list;
    std::unordered_set<std::string> seen;
    if (SongListModel* songs = SongListModel::instance()) {
      for (const QVariant& value : songs->allSongs()) {
        const QString id = value.toMap().value(QStringLiteral("itemId")).toString();
        const auto at = byId_.find(id.toStdString());
        if (id.isEmpty() || at == byId_.end()) continue;
        const std::string& itemId = items_[at->second].id;
        if (!seen.insert(itemId).second) continue;
        list.append(bigPictureItemMap(items_[at->second]));
      }
    }
    // A song the song cache does not know yet (or before the Music page loaded): still show it.
    for (const auto& item : items_) {
      if (item.kind != rancha::ItemKind::Audio || !seen.insert(item.id).second) continue;
      list.append(bigPictureItemMap(item));
    }
    return list;
  }
  QVariantList list;
  for (const std::size_t at : rancha::bigPictureList(items_, *category, folder))
    list.append(bigPictureItemMap(items_[at]));
  return list;
}

QVariantMap LibraryModel::homeFeed() const {
  reloadVideoPositions();
  const rancha::HomeFeed feed = rancha::buildHomeFeed(items_, byId_);
  QVariantMap out;
  QVariantList sections;
  for (const rancha::HomeSection& section : feed.sections) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(section.id);
    m[QStringLiteral("name")] = QString::fromStdString(section.name);
    m[QStringLiteral("hue")] = section.hue;
    m[QStringLiteral("count")] = section.count;
    sections.append(m);
  }
  QVariantList continueItems;
  for (const std::size_t at : feed.continueItems) continueItems.append(bigPictureItemMap(items_[at]));
  QVariantList recentlyAdded;
  for (const std::size_t at : feed.recentlyAdded) recentlyAdded.append(bigPictureItemMap(items_[at]));
  QVariantMap counts;
  counts[QStringLiteral("games")] = feed.games;
  counts[QStringLiteral("apps")] = feed.apps;
  counts[QStringLiteral("videos")] = feed.videos;
  counts[QStringLiteral("reading")] = feed.reading;
  counts[QStringLiteral("music")] = feed.music;
  out[QStringLiteral("sections")] = sections;
  out[QStringLiteral("continueItems")] = continueItems;
  out[QStringLiteral("recentlyAdded")] = recentlyAdded;
  out[QStringLiteral("counts")] = counts;
  out[QStringLiteral("total")] = feed.total;
  return out;
}

void LibraryModel::activateItem(const QString& id) {
  const rancha::Item* found = find(id.toStdString());
  if (!found) return;
  if (found->shortcutOf) {
    openShortcut(*found);  // goes to the original's folder and opens the original itself
    return;
  }
  if (found->kind == rancha::ItemKind::Collection) return;
  const std::string itemId = found->id;  // a copy: launch() may refresh the library
  if (rancha::opensGameScreen(items_, byId_, *found)) emit gameScreenRequested(QString::fromStdString(itemId));
  else launch(QString::fromStdString(itemId));
}

void LibraryModel::toggleFavoriteById(const QString& id) {
  const rancha::Item* found = find(id.toStdString());
  if (!found) return;
  const bool wasShortcut = found->shortcutOf.has_value();
  if (wasShortcut) {
    found = shortcutSource(*found);
    if (!found) return;
  }
  const std::string itemId = found->id;
  const bool value = !found->isFavorite;
  if (repo_) {
    try {
      repo_->setFavorite(itemId, value);
    } catch (const std::exception& error) {
      qWarning("Could not change the favorite: %s", error.what());
      return;
    }
  }
  const auto at = byId_.find(itemId);
  if (at != byId_.end()) items_[at->second].isFavorite = value;
  if (viewType_ == rancha::ViewType::Favorites && !value) {
    rebuild();  // an item taken out of the favorites leaves the Favorites page
  } else {
    const int row = rowOf(QString::fromStdString(itemId));
    if (row >= 0) emit dataChanged(index(row), index(row), {FavoriteRole});
  }
  if (wasShortcut) refreshKeepingView();
  emit bigPictureChanged();
}

QVariantMap LibraryModel::itemAt(int row) const {
  if (row < 0 || row >= static_cast<int>(view_.size())) return {};
  return itemMap(items_[view_[static_cast<std::size_t>(row)]]);
}

QVariantMap LibraryModel::itemById(const QString& id) const {
  const rancha::Item* item = find(id.toStdString());
  return item ? itemMap(*item) : QVariantMap{};
}

int LibraryModel::rowOf(const QString& id) const {
  const std::string wanted = id.toStdString();
  for (std::size_t row = 0; row < view_.size(); ++row)
    if (items_[view_[row]].id == wanted) return static_cast<int>(row);
  return -1;
}

QString LibraryModel::kindLabel(const QString& kind) const {
  switch (rancha::itemKindFromString(kind.toStdString())) {
    case rancha::ItemKind::Collection: return QStringLiteral("Collection");
    case rancha::ItemKind::Launchable: return QStringLiteral("App / Game");
    case rancha::ItemKind::Video: return QStringLiteral("Video");
    case rancha::ItemKind::Readable: return QStringLiteral("Reading");
    case rancha::ItemKind::Audio: return QStringLiteral("Music");
  }
  return {};
}

QString LibraryModel::markLabel(const QString& kind, bool done) const {
  return QString::fromStdString(rancha::markLabel(rancha::itemKindFromString(kind.toStdString()), done));
}

namespace {

// The emulator profiles of settings.json, read only (the file is not changed here). Empty when it cannot be read.
std::vector<rancha::EmulatorProfile> settingsEmulators() {
  try {
    std::ifstream file(rancha::dataPaths().settings(), std::ios::binary);
    if (!file) return {};
    const auto raw = nlohmann::json::parse(file, nullptr, false);
    if (raw.is_discarded()) return {};
    return rancha::sanitizeSettings(raw).emulators;
  } catch (const std::exception& error) {
    qWarning("Could not read the emulators from the settings: %s", error.what());
  }
  return {};
}

// A console game: its emulator profile turns it into a command (ipc.ts runWithEmulator). "" = started.
// The program is started without a shell, with the arguments as a list.
std::string startWithEmulator(const rancha::Item& item, const std::vector<rancha::EmulatorProfile>& profiles) {
  rancha::EmulatorDeps deps;
  deps.list = rancha::listFolderNames;
  deps.exists = [](const std::string& path) { return QFileInfo::exists(QString::fromStdString(path)); };
  deps.isFolder = [](const std::string& path) { return QFileInfo(QString::fromStdString(path)).isDir(); };
  deps.start = [itemId = item.id, itemName = item.name](const rancha::LaunchCommand& command) -> std::string {
    // Emulators go through GameRunner too, so start options (arguments, folder, commands, while-playing, tray)
    // work for console games just like for native and Wine games (R10).
    rancha::LaunchPlan plan;
    plan.type = rancha::LaunchPlan::Type::Spawn;
    plan.command = command.command;
    plan.args = command.args;
    plan.cwd = command.cwd;
    rancha::GameOptions options;
    if (rancha::GamingStore* store = sharedGamingStoreOrNull()) options = rancha::gameGaming(store->get(), itemId).start;
    GameRunner::Job job;
    job.name = itemName;
    job.itemId = itemId;
    job.start = rancha::applyGameOptions(std::move(plan), options, rancha::kPlatform, false);
    job.extraEnv = job.start.env;
    job.failText = "The emulator could not be started: " + command.command;
    job.logPath = gameLogPath(itemId);
    if (!job.logPath.empty()) {
      job.logHeader = rancha::systemInfoLines(currentSystemInfo());
      std::string cmd = "Command: " + command.command;
      for (const std::string& arg : command.args) cmd += " " + arg;
      job.logHeader.push_back(cmd);
    }
    return GameRunner::instance().run(std::move(job));
  };
  deps.home = QDir::homePath().toStdString();
  deps.ranchaCores = ranchaCoresFolders();
  // Before the emulator starts: the console BIOS files its own BIOS folder does not have yet (R10h).
  for (const auto& profile : profiles) {
    if (item.emulator && profile.id == *item.emulator && !profile.exe.empty()) ranchabios::copyBeforeStart(profile);
  }
  return rancha::runWithEmulator(item, profiles, deps);
}

// A Windows game on Linux (R10a): started through Wine or Proton, in the game's own prefix. "" = started.
// umu-run is used only when it is installed AND both the global and the game's switch allow it; otherwise Proton
// runs directly. The program is started without a shell, with the arguments as a list.
// The app's one GamingStore is used (GamingAccess.h), so the settings screen never undoes the remembered prefix.
std::string startWithWine(const rancha::Item& item, const std::string& exe) {
  const rancha::WineHost host = currentWineHost();
  rancha::GamingStore* store = sharedGamingStoreOrNull();
  const rancha::GamingSettings gaming = store ? store->get() : rancha::GamingSettings{};
  const rancha::WineFs fs = rancha::realWineFs();
  const std::vector<rancha::WineBuild> builds = installedWineBuilds(host, gaming, fs);

  rancha::GameGaming game = rancha::gameGaming(gaming, item.id);
  const rancha::WineBuild* build = rancha::pickBuild(builds, game.build, gaming.defaultBuild);
  if (!build) {
    if (!game.build.empty()) {
      return "The Wine/Proton version chosen for this game is no longer installed (" + game.build +
             "). Choose another one in Settings > Linux gaming.";
    }
    return "No Wine or Proton was found. Install Wine from your distribution, or a Proton build (for example "
           "GE-Proton) for Steam.";
  }

  // The prefix is made once and remembered, so renaming the game later does not move it.
  bool madePrefix = false;
  if (game.prefix.empty()) {
    const std::string folder =
        gaming.prefixesFolder.empty() ? rancha::defaultPrefixesFolder(host) : gaming.prefixesFolder;
    game.prefix = rancha::defaultPrefix(folder, item.name, item.id);
    madePrefix = true;
    try {
      if (store) store->setGame(item.id, game);
    } catch (const std::exception& error) {
      // Not fatal: the same name and id give the same folder next time.
      qWarning("Could not remember the Wine prefix of the game: %s", error.what());
    }
  }

  const std::string umuRun = gaming.useUmu && game.options.useUmu ? installedUmuRun(host, fs) : std::string();
  const std::vector<std::string> steamDirs = rancha::linuxSteamDirs(host.home);
  std::string steamClient = steamDirs.empty() ? std::string() : steamDirs.front();
  for (const std::string& dir : steamDirs) {
    if (QFileInfo(QString::fromStdString(dir)).isDir()) {
      steamClient = dir;
      break;
    }
  }

  // R10x: a new prefix can start from the user's template prefix (its files are copied in first).
  if (madePrefix && !gaming.prefixTemplate.empty()) {
    if (QFileInfo(QString::fromStdString(gaming.prefixTemplate)).isDir()) {
      std::error_code copyError;
      const std::filesystem::path from = rancha::pathFromUtf8(gaming.prefixTemplate);
      const std::filesystem::path to = rancha::pathFromUtf8(game.prefix);
      std::filesystem::create_directories(to, copyError);
      if (!copyError) {
        for (const auto& entry : std::filesystem::directory_iterator(from, copyError)) {
          if (copyError) break;
          std::filesystem::copy(entry.path(), to / entry.path().filename(),
                                std::filesystem::copy_options::recursive |
                                    std::filesystem::copy_options::copy_symlinks |
                                    std::filesystem::copy_options::overwrite_existing,
                                copyError);
          if (copyError) break;
        }
      }
      if (copyError) qWarning("Could not copy the prefix template: %s", copyError.message().c_str());
    } else {
      qWarning("The prefix template folder was not found: %s", gaming.prefixTemplate.c_str());
    }
  }

  // R10x: a chosen DXVK / VKD3D-Proton version is copied into a Wine prefix; Proton ships and refreshes its own.
  rancha::WineOptions effective = game.options;
  std::vector<std::string> layerNotes;
  auto chooseLayer = [&](rancha::GraphicsLayer layer, std::string& version, const char* name) {
    if (version.empty()) return;
    if (build->kind != rancha::WineKind::Wine) {
      layerNotes.push_back(std::string(name) + " " + version +
                           " skipped: Proton uses its own bundled DXVK/VKD3D (choose a Wine build for a custom version).");
      version.clear();
      return;
    }
    const std::string folder = rancha::graphicsLayerFolder(host, layer) + "/" + version;
    if (!rancha::isInstalledGraphicsLayer(layer, folder, fs)) {
      layerNotes.push_back(std::string(name) + " " + version + " is not installed any more; using the build's own.");
      version.clear();
    }
  };
  chooseLayer(rancha::GraphicsLayer::Dxvk, effective.dxvkVersion, "DXVK");
  chooseLayer(rancha::GraphicsLayer::Vkd3dProton, effective.vkd3dVersion, "VKD3D-Proton");
  const bool umu = rancha::usesUmu(*build, effective, umuRun);
  // umu-run makes the prefix itself; Wine and Proton want the folder to be there.
  if (!umu) {
    std::error_code error;
    std::filesystem::create_directories(rancha::pathFromUtf8(game.prefix), error);
    if (error) return "Could not make the Wine prefix folder " + game.prefix + ": " + error.message();
  }
  if (!effective.dxvkVersion.empty() || !effective.vkd3dVersion.empty()) {
    const std::filesystem::path windows =
        rancha::pathFromUtf8(rancha::winePrefixFolder(game.prefix, *build, umu)) / "drive_c/windows";
    std::error_code dirError;
    const bool hasSyswow = std::filesystem::is_directory(windows / "syswow64", dirError);
    const bool hasSystem32 = std::filesystem::is_directory(windows / "system32", dirError);
    const bool is64 = hasSyswow || !hasSystem32;
    auto copyLayer = [&](rancha::GraphicsLayer layer, std::string& version, const char* name) {
      if (version.empty()) return;
      const std::string folder = rancha::graphicsLayerFolder(host, layer) + "/" + version;
      bool any = false;
      bool failed = false;
      auto copyArch = [&](const char* arch, const char* dest) {
        const std::filesystem::path from = rancha::pathFromUtf8(folder + "/" + arch);
        std::error_code error;
        if (!std::filesystem::is_directory(from, error)) return;
        const std::filesystem::path to = windows / dest;
        std::filesystem::create_directories(to, error);
        int count = 0;
        if (!error) {
          for (const auto& entry : std::filesystem::directory_iterator(from, error)) {
            if (error) break;
            if (!entry.is_regular_file(error) || entry.path().extension() != ".dll") continue;
            std::filesystem::copy_file(entry.path(), to / entry.path().filename(),
                                       std::filesystem::copy_options::overwrite_existing, error);
            if (error) break;
            ++count;
          }
        }
        if (error) {
          failed = true;
          layerNotes.push_back(std::string(name) + " " + version + ": could not copy into " + dest + ": " +
                               error.message());
        } else if (count > 0) {
          any = true;
          layerNotes.push_back(std::string(name) + " " + version + ": copied " + std::to_string(count) +
                               " DLL(s) into " + dest + ".");
        }
      };
      if (is64) {
        copyArch("x64", "system32");
        copyArch("x86", "syswow64");
      } else {
        copyArch("x86", "system32");
      }
      if (failed || !any) {
        if (!any && !failed) layerNotes.push_back(std::string(name) + " " + version + " has no DLLs to copy.");
        version.clear();
      }
    };
    copyLayer(rancha::GraphicsLayer::Dxvk, effective.dxvkVersion, "DXVK");
    copyLayer(rancha::GraphicsLayer::Vkd3dProton, effective.vkd3dVersion, "VKD3D-Proton");
  }

  const rancha::WineLaunch launch =
      rancha::buildWineLaunch(exe, *build, effective, game.prefix, steamClient, umuRun, installedWrapperTools());
  for (const std::string& note : launch.notes) qInfo("%s", note.c_str());
  for (const std::string& note : layerNotes) qInfo("%s", note.c_str());

  // The game's start options (R10e) add the folder, the commands before/after and "while playing"; its arguments
  // and variables already come from the Wine options.
  rancha::LaunchPlan plan;
  plan.type = rancha::LaunchPlan::Type::Spawn;
  plan.command = launch.command;
  plan.args = launch.args;
  plan.cwd = launch.cwd;
  GameRunner::Job job;
  job.name = item.name;
  job.itemId = item.id;
  job.start = rancha::applyGameOptions(std::move(plan), game.start, rancha::kPlatform, true);
  job.extraEnv = launch.env;
  job.failText = "Could not start " + build->name + ": " + launch.command;
  // The log of this start: the system info and the command first, then the game's output (R10, "why didn't it
  // start?").
  job.logPath = gameLogPath(item.id);
  if (!job.logPath.empty()) {
    job.logHeader = rancha::systemInfoLines(currentSystemInfo());
    job.logHeader.push_back("Build: " + build->name);
    std::string command = "Command: " + launch.command;
    for (const std::string& arg : launch.args) command += " " + arg;
    job.logHeader.push_back(command);
    for (const std::string& note : launch.notes) job.logHeader.push_back("Note: " + note);
    for (const std::string& note : layerNotes) job.logHeader.push_back("Note: " + note);
  }

  // The game's winetricks verbs (its known fixes) that the prefix's winetricks.log does not list yet are installed
  // first, through the same Wine/Proton (and umu, when it is on) as the game. Nothing runs when all are there.
  const std::vector<std::string> wanted = rancha::splitVerbs(game.options.verbs);
  if (!wanted.empty()) {
    QFile logFile(QString::fromStdString(rancha::winePrefixFolder(game.prefix, *build, umu) + "/winetricks.log"));
    std::string doneLog;
    if (logFile.open(QIODevice::ReadOnly)) doneLog = logFile.read(1 << 20).toStdString();
    const std::vector<std::string> pending = rancha::pendingVerbs(wanted, doneLog);
    if (!pending.empty()) {
      std::string winetricks;
#ifdef Q_OS_LINUX
      winetricks = QStandardPaths::findExecutable(QStringLiteral("winetricks")).toStdString();
#endif
      try {
        const rancha::WinetricksRun tricks = rancha::buildWinetricksRun(pending, *build, game.options, game.prefix,
                                                                        steamClient, winetricks, umuRun, fs);
        job.setup.push_back(tricks.command);
        job.setup.insert(job.setup.end(), tricks.args.begin(), tricks.args.end());
        job.setupEnv = tricks.env;
        job.setupName = "winetricks";
        std::string line = "Winetricks first: " + tricks.command;
        for (const std::string& arg : tricks.args) line += " " + arg;
        if (!job.logPath.empty()) job.logHeader.push_back(line);
      } catch (const rancha::LaunchError& error) {
        qWarning("winetricks skipped: %s", error.what());
        if (!job.logPath.empty()) job.logHeader.push_back(std::string("Note: winetricks skipped: ") + error.what());
      }
    }
  }
  return GameRunner::instance().run(std::move(job));
}

}  // namespace

QVariantList LibraryModel::emulatorProfiles() const {
  QVariantList list;
  for (const auto& profile : settingsEmulators()) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(profile.id);
    m[QStringLiteral("name")] = QString::fromStdString(profile.name);
    m[QStringLiteral("retroarch")] = profile.retroarch;
    list.append(m);
  }
  return list;
}

QVariantMap LibraryModel::emulatorCores(const QString& profileId, const QString& romPath) const {
  QVariantList cores;
  QString likely;
  const auto profiles = settingsEmulators();
  const auto found = std::find_if(profiles.begin(), profiles.end(),
                                  [&](const rancha::EmulatorProfile& p) { return p.id == profileId.toStdString(); });
  if (found != profiles.end() && found->retroarch && !QString::fromStdString(found->exe).trimmed().isEmpty()) {
    try {
      std::vector<std::string> names;
      const auto folders =
          rancha::coresFolders(*found, rancha::kPlatform, QDir::homePath().toStdString(), ranchaCoresFolders());
      for (const auto& entry : rancha::installedCores(folders, rancha::listFolderNames)) names.push_back(entry.first);
      const std::string rom = romPath.trimmed().toStdString();
      for (const auto& choice : rancha::suggestCores(rom, names)) {
        QVariantMap m;
        m[QStringLiteral("core")] = QString::fromStdString(choice.core);
        m[QStringLiteral("label")] = QString::fromStdString(rancha::coreLabel(choice.core));
        m[QStringLiteral("likely")] = choice.likely;
        cores.append(m);
      }
      likely = QString::fromStdString(rancha::likelyCore(rom, names).value_or(std::string()));
    } catch (const std::exception& error) {
      qWarning("Could not list the RetroArch cores: %s", error.what());
      cores.clear();
      likely.clear();
    }
  }
  return {{QStringLiteral("cores"), cores}, {QStringLiteral("likely"), likely}};
}

QVariantMap LibraryModel::placeholder(int hue, const QString& name) const {
  const auto colors = rancha::coverColors(hue);
  return {{QStringLiteral("top"), ThemeBridge::toQt(colors.top)},
          {QStringLiteral("bottom"), ThemeBridge::toQt(colors.bottom)},
          {QStringLiteral("glow"), ThemeBridge::toQt(colors.glow)},
          {QStringLiteral("initials"), QString::fromStdString(rancha::initials(name.toStdString()))}};
}

QString LibraryModel::localPath(const QUrl& url) const { return url.isLocalFile() ? url.toLocalFile() : url.toString(); }

QString LibraryModel::suggestName(const QString& path, bool folder, bool rom) const {
  const std::string p = path.trimmed().toStdString();
  if (p.empty()) return {};
  if (rom) return QString::fromStdString(rancha::cleanRomName(rancha::stemOf(rancha::baseName(p))));
  return QString::fromStdString(rancha::nameFromPath(p, folder));
}

QStringList LibraryModel::fileFilters(const QString& kind, bool rom) const {
  const std::optional<rancha::ItemKind> k =
      kind.isEmpty() ? std::nullopt : std::optional(rancha::itemKindFromString(kind.toStdString()));
  return toQt(rancha::pickerFilters(k, rom));
}

QStringList LibraryModel::pictureFilters() const {
  return {QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp *.webp *.gif *.PNG *.JPG *.JPEG)"), QStringLiteral("All files (*)")};
}

// ---------------------------------------------------------------- adding and editing

QVariantMap LibraryModel::newItemDefaults(const QString& kind) const {
  QVariantMap m;
  m[QStringLiteral("kind")] = kind;
  m[QStringLiteral("isFolder")] = rancha::itemKindFromString(kind.toStdString()) == rancha::ItemKind::Collection;
  const bool inFolder = viewType_ == rancha::ViewType::Folder && !currentId_.empty() && find(currentId_);
  m[QStringLiteral("parentId")] = inFolder ? QString::fromStdString(currentId_) : QString();
  m[QStringLiteral("parentName")] = inFolder ? nameOrHome(currentId_) : QStringLiteral("Home");
  for (const char* key : {"name", "description", "target", "coverFile", "coverUrl", "wallpaperFile", "wallpaperUrl",
                          "emulator", "core"})
    m[QLatin1String(key)] = QString();
  m[QStringLiteral("tags")] = QStringList();
  m[QStringLiteral("hue")] = static_cast<int>(QRandomGenerator::global()->bounded(360));
  m[QStringLiteral("protected")] = false;
  return m;
}

bool LibraryModel::hasWallpaper(const QString& kind, const QString& parentId) const {
  if (rancha::itemKindFromString(kind.toStdString()) != rancha::ItemKind::Launchable) return false;
  const std::optional<std::string> parent = parentId.isEmpty() ? std::nullopt : std::optional(parentId.toStdString());
  const auto section = rancha::topSectionOf(items_, byId_, parent);
  return !section || !rancha::isAppsSection(items_[*section]);
}

QVariantList LibraryModel::gameMetadataItems() const {
  QVariantList out;
  for (const rancha::Item& item : items_) {
    if (item.kind != rancha::ItemKind::Launchable) continue;
    if (!rancha::opensGameScreen(items_, byId_, item)) continue;
    out.append(itemMap(item));
  }
  return out;
}

QVariantList LibraryModel::videoFolderItems() const {
  // Collections inside the Video section that hold video files directly (a series / anime folder, a movie
  // folder) and still have no cover of their own: the automatic cover lookup asks the video databases for them.
  QVariantList out;
  for (const rancha::Item& item : items_) {
    if (item.kind != rancha::ItemKind::Collection) continue;
    if (item.coverFile) continue;
    const auto section = rancha::topSectionOf(items_, byId_, item.parentId);
    if (!section || items_[*section].id != "video") continue;
    bool holdsVideo = false;
    for (const rancha::Item& child : items_) {
      if (child.parentId == item.id && child.kind == rancha::ItemKind::Video) {
        holdsVideo = true;
        break;
      }
    }
    if (holdsVideo) out.append(itemMap(item));
  }
  return out;
}

QVariantList LibraryModel::storeImportList() const {
  if (!repo_) return {};
  const std::string home = QDir::homePath().toStdString();
  const std::string configHome = qEnvironmentVariable("XDG_CONFIG_HOME").toStdString();
  const std::string dataHome = qEnvironmentVariable("XDG_DATA_HOME").toStdString();
  std::vector<rancha::imports::StoreGame> found = rancha::imports::scanHeroic(home, configHome);
  for (rancha::imports::StoreGame& game : rancha::imports::scanLutris(home, configHome, dataHome)) found.push_back(std::move(game));
  const auto existing = repo_->existingTargets();
  QVariantList out;
  for (const rancha::imports::StoreGame& game : found) {
    out.push_back(QVariantMap{{QStringLiteral("store"), QString::fromStdString(game.store)},
                              {QStringLiteral("name"), QString::fromStdString(game.name)},
                              {QStringLiteral("target"), QString::fromStdString(game.target)},
                              {QStringLiteral("prefix"), QString::fromStdString(game.prefix)},
                              {QStringLiteral("duplicate"),
                               existing.count(rancha::pathKey(game.target)) > 0}});
  }
  return out;
}

QString LibraryModel::importStoreGames(const QVariantList& games) {
  if (!repo_) return notOpen();
  auto known = repo_->existingTargets();
  int added = 0;
  for (const QVariant& entry : games) {
    const QVariantMap map = entry.toMap();
    const QString name = map.value(QStringLiteral("name")).toString().trimmed();
    const QString target = map.value(QStringLiteral("target")).toString().trimmed();
    if (name.isEmpty() || target.isEmpty()) continue;
    const std::string key = rancha::pathKey(target.toStdString());
    if (!known.insert(key).second) continue;
    rancha::NewItem item;
    item.parentId = viewType_ == rancha::ViewType::Folder && !currentId_.empty() ? std::optional<std::string>(currentId_)
                                                                                : std::optional<std::string>("games");
    item.kind = rancha::ItemKind::Launchable;
    item.name = name.toStdString();
    item.target = target.toStdString();
    try {
      const rancha::Item created = repo_->createItem(item);
      const QString prefix = map.value(QStringLiteral("prefix")).toString().trimmed();
      if (!prefix.isEmpty()) {
        if (rancha::GamingStore* store = sharedGamingStoreOrNull()) {
          rancha::GameGaming game = rancha::gameGaming(store->get(), created.id);
          game.prefix = prefix.toStdString();
          store->setGame(created.id, game);
        }
      }
      ++added;
    } catch (const std::exception& error) {
      refresh();
      return QStringLiteral("Could not add “%1”: %2").arg(name, QString::fromUtf8(error.what()));
    }
  }
  refresh();
  setStatus(added == 1 ? QStringLiteral("Added 1 game.") : QStringLiteral("Added %1 games.").arg(added));
  return {};
}

QString LibraryModel::saveItem(const QVariantMap& data) {
  if (!repo_) return notOpen();
  // Background metadata updates use quiet so they do not move the view or overwrite the status line.
  const bool quiet = data.value(QStringLiteral("quiet")).toBool();
  const QString name = data.value(QStringLiteral("name")).toString().trimmed();
  if (name.isEmpty()) return QStringLiteral("Give it a name first.");
  const QString id = data.value(QStringLiteral("id")).toString();
  const bool hueGiven = data.contains(QStringLiteral("hue"));
  const int hue = std::clamp(data.value(QStringLiteral("hue")).toInt(), 0, 359);
  try {
    std::optional<std::string> removedCover, removedWallpaper;
    std::string savedId;
    if (id.isEmpty()) {
      rancha::NewItem input;
      input.parentId = nullableOf(data, QStringLiteral("parentId"));
      input.kind = rancha::itemKindFromString(data.value(QStringLiteral("kind")).toString().toStdString());
      input.name = name.toStdString();
      input.description = nullableOf(data, QStringLiteral("description"));
      input.target = nullableOf(data, QStringLiteral("target"));
      input.tags = tagListFrom(data.value(QStringLiteral("tags")));
      if (hueGiven) input.hue = hue;
      input.coverFile = nullableOf(data, QStringLiteral("coverFile"));
      input.wallpaperFile = nullableOf(data, QStringLiteral("wallpaperFile"));
      input.emulator = nullableOf(data, QStringLiteral("emulator"));
      input.core = nullableOf(data, QStringLiteral("core"));
      savedId = repo_->createItem(input).id;
      if (!quiet) setStatus(QStringLiteral("Added “%1”.").arg(name));
    } else {
      rancha::ItemPatch patch;
      patch.name = name.toStdString();
      patch.description = nullableOf(data, QStringLiteral("description"));
      patch.target = nullableOf(data, QStringLiteral("target"));
      patch.tags = tagListFrom(data.value(QStringLiteral("tags")));
      if (hueGiven) patch.hue = hue;
      patch.coverFile = nullableOf(data, QStringLiteral("coverFile"));
      patch.wallpaperFile = nullableOf(data, QStringLiteral("wallpaperFile"));
      patch.emulator = nullableOf(data, QStringLiteral("emulator"));
      patch.core = nullableOf(data, QStringLiteral("core"));
      auto result = repo_->updateItem(id.toStdString(), patch);
      removedCover = result.removedCover;
      removedWallpaper = result.removedWallpaper;
      savedId = result.item.id;
      if (!quiet) setStatus(QStringLiteral("Saved “%1”.").arg(name));
    }
    if (covers_) {
      covers_->remove(removedCover);
      covers_->remove(removedWallpaper);
    }
    lastSavedId_ = QString::fromStdString(savedId);
    if (quiet) {
      refreshKeepingView();
    } else {
      refresh();
      const int row = rowOf(lastSavedId_);
      if (row >= 0) emit revealRow(row);
    }
    return {};
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
}

void LibraryModel::addFolder(const QUrl& folder, const QString& content) {
  const QString path = localPath(folder);
  if (!path.isEmpty()) addFolders({path}, content);
}

void LibraryModel::addFolders(const QStringList& paths, const QString& content) {
  QStringList clean;
  for (const auto& p : paths)
    if (!p.trimmed().isEmpty()) clean << p;
  if (clean.isEmpty()) return;
  // A music folder is the playlist's own source: every audio file inside it belongs in the list, so add them
  // directly in the background instead of opening the tick-box preview (like Tauon's folder rescan).
  if (content == QLatin1String("music")) {
    importMusicFolders(clean);
    return;
  }
  std::optional<std::string> parentId;
  // Songs live in playlists, never inside a folder that happens to be open on another page.
  if (viewType_ == rancha::ViewType::Folder && !currentId_.empty() && find(currentId_)) parentId = currentId_;
  folderImport_->start(parentId, nameOrHome(parentId), clean, content);
}

void LibraryModel::rescanMusicFolders(const QStringList& paths) { startMusicFolders(paths, false); }

void LibraryModel::importMusicFolders(const QStringList& paths) { startMusicFolders(paths, true); }

void LibraryModel::startMusicFolders(const QStringList& paths, bool add) {
  const QStringList requested = cleanFolderList(paths);
  if (!repo_) {
    QVariantMap result;
    result[QStringLiteral("ok")] = false;
    result[QStringLiteral("error")] = notOpen();
    result[QStringLiteral("add")] = add;
    result[QStringLiteral("folders")] = QVariantList{};
    result[QStringLiteral("removedIds")] = QVariantList{};
    result[QStringLiteral("removed")] = 0;
    result[QStringLiteral("added")] = 0;
    emit musicFoldersRescanned(result);
    return;
  }
  const int generation = ++musicScanGeneration_;
  musicScanPool_.start([this, generation, add, requested] {
    auto nodes = std::make_shared<std::vector<rancha::ImportNode>>();
    QStringList scanned;
    QString problem;
    try {
      for (const QString& folder : requested) {
        const std::string path = folder.toStdString();
        std::error_code ec;
        if (!std::filesystem::is_directory(rancha::pathFromUtf8(path), ec)) continue;
        rancha::ScanOptions options;
        options.content = rancha::ScanContent::Music;
        options.subfolders = true;
        const rancha::FolderScan scan = rancha::scanFolder(path, options);
        scanned << folder;
        collectMusicLeaves(scan.nodes, *nodes);
      }
    } catch (const std::exception& error) {
      problem = QString::fromUtf8(error.what());
    }
    QMetaObject::invokeMethod(
        this,
        [this, generation, add, requested, scanned, nodes, problem] {
          finishMusicFolders(generation, add, requested, scanned, nodes, problem);
        },
        Qt::QueuedConnection);
  });
}

void LibraryModel::finishMusicFolders(int generation, bool add, const QStringList& requested,
                                      const QStringList& scanned,
                                      const std::shared_ptr<std::vector<rancha::ImportNode>>& nodes,
                                      const QString& problem) {
  if (generation != musicScanGeneration_ || !repo_) return;
  auto resultFor = [&](bool ok, const QString& error) {
    QVariantMap result;
    result[QStringLiteral("ok")] = ok;
    result[QStringLiteral("error")] = error;
    result[QStringLiteral("add")] = add;
    QVariantList folderList;
    for (const QString& f : scanned) folderList << f;
    result[QStringLiteral("folders")] = folderList;
    result[QStringLiteral("removedIds")] = QVariantList{};
    result[QStringLiteral("removed")] = 0;
    result[QStringLiteral("added")] = 0;
    return result;
  };
  if (!problem.isEmpty()) {
    emit musicFoldersRescanned(resultFor(false, problem));
    return;
  }
  if (add && requested.size() > 0 && scanned.isEmpty()) {
    emit musicFoldersRescanned(resultFor(false, QStringLiteral("That folder could not be opened.")));
    return;
  }

  QStringList removedIds;
  try {
    // Files that went missing while their folder is still there (renamed or deleted): the old library entry is
    // no longer useful, so it is removed everywhere (the new name is imported below as a new song).
    std::vector<std::string> removeItems;
    for (const auto& item : repo_->listItems()) {
      if (item.kind != rancha::ItemKind::Audio || !item.target || item.target->empty()) continue;
      std::error_code ec;
      if (std::filesystem::exists(rancha::pathFromUtf8(*item.target), ec)) continue;
      if (missingMusicGone(*item.target, scanned)) removeItems.push_back(item.id);
    }
    if (!removeItems.empty()) {
      const rancha::DeleteResult deleted = repo_->deleteMany(removeItems);
      if (covers_)
        for (const auto& file : deleted.covers) covers_->remove(file);
      for (const auto& id : removeItems) removedIds << QString::fromStdString(id);
    }
  } catch (const std::exception& error) {
    emit musicFoldersRescanned(resultFor(false, QString::fromUtf8(error.what())));
    return;
  }

  int added = 0;
  if (nodes && !nodes->empty()) {
    try {
      const rancha::TreeImportResult imported = repo_->importTree(std::nullopt, *nodes);
      added = imported.added;
    } catch (const std::exception& error) {
      emit musicFoldersRescanned(resultFor(false, QString::fromUtf8(error.what())));
      return;
    }
  }

  if (added > 0 || !removedIds.isEmpty()) {
    refresh();
    if (SongListModel* songs = SongListModel::instance()) songs->reload();
  }

  QVariantMap result = resultFor(true, QString());
  result[QStringLiteral("added")] = added;
  QVariantList removedList;
  for (const QString& id : removedIds) removedList << id;
  result[QStringLiteral("removedIds")] = removedList;
  result[QStringLiteral("removed")] = removedList.size();
  emit musicFoldersRescanned(result);
}

QStringList LibraryModel::removeMissingAudio() {
  QStringList removed;
  if (!repo_) return removed;
  try {
    std::vector<std::string> removeItems;
    for (const auto& item : repo_->listItems()) {
      if (item.kind != rancha::ItemKind::Audio || !item.target || item.target->empty()) continue;
      std::error_code ec;
      if (std::filesystem::exists(rancha::pathFromUtf8(*item.target), ec)) continue;
      const auto parent = rancha::pathFromUtf8(*item.target).parent_path();
      if (parent.empty() || !std::filesystem::is_directory(parent, ec)) continue;  // an unplugged drive keeps its songs
      removeItems.push_back(item.id);
    }
    if (removeItems.empty()) return removed;
    const rancha::DeleteResult deleted = repo_->deleteMany(removeItems);
    if (covers_)
      for (const auto& file : deleted.covers) covers_->remove(file);
    for (const auto& id : removeItems) removed << QString::fromStdString(id);
    refresh();
  } catch (const std::exception& error) {
    qWarning("Could not remove the missing songs: %s", error.what());
  }
  return removed;
}

void LibraryModel::addFiles(const QList<QUrl>& files) {
  QStringList localFiles;
  for (const auto& f : files) {
    const QString p = localPath(f);
    if (!p.isEmpty()) localFiles << p;
  }
  QTimer::singleShot(0, this, [this, localFiles] { emit filesImported(localFiles); });  // after the import
  QStringList folders;
  int unsupported = 0;
  std::optional<std::string> parentId;
  if (viewType_ == rancha::ViewType::Folder && !currentId_.empty() && find(currentId_)) parentId = currentId_;
  if (!repo_) {
    QStringList picked;
    for (const auto& url : files) {
      const QString path = localPath(url);
      if (path.isEmpty()) continue;
      if (QFileInfo(path).isDir()) picked << path;
    }
    if (!picked.isEmpty()) emit foldersToScan(picked);
    else setStatus(notOpen());
    return;
  }
  int added = 0, duplicates = 0, moved = 0;
  QStringList problems;
  QStringList managedSections;  // root + parent id pairs kept in a parallel list
  QStringList managedRoots;
  QStringList managedParents;
  const QString managedRootQ = QString::fromStdString(rancha::utf8Of(rancha::files::managedRoot()));
  const auto managedRootClean = QDir::cleanPath(managedRootQ);
  auto sectionForKind = [](rancha::ItemKind kind) -> QString {
    switch (kind) {
      case rancha::ItemKind::Audio: return QStringLiteral("music");
      case rancha::ItemKind::Video: return QStringLiteral("video");
      case rancha::ItemKind::Readable: return QStringLiteral("reading");
      case rancha::ItemKind::Launchable: return QStringLiteral("games");
      default: return QString();
    }
  };
  auto insideWatchedRoot = [this](const QString& path) {
    for (const SyncSource& source : syncSources_) {
      if (!source.root.isEmpty() && rancha::isUnderFolder(path.toStdString(), source.root.toStdString())) return true;
    }
    return false;
  };
  auto duplicatePathInLibrary = [this](const QString& path) -> QString {
    const std::string p = path.toStdString();
    const QString key = QString::fromStdString(rancha::pathKey(p));
    const rancha::PathInfo info = rancha::pathInfoUtf8(p, true);
    if (!info.exists || info.isDirectory) return {};
    const std::string hash = rancha::partialFileHashUtf8(p);
    if (hash.empty()) return {};
    for (const rancha::Item& existing : items_) {
      if (existing.kind == rancha::ItemKind::Collection || !existing.target || existing.target->empty()) continue;
      if (rancha::pathKey(*existing.target) == key) continue;
      const rancha::PathInfo other = rancha::pathInfoUtf8(*existing.target, true);
      if (!other.exists || other.isDirectory || other.size != info.size) continue;
      if (rancha::partialFileHashUtf8(*existing.target) == hash)
        return QString::fromStdString(existing.name);
    }
    return {};
  };
  for (const auto& url : files) {
    const QString path = localPath(url);
    if (path.isEmpty()) continue;
    if (QFileInfo(path).isDir()) {
      folders << path;
      continue;
    }
    const std::string sourcePath = path.toStdString();
    const auto kind = rancha::detectKind(sourcePath);
    if (!kind) {
      ++unsupported;
      continue;
    }
    std::optional<std::string> itemParent = parentId;
    const QString section = sectionForKind(*kind);
    if (!itemParent && !section.isEmpty()) itemParent = section.toStdString();
    QString finalPath = path;
    const bool alreadyManaged = rancha::isUnderFolder(sourcePath, managedRootQ.toStdString());
    const bool insideWatched = insideWatchedRoot(path);
    if (!alreadyManaged && !insideWatched) {
      // Check path and content before touching the user's file, so a duplicate is never moved into Rancha.
      const QString sourceKey = QString::fromStdString(rancha::pathKey(sourcePath));
      bool sourceAlready = false;
      try {
        auto existing = repo_->existingTargets();
        sourceAlready = existing.count(sourceKey.toStdString()) > 0;
      } catch (const std::exception&) {
      }
      if (sourceAlready || !duplicatePathInLibrary(path).isEmpty()) {
        ++duplicates;
        continue;
      }
      std::string moveError;
      const auto movedTo = rancha::files::importStandaloneFile(
          rancha::pathFromUtf8(sourcePath), *kind, itemParent.value_or(std::string()), rancha::files::managedRoot(),
          &moveError);
      if (!movedTo) {
        problems << QStringLiteral("Could not move %1 into Rancha: %2")
                        .arg(QFileInfo(path).fileName(), QString::fromUtf8(moveError.c_str()));
        continue;
      }
      finalPath = QString::fromStdString(rancha::utf8Of(*movedTo));
      ++moved;
      const QString root = QDir::cleanPath(QFileInfo(finalPath).absolutePath());
      if (!managedRoots.contains(root)) {
        managedRoots << root;
        managedParents << (itemParent ? QString::fromStdString(*itemParent) : QString());
      }
    }
    const QString key = QString::fromStdString(rancha::pathKey(finalPath.toStdString()));
    bool already = false;
    try {
      auto existing = repo_->existingTargets();
      already = existing.count(key.toStdString()) > 0;
    } catch (const std::exception&) {
    }
    if (already) {
      ++duplicates;
      continue;
    }
    const QString sameContent = duplicatePathInLibrary(finalPath);
    if (!sameContent.isEmpty()) {
      ++duplicates;
      continue;
    }
    rancha::NewItem input;
    input.parentId = itemParent;
    input.kind = *kind;
    input.name = rancha::nameFromPath(finalPath.toStdString());
    input.target = finalPath.toStdString();
    input.fileState = "available";
    try {
      const rancha::Item created = repo_->createItem(input);
      items_.push_back(created);
      byId_.emplace(created.id, items_.size() - 1);
      ++added;
    } catch (const std::exception& error) {
      problems << QString::fromUtf8(error.what());
    }
  }
  // Files moved into the managed folder become watched sources, so renames/moves there keep their ids.
  for (int i = 0; i < managedRoots.size(); ++i) ensureManagedSource(managedRoots[i], managedParents.value(i));
  if (added > 0 || !problems.isEmpty()) {
    refresh();
    if (SongListModel* songs = SongListModel::instance()) songs->reload();
  }
  QStringList parts;
  if (added > 0) parts << QStringLiteral("Added %1 to %2.").arg(plural(added, "item", "items"), nameOrHome(parentId));
  if (moved > 0) parts << QStringLiteral("%1 organized in the Rancha folder.").arg(plural(moved, "file was", "files were"));
  if (duplicates > 0) parts << QStringLiteral("%1 already in the library.").arg(plural(duplicates, "was", "were"));
  if (unsupported > 0) parts << QStringLiteral("%1 not supported.").arg(plural(unsupported, "file type is", "file types are"));
  for (const QString& problem : problems) parts << problem;
  if (!parts.isEmpty()) setStatus(parts.join(QLatin1Char(' ')));
  if (!folders.isEmpty()) emit foldersToScan(folders);
}

// ---------------------------------------------------------------- selecting

void LibraryModel::selectionUpdated() {
  if (!view_.empty()) emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1), {SelectedRole});
  emit selectionChanged();
}

void LibraryModel::clickRow(int row, bool ctrl, bool shift) {
  if (row < 0 || row >= static_cast<int>(view_.size())) return;
  const auto next = rancha::clickSelect(selection_, items_[view_[static_cast<std::size_t>(row)]].id, shownIds(), {ctrl, shift});
  if (next == selection_) return;
  selection_ = next;
  selectionUpdated();
}

void LibraryModel::selectAllShown() {
  const auto next = rancha::selectAll(shownIds());
  if (next == selection_) return;
  selection_ = next;
  selectionUpdated();
}

void LibraryModel::clearSelection() {
  if (selection_.ids.empty() && !selection_.anchor) return;
  selection_ = {};
  selectionUpdated();
}

void LibraryModel::setSelection(const QStringList& ids) {
  const auto shown = shownIds();
  std::unordered_set<std::string> allowed(shown.begin(), shown.end());
  rancha::Selection next;
  for (const auto& id : ids) {
    const auto key = id.toStdString();
    if (allowed.count(key)) next.ids.insert(key);
  }
  if (!shown.empty()) {
    for (const auto& id : shown) {
      if (next.ids.count(id)) { next.anchor = id; break; }
    }
  }
  if (next == selection_) return;
  selection_ = next;
  selectionUpdated();
}

bool LibraryModel::isSelectedRow(int row) const {
  if (row < 0 || row >= static_cast<int>(view_.size())) return false;
  return selection_.ids.count(items_[view_[static_cast<std::size_t>(row)]].id) > 0;
}

QStringList LibraryModel::selectedIds() const { return toQt(rancha::inDisplayOrder(selection_, shownIds())); }

QVariantMap LibraryModel::selectionInfo() const {
  const auto ids = rancha::inDisplayOrder(selection_, shownIds());
  bool everyFavorite = !ids.empty(), everyDone = !ids.empty();
  int songs = 0;
  for (const auto& id : ids) {
    const rancha::Item* item = find(id);
    if (!item) continue;
    if (item->shortcutOf) item = shortcutSource(*item);
    if (!item) continue;
    everyFavorite = everyFavorite && item->isFavorite;
    everyDone = everyDone && item->isDone;
    if (item->kind == rancha::ItemKind::Audio) ++songs;
  }
  QStringList removable;
  QStringList fileBacked;
  for (const auto& id : ids) {
    const rancha::Item* item = find(id);
    if (!item || rancha::isProtectedSection(item->id, item->parentId)) continue;
    bool inside = false;
    bool root = false;
    if (item->shortcutOf) {
      removable << QString::fromStdString(id);
      continue;
    }
    importedFolderState(*item, &inside, &root);
    if (!inside) removable << QString::fromStdString(id);
    if (itemIsFileBacked(*item, inside, root)) fileBacked << QString::fromStdString(id);
  }
  return {{QStringLiteral("count"), static_cast<int>(ids.size())},
          {QStringLiteral("everyFavorite"), everyFavorite},
          {QStringLiteral("everyDone"), everyDone},
          {QStringLiteral("songs"), songs},
          {QStringLiteral("deletable"), deletable(toQt(ids))},
          {QStringLiteral("removable"), removable},
          {QStringLiteral("fileBacked"), fileBacked}};
}

void LibraryModel::showInFolder(const QString& id) {
  const rancha::Item* item = find(id.toStdString());
  if (!item) return;
  if (item->shortcutOf) {
    const rancha::Item* source = shortcutSource(*item);
    if (!source) {
      setStatus(QStringLiteral("The original item of this shortcut no longer exists."));
      return;
    }
    item = source;
  }
  const std::string wanted = item->id;
  open(QString::fromStdString(item->parentId.value_or(std::string())));
  selection_ = rancha::selectOnly(wanted);
  selectionUpdated();
  const int row = rowOf(QString::fromStdString(wanted));
  if (row >= 0) emit revealRow(row);
}

void LibraryModel::revealInFileManager(const QString& id) {
  const rancha::Item* item = find(id.toStdString());
  if (!item) return;
  if (item->shortcutOf) {
    const rancha::Item* source = shortcutSource(*item);
    if (!source) {
      setStatus(QStringLiteral("The original item of this shortcut no longer exists."));
      return;
    }
    item = source;
  }
  if (!item->target) return;
  const std::string path = rancha::splitChapterTarget(*item->target).path;
  const QString target = QString::fromStdString(path);
  const QString folder = QFileInfo(target).isDir() ? target : QString::fromStdString(rancha::dirName(path));
  if (!QFileInfo::exists(folder)) {
    setStatus(QStringLiteral("The folder is missing: %1").arg(folder));
    return;
  }
  QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

// ---------------------------------------------------------------- opening (launcher.ts, platformLaunch.ts)

QString LibraryModel::openLabel(const QString& kind) const {
  return QString::fromStdString(rancha::openLabel(rancha::itemKindFromString(kind.toStdString())));
}

QString LibraryModel::launchVideoExternal(const QString& path, const QString& name, const std::string& player,
                                          const std::string& argsTemplate) {
  const QString program = QString::fromStdString(player).trimmed();
  if (program.isEmpty()) return {};
  const QFileInfo executable(program);
  if (!executable.exists() || !executable.isFile()) {
    return QStringLiteral("Your video player was not found at %1. Choose it again in Settings > Video player.")
        .arg(program);
  }
  QStringList args = QProcess::splitCommand(QString::fromStdString(argsTemplate));
  if (args.isEmpty()) args << QStringLiteral("{path}");
  bool hasPath = false;
  for (QString& arg : args) {
    if (arg.contains(QStringLiteral("{path}"))) {
      arg.replace(QStringLiteral("{path}"), path);
      hasPath = true;
    }
  }
  if (!hasPath) args << path;
  QProcess process;
  if (!process.startDetached(program, args, QFileInfo(path).absolutePath())) {
    return QStringLiteral("Could not start %1 for “%2”.").arg(program, name);
  }
  return {};
}

void LibraryModel::recordVideoOpened(const rancha::Item& item, const QString& /*name*/, const QString& statusText) {
  if (missingIds_.erase(item.id)) missingChanged(item.id);
  std::int64_t at = QDateTime::currentMSecsSinceEpoch();
  if (repo_) {
    try {
      at = repo_->markOpened(item.id);
    } catch (const std::exception& error) {
      qWarning("Could not remember when the item was opened: %s", error.what());
    }
  }
  const auto row = byId_.find(item.id);
  if (row != byId_.end()) items_[row->second].lastOpenedAt = at;
  if (viewType_ == rancha::ViewType::Recent || sort_ == rancha::SortMode::Opened) rebuild();
  emit bigPictureChanged();
  setStatus(statusText);
}

bool LibraryModel::launchVideoBuiltin(const rancha::Item& item, const QString& path, const QString& name) {
  VideoPlayer* player = VideoPlayer::instance();
  if (!player || !player->available()) return false;
  // The other videos of the open view become the playlist, so next/previous keep working.
  QVariantList list;
  int start = -1;
  for (const std::size_t row : view_) {
    const rancha::Item& candidate = items_[row];
    if (candidate.kind != rancha::ItemKind::Video || !candidate.target) continue;
    const QString candidatePath = QString::fromStdString(rancha::splitChapterTarget(*candidate.target).path);
    if (!QFileInfo(candidatePath).isFile()) continue;
    if (candidate.id == item.id) start = static_cast<int>(list.size());
    list.append(QVariantMap{{QStringLiteral("path"), candidatePath},
                            {QStringLiteral("title"), QString::fromStdString(candidate.name)},
                            {QStringLiteral("itemId"), QString::fromStdString(candidate.id)}});
  }
  if (start < 0) {
    list.clear();
    list.append(QVariantMap{{QStringLiteral("path"), path},
                            {QStringLiteral("title"), name},
                            {QStringLiteral("itemId"), QString::fromStdString(item.id)}});
    start = 0;
  }
  if (!player->openList(list, start)) return false;
  recordVideoOpened(item, name, QStringLiteral("Playing “%1”…").arg(name));
  return true;
}

void LibraryModel::answerVideoChoice(bool builtin) {
  const QString id = pendingVideoChoiceId_;
  const QString chosenPath = pendingVideoChoicePath_;
  pendingVideoChoiceId_.clear();
  pendingVideoChoicePath_.clear();
  pendingVideoChoiceHasPlayer_ = false;
  if (id.isEmpty()) return;
  const rancha::Item* found = find(id.toStdString());
  if (!found || found->kind != rancha::ItemKind::Video) return;
  const rancha::Item item = *found;
  const QString name = QString::fromStdString(item.name);
  const QString path = !chosenPath.isEmpty()
                           ? chosenPath
                           : QString::fromStdString(rancha::splitChapterTarget(*item.target).path);
  if (builtin) {
    if (launchVideoBuiltin(item, path, name)) return;
    cancelVideoChoice();
    setStatus(QStringLiteral("The built-in player could not open “%1”.").arg(name));
    return;
  }
  std::string externalPlayer;
  std::string externalArgs = "\"{path}\"";
  if (auto* store = sharedSettingsStoreOrNull()) {
    const rancha::Settings& saved = store->get();
    externalPlayer = saved.videoExternalPlayer;
    externalArgs = saved.videoExternalArgs;
  }
  if (!QString::fromStdString(externalPlayer).trimmed().isEmpty()) {
    const QString error = launchVideoExternal(path, name, externalPlayer, externalArgs);
    if (error.isEmpty()) {
      recordVideoOpened(item, name, QStringLiteral("Opening “%1”…").arg(name));
      return;
    }
    showStatus(error);
    return;
  }
  // No external program picked: reopen through the normal path with the system default app.
  forceExternalVideoChoice_ = true;
  launch(id);
}

void LibraryModel::cancelVideoChoice() {
  pendingVideoChoiceId_.clear();
  pendingVideoChoicePath_.clear();
  pendingVideoChoiceHasPlayer_ = false;
}

QString LibraryModel::launch(const QString& id) {
  const rancha::Item* found = find(id.toStdString());
  if (!found) return {};
  if (found->shortcutOf) {
    const rancha::Item* source = shortcutSource(*found);
    if (!source) return QStringLiteral("The original item of this shortcut no longer exists.");
    return launch(QString::fromStdString(source->id));
  }
  if (found->kind == rancha::ItemKind::Collection) return {};
  const rancha::Item item = *found;  // a copy: items_ may change below
  const QString name = QString::fromStdString(item.name);
  if (runningIds_.contains(QString::fromStdString(item.id))) {
    const QString text = QStringLiteral("“%1” is already running. Close it first.").arg(name);
    setStatus(text);
    return text;
  }

  // Comics, manga and PDFs open in the built-in reader (R6), not in the system's PDF viewer.
  if (item.kind == rancha::ItemKind::Readable) {
    // Opening runs on a worker thread; chapter conversion and load failures arrive as signals.
    const QVariantMap opened = reader_ ? reader_->openAsync(QString::fromStdString(item.id)) : QVariantMap();
    const QString status = opened.value(QStringLiteral("status")).toString();
    if (status == QLatin1String("reader")) {
      if (missingIds_.erase(item.id)) missingChanged(item.id);
      std::int64_t at = QDateTime::currentMSecsSinceEpoch();
      if (repo_) {
        try {
          at = repo_->markOpened(item.id);
        } catch (const std::exception& error) {
          qWarning("Could not remember when the item was opened: %s", error.what());
        }
      }
      const auto row = byId_.find(item.id);
      if (row != byId_.end()) items_[row->second].lastOpenedAt = at;
      if (viewType_ == rancha::ViewType::Recent || sort_ == rancha::SortMode::Opened) rebuild();
      emit bigPictureChanged();
      setStatus(QStringLiteral("Opening “%1”…").arg(name));
      return {};
    }
    if (status == QLatin1String("chapters")) {
      setStatus(QStringLiteral("“%1” has several chapters. Each one is an item now; open the one you want.").arg(name));
      open(QString::fromStdString(item.id));
      return {};
    }
    if (status == QLatin1String("missing")) {
      if (missingIds_.insert(item.id).second) missingChanged(item.id);
      const QString where = opened.value(QStringLiteral("path")).toString();
      setStatus(QStringLiteral("Cannot find “%1” at %2. Right-click it and choose “Locate…” to point to its new place.")
                    .arg(name, where));
      return QStringLiteral("Cannot find “%1” at %2. Close this screen, right-click it and choose “Locate…” to point to "
                            "its new place.")
          .arg(name, where);
    }
    const QString message = opened.value(QStringLiteral("message")).toString();
    const QString text = QStringLiteral("Could not open “%1”: %2").arg(name, message);
    setStatus(text);
    return text;
  }

  // Videos: the user picks the built-in libmpv player or their own installed player (Settings > Video player).
  // "Ask" shows a small themed dialog in Main.qml and waits for answerVideoChoice().
  if (item.kind == rancha::ItemKind::Video) {
    const QString path = item.target
        ? QString::fromStdString(rancha::splitChapterTarget(*item.target).path)
        : QString();
    if (QFileInfo(path).isFile()) {
      std::string choice = "ask";
      std::string externalPlayer;
      std::string externalArgs = "\"{path}\"";
      if (auto* store = sharedSettingsStoreOrNull()) {
        const rancha::Settings& saved = store->get();
        choice = saved.videoPlayerChoice;
        externalPlayer = saved.videoExternalPlayer;
        externalArgs = saved.videoExternalArgs;
      }
      if (forceExternalVideoChoice_) {
        forceExternalVideoChoice_ = false;
        choice = "external";
      }
      const bool hasCustomPlayer = !QString::fromStdString(externalPlayer).trimmed().isEmpty();
      if (choice == "ask") {
        pendingVideoChoiceId_ = QString::fromStdString(item.id);
        pendingVideoChoicePath_ = path;
        pendingVideoChoiceHasPlayer_ = hasCustomPlayer;
        emit videoChoiceRequested(name, path, hasCustomPlayer);
        return {};
      }
      const bool wantBuiltin = choice != "external";
      if (wantBuiltin) {
        if (VideoPlayer* player = VideoPlayer::instance(); player && player->available()) {
          if (launchVideoBuiltin(item, path, name)) return {};
        }
      } else if (hasCustomPlayer) {
        const QString error = launchVideoExternal(path, name, externalPlayer, externalArgs);
        if (error.isEmpty()) {
          recordVideoOpened(item, name, QStringLiteral("Opening “%1”…").arg(name));
          return {};
        }
        setStatus(error);
        return error;
      }
      // External with no program set (or built-in unavailable): the system default video app opens it below.
    }
  }

  // Songs play in the app's own player (the Music page and the mini player), not in the system's music app.
  if (item.kind == rancha::ItemKind::Audio && playAudioItem(item)) {
    setStatus(QStringLiteral("Playing “%1”…").arg(name));
    return {};
  }

  // Console games run with their emulator profile (launcher.ts / ipc.ts runWithEmulator), read once here.
  const bool emulated = item.kind == rancha::ItemKind::Launchable && item.emulator.has_value();
  const std::vector<rancha::EmulatorProfile> profiles = emulated ? settingsEmulators() : std::vector<rancha::EmulatorProfile>();

  rancha::LauncherDeps deps;
  deps.exists = [](const std::string& path) { return QFileInfo::exists(QString::fromStdString(path)); };
  deps.start = [&profiles](const rancha::Item& it) -> std::string {
    if (it.kind == rancha::ItemKind::Launchable && it.emulator) return startWithEmulator(it, profiles);
    const std::string path = rancha::splitChapterTarget(*it.target).path;
    // Windows games on Linux run through Wine/Proton (R10a) instead of being handed to the system.
    if (rancha::kPlatform == rancha::Platform::Linux && rancha::runsWithWine(path)) return startWithWine(it, path);
    rancha::PlatformFs fs;
    fs.isExecutable = [](const std::string& p) {
      const QFileInfo info(QString::fromStdString(p));
      return info.isFile() && info.isExecutable();
    };
    fs.readText = [](const std::string& p) -> std::optional<std::string> {
      QFile file(QString::fromStdString(p));
      if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
      return file.readAll().toStdString();
    };
    const rancha::LaunchPlan plan = rancha::planLaunch(path, rancha::kPlatform, fs);
    // Only games and apps get start options (R10e); other files open exactly as before.
    rancha::GameOptions options;
    if (it.kind == rancha::ItemKind::Launchable) {
      if (rancha::GamingStore* store = sharedGamingStoreOrNull()) options = rancha::gameGaming(store->get(), it.id).start;
    }
    GameRunner::Job job;
    job.name = it.name;
    job.itemId = it.id;
    job.start = rancha::applyGameOptions(plan, options, rancha::kPlatform, false);
    job.extraEnv = job.start.env;
    // The last-start log (R10): every game and app Rancha starts keeps its output, native ones too.
    if (it.kind == rancha::ItemKind::Launchable) {
      job.logPath = gameLogPath(it.id);
      if (!job.logPath.empty()) {
        job.logHeader = rancha::systemInfoLines(currentSystemInfo());
        std::string cmd = "Command: " + plan.command;
        for (const std::string& arg : plan.args) cmd += " " + arg;
        job.logHeader.push_back(cmd);
      }
    }
    return GameRunner::instance().run(std::move(job));
  };
  deps.markOpened = [this](const std::string& itemId) -> std::int64_t {
    if (repo_) {
      try {
        return repo_->markOpened(itemId);
      } catch (const std::exception& error) {
        qWarning("Could not remember when the item was opened: %s", error.what());
      }
    }
    return QDateTime::currentMSecsSinceEpoch();
  };

  // A game that fails after the command before it (or the command after it) is reported later, in the status line.
  static bool runnerConnected = false;
  if (!runnerConnected) {
    runnerConnected = true;
    connect(&GameRunner::instance(), &GameRunner::failed, this, [this](const QString& message) { setStatus(message); });
  }
  const rancha::OpenResult result = rancha::openLibraryItem(item, deps);
  switch (result.status) {
    case rancha::OpenResult::Status::Opened: {
      if (missingIds_.erase(item.id)) missingChanged(item.id);
      const auto at = byId_.find(item.id);
      if (at != byId_.end()) items_[at->second].lastOpenedAt = result.openedAt;
      if (viewType_ == rancha::ViewType::Recent || sort_ == rancha::SortMode::Opened) rebuild();
      emit bigPictureChanged();
      setStatus(QStringLiteral("%1 “%2”…").arg(item.kind == rancha::ItemKind::Video ? QStringLiteral("Opening")
                                                                                      : QStringLiteral("Launching"),
                                                name));
      break;
    }
    case rancha::OpenResult::Status::Missing: {
      if (missingIds_.insert(item.id).second) missingChanged(item.id);
      const QString where = QString::fromStdString(result.path);
      setStatus(QStringLiteral("Cannot find “%1” at %2. Right-click it and choose “Locate…” to point to its new place.")
                    .arg(name, where));
      return QStringLiteral("Cannot find “%1” at %2. Close this screen, right-click it and choose “Locate…” to point to "
                            "its new place.")
          .arg(name, where);
    }
    case rancha::OpenResult::Status::NoTarget:
      setStatus(QStringLiteral("“%1” has no location yet. Select it and press F2 to choose one.").arg(name));
      return QStringLiteral("“%1” has no location yet. Close this screen, select it and press F2 to choose one.").arg(name);
    case rancha::OpenResult::Status::Failed: {
      const QString text = QStringLiteral("Could not open “%1”: %2").arg(name, QString::fromStdString(result.message));
      setStatus(text);
      return text;
    }
  }
  return {};
}

// ---------------------------------------------------------------- the game screen and missing files

bool LibraryModel::isRunning(const QString& id) const { return runningIds_.contains(id); }

QString LibraryModel::stop(const QString& id) {
  if (!runningIds_.contains(id)) return QStringLiteral("That game is not running.");
  if (!GameRunner::instance().stopItem(id.toStdString())) return QStringLiteral("The game could not be stopped.");
  return {};
}

bool LibraryModel::opensGameScreen(const QString& id) const {
  const rancha::Item* item = find(id.toStdString());
  return item && rancha::opensGameScreen(items_, byId_, *item);
}

QString LibraryModel::playtimeText(const QString& id) const {
  const rancha::GameStats stats = gameStats_ ? gameStats_->get(id.toStdString()) : rancha::GameStats{};
  return QString::fromStdString(rancha::playtimeText(stats.playSeconds));
}

// The game closed: add how long it ran to its total (kept in game-stats.json between launches).
void LibraryModel::recordGameSession(const QString& id) {
  const qint64 started = gameStartedMs_.take(id);
  if (started <= 0 || !gameStats_) return;
  const qint64 seconds = (QDateTime::currentMSecsSinceEpoch() - started) / 1000;
  if (seconds <= 0) return;  // a launcher that closed at once is not a session
  gameStats_->recordSession(id.toStdString(), seconds);
  gameStats_->save();
}

QString LibraryModel::lastPlayedText(const QString& id) const {
  const rancha::Item* item = find(id.toStdString());
  if (!item) return {};
  const QDateTime now = QDateTime::currentDateTime();
  return QString::fromStdString(rancha::lastPlayedText(item->lastOpenedAt, now.toMSecsSinceEpoch(),
                                                       static_cast<std::int64_t>(now.offsetFromUtc()) * 1000));
}

bool LibraryModel::updateMissing() {
  std::unordered_set<std::string> found;
  if (repo_) {  // the sample library's paths are made up: nothing there is "missing"
    const auto exists = [](const std::string& path) { return QFileInfo::exists(QString::fromStdString(path)); };
    for (auto& id : rancha::findMissing(items_, exists)) {
      // An owned store game that is not installed yet uses a store link (epic://...) instead of a file path;
      // it is "Not installed", not a missing file.
      const auto it = byId_.find(id);
      if (it != byId_.end() && storeStateFor(items_[it->second]).notInstalled) continue;
      found.insert(std::move(id));
    }
    for (const rancha::Item& item : items_) {
      if (!item.shortcutOf) continue;
      if (found.count(*item.shortcutOf)) found.insert(item.id);
    }
  }
  if (found == missingIds_) return false;
  missingIds_ = std::move(found);
  return true;
}

void LibraryModel::checkMissing() {
  if (!updateMissing() || view_.empty()) return;
  emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1), {MissingRole});
}

void LibraryModel::missingChanged(const std::string& id) {
  const int row = rowOf(QString::fromStdString(id));
  if (row >= 0) emit dataChanged(index(row), index(row), {MissingRole});
}

QString LibraryModel::relocate(const QString& id, const QUrl& url) {
  if (!repo_) return notOpen();
  const rancha::Item* item = find(id.toStdString());
  if (!item) return QStringLiteral("This item is no longer in the library.");
  const QString path = localPath(url);
  if (path.isEmpty()) return {};
  const QString name = QString::fromStdString(item->name);
  rancha::ItemPatch patch;
  patch.target = rancha::Nullable(path.toStdString());
  try {
    repo_->updateItem(item->id, patch);
  } catch (const std::exception& error) {
    const QString text = QString::fromUtf8(error.what());
    setStatus(text);
    return text;
  }
  refresh();  // also checks again which files are missing
  setStatus(QStringLiteral("Updated the location of “%1”.").arg(name));
  return {};
}

// ---------------------------------------------------------------- organizing

QVariantList LibraryModel::shortcutTargets(const QStringList& ids) const {
  std::unordered_set<std::string> forbidden;
  std::optional<std::string> commonParent;
  bool first = true, same = true;
  for (const QString& qid : ids) {
    const rancha::Item* item = find(qid.toStdString());
    if (!item || item->shortcutOf) continue;
    const std::string parent = item->parentId.value_or(std::string());
    if (first) commonParent = parent;
    else if (commonParent != parent) same = false;
    first = false;
    if (item->kind != rancha::ItemKind::Collection) continue;
    std::vector<std::string> stack{item->id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!forbidden.insert(current).second) continue;
      for (const rancha::Item& child : items_)
        if (child.parentId && *child.parentId == current) stack.push_back(child.id);
    }
  }
  const std::string current = same && commonParent ? *commonParent : std::string("\x01");
  QVariantList list;
  const std::function<void(const std::string&, int)> walk = [&](const std::string& parent, int depth) {
    for (std::size_t i : rancha::childrenOf(items_, parent, rancha::SortMode::Name)) {
      const rancha::Item& folder = items_[i];
      if (folder.kind != rancha::ItemKind::Collection || folder.shortcutOf || forbidden.count(folder.id)) continue;
      list.append(QVariantMap{{QStringLiteral("id"), QString::fromStdString(folder.id)},
                              {QStringLiteral("name"), QString::fromStdString(folder.name)},
                              {QStringLiteral("depth"), depth},
                              {QStringLiteral("current"), folder.id == current}});
      walk(folder.id, depth + 1);
    }
  };
  walk({}, 1);
  return list;
}

QVariantMap LibraryModel::addShortcuts(const QStringList& ids, const QString& collectionId) {
  QVariantMap result{{QStringLiteral("ok"), false}, {QStringLiteral("added"), 0}, {QStringLiteral("skipped"), 0},
                     {QStringLiteral("error"), QString()}};
  if (!repo_) {
    result[QStringLiteral("error")] = notOpen();
    return result;
  }
  const rancha::Item* destination = find(collectionId.toStdString());
  if (!destination || destination->kind != rancha::ItemKind::Collection || destination->shortcutOf) {
    result[QStringLiteral("error")] = QStringLiteral("Choose a collection for the shortcut.");
    return result;
  }
  // The destination cannot be inside the source collection itself.
  const std::string destinationId = destination->id;
  const QString destinationName = QString::fromStdString(destination->name);
  std::unordered_set<std::string> existing;
  for (const rancha::Item& item : items_) {
    if (item.shortcutOf && item.parentId && *item.parentId == destinationId) existing.insert(*item.shortcutOf);
  }
  int added = 0, skipped = 0;
  try {
    for (const QString& qid : ids) {
      const rancha::Item* source = find(qid.toStdString());
      if (!source || source->shortcutOf || source->id == destinationId ||
          rancha::isProtectedSection(source->id, source->parentId)) {
        ++skipped;
        continue;
      }
      bool inside = false;
      std::optional<std::string> parent = destination->parentId;
      for (int guard = 0; parent && guard < 128; ++guard) {
        if (*parent == source->id) {
          inside = true;
          break;
        }
        const auto up = byId_.find(*parent);
        if (up == byId_.end()) break;
        parent = items_[up->second].parentId;
      }
      if (inside || !existing.insert(source->id).second) {
        ++skipped;
        continue;
      }
      rancha::NewItem input;
      input.parentId = destinationId;
      input.kind = source->kind;
      input.name = source->name;
      input.hue = source->hue;
      input.shortcutOf = source->id;
      repo_->createItem(input);
      ++added;
    }
    if (added > 0) {
      refresh();
      setStatus(added == 1 ? QStringLiteral("Added a shortcut to “%1”.").arg(destinationName)
                           : QStringLiteral("Added %1 shortcuts to “%2”.").arg(added).arg(destinationName));
      addActivity(QStringLiteral("shortcut"),
                  added == 1 ? QStringLiteral("Added a shortcut to “%1”").arg(destinationName)
                             : QStringLiteral("Added %1 shortcuts to “%2”").arg(added).arg(destinationName));
    }
    result[QStringLiteral("ok")] = true;
    result[QStringLiteral("added")] = added;
    result[QStringLiteral("skipped")] = skipped;
  } catch (const std::exception& error) {
    refresh();
    result[QStringLiteral("error")] = QString::fromUtf8(error.what());
  }
  return result;
}

QStringList LibraryModel::deletable(const QStringList& ids) const {
  QStringList out;
  for (const auto& id : ids) {
    const rancha::Item* item = find(id.toStdString());
    if (item && !rancha::isProtectedSection(item->id, item->parentId)) out << id;
  }
  return out;
}

int LibraryModel::countHidden(const QStringList& ids) const {
  std::unordered_set<std::string> chosen;
  for (const auto& id : ids) chosen.insert(id.toStdString());
  int hidden = 0;
  for (std::size_t i = 0; i < items_.size(); ++i) {
    if (chosen.count(items_[i].id)) continue;
    for (std::size_t up : rancha::ancestorsOf(items_, byId_, i)) {
      if (chosen.count(items_[up].id)) {
        ++hidden;
        break;
      }
    }
  }
  return hidden;
}

QString LibraryModel::createSection(const QString& name) {
  if (!repo_) return notOpen();
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) return QStringLiteral("Type a name for the collection.");
  try {
    rancha::NewItem item;
    item.kind = rancha::ItemKind::Collection;
    item.name = trimmed.toStdString();
    repo_->createItem(item);
    refresh();
    setStatus(QStringLiteral("Created the collection “%1”.").arg(trimmed));
    return {};
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
}

QString LibraryModel::renameSection(const QString& id, const QString& name) {
  if (!repo_) return notOpen();
  const rancha::Item* item = find(id.toStdString());
  if (!item || item->parentId || item->kind != rancha::ItemKind::Collection)
    return QStringLiteral("Only collections in the sidebar can be renamed.");
  if (rancha::isProtectedSection(item->id, item->parentId))
    return QStringLiteral("The main sections cannot be renamed.");
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) return QStringLiteral("Type a name for the collection.");
  try {
    rancha::ItemPatch patch;
    patch.name = trimmed.toStdString();
    repo_->updateItem(id.toStdString(), patch);
    refresh();
    setStatus(QStringLiteral("Renamed the collection to “%1”.").arg(trimmed));
    return {};
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
}

QString LibraryModel::deleteSection(const QString& id) {
  if (!repo_) return notOpen();
  const rancha::Item* item = find(id.toStdString());
  if (!item || item->parentId || item->kind != rancha::ItemKind::Collection)
    return QStringLiteral("Only collections in the sidebar can be deleted.");
  if (rancha::isProtectedSection(item->id, item->parentId))
    return QStringLiteral("The main sections cannot be deleted.");
  const QString name = QString::fromStdString(item->name);
  try {
    const auto result = repo_->deleteMany({id.toStdString()});
    if (covers_)
      for (const auto& file : result.covers) covers_->remove(file);
    refresh();
    setStatus(QStringLiteral("Deleted the collection “%1”.").arg(name));
    return {};
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
}

QString LibraryModel::moveSection(const QString& id, int delta) {
  if (!repo_) return notOpen();
  if (delta == 0) return {};
  std::vector<std::string> ordered;
  for (std::size_t i : rancha::childrenOf(items_, "", rancha::SortMode::Custom)) {
    if (items_[i].kind == rancha::ItemKind::Collection) ordered.push_back(items_[i].id);
  }
  const auto at = std::find(ordered.begin(), ordered.end(), id.toStdString());
  if (at == ordered.end()) return QStringLiteral("Only collections in the sidebar can be moved.");
  const long index = static_cast<long>(at - ordered.begin());
  const long target = index + (delta < 0 ? -1 : 1);
  if (target < 0 || target >= static_cast<long>(ordered.size())) return {};
  std::optional<std::string> before;
  if (delta < 0) before = ordered[static_cast<std::size_t>(target)];
  else if (target + 1 < static_cast<long>(ordered.size())) before = ordered[static_cast<std::size_t>(target + 1)];
  try {
    repo_->placeMany({id.toStdString()}, before);
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
  refresh();
  return {};
}

QVariantMap LibraryModel::syncStoreGames(const QVariantList& games) {
  QHash<QString, StoreUiState> states;
  QVariantMap itemIds;
  if (!repo_) {
    storeStates_ = states;
    return itemIds;
  }
  // Existing non-collection items by their location (so a game already in the library is reused, not doubled).
  QHash<QString, QString> byTarget;
  for (const auto& item : items_) {
    if (item.kind == rancha::ItemKind::Collection || !item.target) continue;
    const QString key = QString::fromStdString(rancha::pathKey(*item.target));
    if (!byTarget.contains(key)) byTarget.insert(key, QString::fromStdString(item.id));
  }
  const bool hasGamesSection = [&] {
    const auto it = byId_.find("games");
    return it != byId_.end() && items_[it->second].kind == rancha::ItemKind::Collection;
  }();
  QSet<QString> claimed;
  QStringList toGames;
  bool changed = false;
  QString problem;
  for (const QVariant& value : games) {
    const QVariantMap map = value.toMap();
    const QString gameKey = map.value(QStringLiteral("key")).toString();
    const QString name = map.value(QStringLiteral("name")).toString().trimmed();
    const QString target = map.value(QStringLiteral("target")).toString().trimmed();
    if (gameKey.isEmpty() || target.isEmpty()) continue;
    const QString targetKey = QString::fromStdString(rancha::pathKey(target.toStdString()));
    // A hidden game stays out of the library: store rescans must not recreate or move it back in.
    if (hiddenKeys_.contains(targetKey)) continue;
    StoreUiState state;
    state.known = true;
    state.notInstalled = !map.value(QStringLiteral("installed")).toBool();
    state.cover = map.value(QStringLiteral("cover")).toString();
    state.store = map.value(QStringLiteral("store")).toString() == QLatin1String("steam") ? QStringLiteral("Steam")
                                                                                          : QStringLiteral("Epic Games");
    state.storeId = map.value(QStringLiteral("storeId")).toString();
    states.insert(target, state);
    if (name.isEmpty()) continue;
    const std::string wantedId = map.value(QStringLiteral("itemId")).toString().toStdString();
    const rancha::Item* existing = nullptr;
    if (!wantedId.empty()) {
      const auto it = byId_.find(wantedId);
      if (it != byId_.end() && items_[it->second].kind != rancha::ItemKind::Collection) existing = &items_[it->second];
    }
    if (!existing) {
      const auto it = byTarget.find(targetKey);
      if (it != byTarget.end() && !claimed.contains(*it)) {
        const auto at = byId_.find(it->toStdString());
        if (at != byId_.end()) existing = &items_[at->second];
      }
    }
    if (!existing) {
      // An installed Epic game's target is its executable, while its library entry may still point at the old
      // epic://<storeId> link (and a Steam entry uses the canonical steam://rungameid/<id>). Match that link too
      // so installing or rescanning updates the existing entry instead of creating a duplicate.
      const QString storeId = map.value(QStringLiteral("storeId")).toString().trimmed();
      if (!storeId.isEmpty()) {
        const QString link = state.store == QLatin1String("Steam")
                                 ? QStringLiteral("steam://rungameid/%1").arg(storeId)
                                 : QStringLiteral("epic://%1").arg(storeId);
        const auto it = byTarget.find(QString::fromStdString(rancha::pathKey(link.toStdString())));
        if (it != byTarget.end() && !claimed.contains(*it)) {
          const auto at = byId_.find(it->toStdString());
          if (at != byId_.end()) existing = &items_[at->second];
        }
      }
    }
    auto applyPrefix = [&](const std::string& id) {
      const QString prefix = map.value(QStringLiteral("prefix")).toString().trimmed();
      const QString launchArgs = map.value(QStringLiteral("launchArgs")).toString().trimmed();
      if (prefix.isEmpty() && launchArgs.isEmpty()) return;
      if (rancha::GamingStore* store = sharedGamingStoreOrNull()) {
        rancha::GameGaming game = rancha::gameGaming(store->get(), id);
        bool update = false;
        if (!prefix.isEmpty() && game.prefix != prefix.toStdString()) {
          game.prefix = prefix.toStdString();
          update = true;
        }
        // Epic's manifest carries launch arguments (for example -epicportal). They are added as the defaults
        // unless the game already has its own arguments.
        if (!launchArgs.isEmpty() && game.options.args.empty() && game.start.args.empty()) {
          game.options.args = launchArgs.toStdString();
          game.start.args = launchArgs.toStdString();
          update = true;
        }
        if (update) store->setGame(id, game);
      }
    };
    auto patchExisting = [&](const rancha::Item& item) {
      bool patchNeeded = false;
      rancha::ItemPatch patch;
      if (!item.target || rancha::pathKey(*item.target) != targetKey) {
        patch.target = target.toStdString();
        patchNeeded = true;
      }
      if (item.name.empty()) {
        patch.name = name.toStdString();
        patchNeeded = true;
      }
      if (patchNeeded) {
        try {
          repo_->updateItem(item.id, patch);
          changed = true;
        } catch (const std::exception& error) {
          if (problem.isEmpty()) problem = QString::fromUtf8(error.what());
        }
      }
    };
    if (existing) {
      const bool atGamesRoot = !existing->parentId || (existing->parentId && *existing->parentId == "games");
      patchExisting(*existing);
      if (atGamesRoot) {
        const std::string id = existing->id;
        claimed.insert(QString::fromStdString(id));
        itemIds.insert(gameKey, QString::fromStdString(id));
        if (!existing->parentId) toGames.append(QString::fromStdString(id));
        applyPrefix(id);
      } else {
        // The user moved this entry into their own collection. Keep it there, and restore the canonical entry
        // under Games so the main library list stays complete on store rescans.
        claimed.insert(QString::fromStdString(existing->id));
        const rancha::Item* rootEntry = nullptr;
        for (const auto& candidate : items_) {
          if (candidate.kind == rancha::ItemKind::Collection || !candidate.parentId ||
              *candidate.parentId != "games" || !candidate.target)
            continue;
          if (rancha::pathKey(*candidate.target) != targetKey) continue;
          if (claimed.contains(QString::fromStdString(candidate.id))) continue;
          rootEntry = &candidate;
          break;
        }
        if (rootEntry) {
          const std::string id = rootEntry->id;
          claimed.insert(QString::fromStdString(id));
          itemIds.insert(gameKey, QString::fromStdString(id));
          patchExisting(*rootEntry);
          applyPrefix(id);
        } else if (hasGamesSection) {
          rancha::NewItem item;
          item.parentId = std::string("games");
          item.kind = rancha::ItemKind::Launchable;
          item.name = name.toStdString();
          item.target = target.toStdString();
          try {
            const rancha::Item created = repo_->createItem(item);
            itemIds.insert(gameKey, QString::fromStdString(created.id));
            claimed.insert(QString::fromStdString(created.id));
            changed = true;
            applyPrefix(created.id);
          } catch (const std::exception& error) {
            if (problem.isEmpty()) problem = QString::fromUtf8(error.what());
          }
        } else {
          itemIds.insert(gameKey, QString::fromStdString(existing->id));
        }
      }
    } else if (hasGamesSection) {
      rancha::NewItem item;
      item.parentId = std::string("games");
      item.kind = rancha::ItemKind::Launchable;
      item.name = name.toStdString();
      item.target = target.toStdString();
      try {
        const rancha::Item created = repo_->createItem(item);
        itemIds.insert(gameKey, QString::fromStdString(created.id));
        claimed.insert(QString::fromStdString(created.id));
        changed = true;
        applyPrefix(created.id);
      } catch (const std::exception& error) {
        if (problem.isEmpty()) problem = QString::fromUtf8(error.what());
      }
    }
  }
  if (!toGames.isEmpty()) {
    const auto list = toStd(toGames);
    try {
      if (repo_->moveMany(list, std::string("games")) > 0) changed = true;
    } catch (const std::exception&) {
    }
  }
  // Steam / Epic links that are already in the library but are not in the store's cached game list (for example
  // a Steam game imported earlier that is no longer installed) still belong to that store. Without this the
  // card showed a normal Game with "Play" instead of the faded "Not installed" state and an Install button.
  for (const auto& item : items_) {
    if (item.kind == rancha::ItemKind::Collection || !item.target) continue;
    const QString target = QString::fromStdString(*item.target);
    if (states.contains(target)) continue;
    if (hiddenKeys_.contains(QString::fromStdString(rancha::pathKey(*item.target)))) continue;
    const QString lower = target.toLower();
    StoreUiState state;
    if (lower.startsWith(QStringLiteral("steam://rungameid/"))) {
      QString appId = target.mid(QStringLiteral("steam://rungameid/").size());
      while (appId.endsWith(QLatin1Char('/'))) appId.chop(1);
      if (appId.isEmpty() || !std::all_of(appId.begin(), appId.end(), [](QChar c) { return c.isDigit(); })) continue;
      state.known = true;
      state.notInstalled = true;
      state.store = QStringLiteral("Steam");
      state.storeId = appId;
    } else if (lower.startsWith(QStringLiteral("epic://"))) {
      QString appName = target.mid(QStringLiteral("epic://").size());
      while (appName.endsWith(QLatin1Char('/'))) appName.chop(1);
      if (appName.isEmpty()) continue;
      state.known = true;
      state.notInstalled = true;
      state.store = QStringLiteral("Epic Games");
      state.storeId = appName;
    } else {
      continue;
    }
    states.insert(target, state);
  }
  bool orderChanged = states.size() != storeStates_.size();
  if (!orderChanged) {
    for (auto it = states.constBegin(); it != states.constEnd(); ++it) {
      const auto old = storeStates_.constFind(it.key());
      if (old == storeStates_.constEnd() || old->known != it->known ||
          old->notInstalled != it->notInstalled || old->store != it->store ||
          old->storeId != it->storeId || old->cover != it->cover) {
        orderChanged = true;
        break;
      }
    }
  }
  storeStates_ = states;
  if (changed) {
    refresh();
  } else if (orderChanged) {
    rebuild();
  } else if (!view_.empty()) {
    emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1),
                     {StoreRole, StoreNotInstalledRole, CoverUrlRole});
  }
  if (updateMissing() && !view_.empty())
    emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1), {MissingRole});
  if (!problem.isEmpty()) setStatus(problem);
  return itemIds;
}

void LibraryModel::storeStateChanged() {
  // Store names and the installed flag decide the grouping/order, so a full rebuild keeps them in sync.
  rebuild();
  emit bigPictureChanged();
}

QVariantList LibraryModel::hiddenItems() const { return hiddenEntries_; }

QString LibraryModel::hideItems(const QStringList& ids) {
  if (!repo_) return notOpen();
  QStringList eligible;
  for (const QString& id : ids) {
    const rancha::Item* item = find(id.toStdString());
    if (!item || item->kind != rancha::ItemKind::Launchable || !item->target || item->target->empty() ||
        rancha::isProtectedSection(item->id, item->parentId))
      continue;
    if (runningIds_.contains(QString::fromStdString(item->id)))
      return QStringLiteral("Close “%1” before hiding it.").arg(QString::fromStdString(item->name));
    if (!eligible.contains(QString::fromStdString(item->id))) eligible.append(QString::fromStdString(item->id));
  }
  if (eligible.isEmpty()) return QStringLiteral("Only games and apps can be hidden.");
  const QSet<QString> oldKeys = hiddenKeys_;
  const QVariantList oldEntries = hiddenEntries_;
  QStringList hiddenNames;
  for (const QString& id : eligible) {
    const rancha::Item* item = find(id.toStdString());
    if (!item || !item->target) continue;
    const QString key = QString::fromStdString(rancha::pathKey(*item->target));
    if (hiddenKeys_.contains(key)) continue;
    hiddenKeys_.insert(key);
    const StoreUiState state = storeStateFor(*item);
    QVariantMap entry;
    entry[QStringLiteral("key")] = key;
    entry[QStringLiteral("name")] = QString::fromStdString(item->name);
    entry[QStringLiteral("target")] = QString::fromStdString(*item->target);
    entry[QStringLiteral("store")] = state.store;
    QString cover = item->coverFile ? coverUrl(QString::fromStdString(*item->coverFile)) : state.cover;
    if (cover.isEmpty()) cover = AutoCoverProvider::urlFor(*item);
    entry[QStringLiteral("cover")] = cover;
    entry[QStringLiteral("itemId")] = QString::fromStdString(item->id);
    hiddenEntries_.append(entry);
    hiddenNames << QString::fromStdString(item->name);
  }
  if (hiddenNames.isEmpty()) return {};
  QString error;
  if (!saveHidden(&error)) {
    hiddenKeys_ = oldKeys;
    hiddenEntries_ = oldEntries;
    return QStringLiteral("Could not save the hidden games list: %1").arg(error);
  }
  bool selectionTouched = false;
  for (const QString& id : eligible) {
    if (selection_.ids.erase(id.toStdString()) > 0) selectionTouched = true;
    if (selection_.anchor && *selection_.anchor == id.toStdString()) selection_.anchor.reset();
  }
  refresh();
  if (selectionTouched) emit selectionChanged();
  emit hiddenChanged();
  setStatus(hiddenNames.size() == 1 ? QStringLiteral("Hid “%1”.").arg(hiddenNames.front())
                                    : plural(static_cast<int>(hiddenNames.size()), "hidden item", "hidden items"));
  return {};
}

QString LibraryModel::unhideItems(const QStringList& keys) {
  if (!repo_) return notOpen();
  QSet<QString> wanted;
  for (const QString& key : keys) wanted.insert(key);
  if (wanted.isEmpty()) return {};
  const QSet<QString> oldKeys = hiddenKeys_;
  const QVariantList oldEntries = hiddenEntries_;
  QVariantList kept;
  QStringList removedKeys;
  QStringList names;
  for (const QVariant& value : hiddenEntries_) {
    const QVariantMap entry = value.toMap();
    const QString key = entry.value(QStringLiteral("key")).toString();
    if (wanted.contains(key)) {
      removedKeys << key;
      names << entry.value(QStringLiteral("name")).toString();
    } else {
      kept << value;
    }
  }
  if (removedKeys.isEmpty()) return {};
  hiddenEntries_ = kept;
  for (const QString& key : removedKeys) hiddenKeys_.remove(key);
  QString error;
  if (!saveHidden(&error)) {
    hiddenKeys_ = oldKeys;
    hiddenEntries_ = oldEntries;
    return QStringLiteral("Could not save the hidden games list: %1").arg(error);
  }
  refresh();
  emit hiddenChanged();
  setStatus(names.size() == 1 ? QStringLiteral("Shown “%1” again.").arg(names.front())
                             : plural(static_cast<int>(names.size()), "hidden item", "hidden items") +
                                   QStringLiteral(" shown again."));
  return {};
}

QString LibraryModel::deleteItems(const QStringList& ids) {
  return removeItems(ids);
}

bool LibraryModel::canReorder() const {
  return repo_ && viewType_ == rancha::ViewType::Folder && sort_ == rancha::SortMode::Custom && !flat_ && !grouped_;
}

void LibraryModel::reorder(const QString& id, bool later) {
  if (!canReorder()) return;
  try {
    repo_->moveWithinFolder(id.toStdString(), later ? rancha::ReorderDirection::Later : rancha::ReorderDirection::Earlier);
  } catch (const std::exception& error) {
    setStatus(QString::fromUtf8(error.what()));
    return;
  }
  refresh();
  const int row = rowOf(id);
  if (row >= 0) emit revealRow(row);
}

QStringList LibraryModel::dragGroup(const QString& pressedId) const {
  const QStringList selected = selectedIds();
  if (selected.size() > 1 && selected.contains(pressedId)) return selected;
  return {pressedId};
}

void LibraryModel::placeItems(const QStringList& ids, int row, bool after) {
  if (!canReorder() || ids.isEmpty() || !repo_) return;
  std::unordered_set<std::string> group;
  for (const auto& id : ids) group.insert(id.toStdString());
  // The first shown item from the drop spot on that is not travelling: the block goes right before it (none = last).
  std::optional<std::string> before;
  const int count = rowCount(QModelIndex());
  for (int r = std::max(0, after ? row + 1 : row); r < count; ++r) {
    const std::string id = itemAt(r).value(QStringLiteral("id")).toString().toStdString();
    if (!group.count(id)) {
      before = id;
      break;
    }
  }
  try {
    if (repo_->placeMany(toStd(ids), before) == 0) return;  // the order did not change
  } catch (const std::exception& error) {
    setStatus(QString::fromUtf8(error.what()));
    return;
  }
  refresh();
  const int shown = rowOf(ids.first());
  if (shown >= 0) emit revealRow(shown);
}

// A shortcut points at an original item; metadata changes made on the shortcut must land on the original.
void LibraryModel::setDone(const QStringList& ids, bool value) {
  if (!repo_) return setStatus(notOpen());
  try {
    std::vector<std::string> targets;
    std::unordered_set<std::string> seen;
    for (const QString& qid : ids) {
      const rancha::Item* item = find(qid.toStdString());
      if (!item) continue;
      if (item->shortcutOf) item = shortcutSource(*item);
      if (!item) continue;
      if (seen.insert(item->id).second) targets.push_back(item->id);
    }
    repo_->setDoneMany(targets, value);
  } catch (const std::exception& error) {
    return setStatus(QString::fromUtf8(error.what()));
  }
  refresh();
}

void LibraryModel::setFavorites(const QStringList& ids, bool value) {
  if (!repo_) return setStatus(notOpen());
  try {
    std::vector<std::string> targets;
    std::unordered_set<std::string> seen;
    for (const QString& qid : ids) {
      const rancha::Item* item = find(qid.toStdString());
      if (!item) continue;
      if (item->shortcutOf) item = shortcutSource(*item);
      if (!item) continue;
      if (seen.insert(item->id).second) targets.push_back(item->id);
    }
    repo_->setFavoriteMany(targets, value);
  } catch (const std::exception& error) {
    return setStatus(QString::fromUtf8(error.what()));
  }
  refresh();
}

QString LibraryModel::changeTag(const QStringList& ids, const QString& tag, bool add) {
  if (!repo_) return notOpen();
  const std::string text = tag.trimmed().toStdString();
  if (text.empty()) return QStringLiteral("Type a tag first.");
  try {
    std::vector<std::string> list;
    std::unordered_set<std::string> seen;
    for (const QString& qid : ids) {
      const rancha::Item* item = find(qid.toStdString());
      if (!item) continue;
      if (item->shortcutOf) item = shortcutSource(*item);
      if (!item) continue;
      if (seen.insert(item->id).second) list.push_back(item->id);
    }
    const int changed = add ? repo_->addTagMany(list, text) : repo_->removeTagMany(list, text);
    refresh();
    setStatus(add ? QStringLiteral("Tag “%1” added to %2.").arg(tag.trimmed(), plural(changed, "item", "items"))
                  : QStringLiteral("Tag “%1” removed from %2.").arg(tag.trimmed(), plural(changed, "item", "items")));
    return {};
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
}

QVariantList LibraryModel::tagsOf(const QStringList& ids) const {
  struct Entry {
    std::string tag;
    int count = 0;
  };
  std::map<std::string, Entry> byLower;
  int total = 0;
  for (const auto& id : ids) {
    const rancha::Item* item = find(id.toStdString());
    if (!item) continue;
    if (item->shortcutOf) item = shortcutSource(*item);
    if (!item) continue;
    ++total;
    std::unordered_set<std::string> once;
    for (const auto& tag : item->tags) {
      const std::string lower = rancha::lowerAscii(tag);
      if (!once.insert(lower).second) continue;
      auto& entry = byLower[lower];
      if (entry.tag.empty()) entry.tag = tag;
      ++entry.count;
    }
  }
  std::vector<Entry> entries;
  for (auto& [lower, entry] : byLower) entries.push_back(entry);
  std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.count > b.count; });
  QVariantList list;
  for (const auto& entry : entries)
    list.append(QVariantMap{{QStringLiteral("tag"), QString::fromStdString(entry.tag)},
                            {QStringLiteral("count"), entry.count},
                            {QStringLiteral("all"), entry.count == total}});
  return list;
}

// ---------------------------------------------------------------- pictures

QVariantMap LibraryModel::openPicture(const QUrl& url) {
  const QString path = localPath(url);
  if (path.isEmpty()) return failure(QStringLiteral("No picture was chosen."));
  QString error;
  const QImage image = readPicture(path, &error);
  if (image.isNull()) return failure(error);
  return {{QStringLiteral("ok"), true},
          {QStringLiteral("url"), QUrl::fromLocalFile(path).toString()},
          {QStringLiteral("width"), image.width()},
          {QStringLiteral("height"), image.height()}};
}

bool LibraryModel::clipboardHasPicture() const {
  const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
  if (!mime) return false;
  if (mime->hasImage()) return true;
  for (const auto& url : mime->urls())
    if (url.isLocalFile() && rancha::isPageImage(url.toLocalFile().toStdString())) return true;
  return false;
}

QVariantMap LibraryModel::pastePicture() {
  const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
  if (!mime) return failure(QStringLiteral("There is no picture on the clipboard."));
  if (!mime->hasImage()) {  // a copied picture file
    for (const auto& url : mime->urls())
      if (url.isLocalFile() && rancha::isPageImage(url.toLocalFile().toStdString())) return openPicture(url);
    return failure(QStringLiteral("There is no picture on the clipboard."));
  }
  const QImage image = qvariant_cast<QImage>(mime->imageData());
  if (image.isNull()) return failure(QStringLiteral("The picture on the clipboard could not be read."));
  const QString path =
      QDir::temp().filePath(QStringLiteral("rancha-paste-%1.png").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
  if (!image.save(path, "PNG")) return failure(QStringLiteral("The pasted picture could not be stored."));
  tempPictures_ << path;
  return openPicture(QUrl::fromLocalFile(path));
}

QVariantMap LibraryModel::cropStep(const QString& shape, double imageWidth, double imageHeight, const QVariantMap& view,
                                   const QString& op, double a, double b) const {
  namespace crop = rancha::crop;
  const crop::Size frame = frameOf(shape);
  const crop::Size image{std::max(1.0, imageWidth), std::max(1.0, imageHeight)};
  crop::View v = viewOf(view);
  if (op == QLatin1String("fill")) v = crop::fillView(image, frame);
  else if (op == QLatin1String("fit")) v = crop::fitView(image, frame);
  else if (op == QLatin1String("zoom")) v = crop::zoomTo(v, crop::fillScale(image, frame) * a, image, frame);
  else if (op == QLatin1String("wheel")) v = crop::zoomTo(v, v.scale * a, image, frame);
  else if (op == QLatin1String("pan")) v = crop::panBy(v, a, b, image, frame);
  else v = crop::clampView(v, image, frame);
  return {{QStringLiteral("scale"), v.scale},
          {QStringLiteral("offsetX"), v.offsetX},
          {QStringLiteral("offsetY"), v.offsetY},
          {QStringLiteral("zoom"), crop::zoomFactor(v, image, frame)},
          {QStringLiteral("minZoom"), crop::fitScale(image, frame) / crop::fillScale(image, frame)},
          {QStringLiteral("maxZoom"), crop::kMaxZoom},
          {QStringLiteral("frameWidth"), frame.width},
          {QStringLiteral("frameHeight"), frame.height}};
}

QVariantMap LibraryModel::saveCrop(const QUrl& source, const QString& shape, const QVariantMap& view) {
  namespace crop = rancha::crop;
  if (!covers_) return failure(notOpen());
  QString error;
  const QImage image = readPicture(localPath(source), &error);
  if (image.isNull()) return failure(error);
  const crop::Size frame = frameOf(shape);
  const crop::Size size{static_cast<double>(image.width()), static_cast<double>(image.height())};
  const double outputWidth = shape == QLatin1String("wallpaper") ? crop::kWallpaperOutputWidth : crop::kCoverOutputWidth;
  const crop::View v = crop::clampView(viewOf(view), size, frame);
  const crop::Rect r = crop::outputRect(v, size, frame, outputWidth);

  QImage canvas(r.canvasWidth, r.canvasHeight, QImage::Format_RGB32);
  canvas.fill(Qt::black);  // bars around a picture that does not fill the frame
  {
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRectF(r.x, r.y, r.width, r.height), image);
  }
  QByteArray bytes;
  QBuffer buffer(&bytes);
  buffer.open(QIODevice::WriteOnly);
  if (!canvas.save(&buffer, "JPG", 90)) return failure(QStringLiteral("The picture could not be saved as JPEG."));
  try {
    const std::string file = covers_->add(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
    const QString name = QString::fromStdString(file);
    return {{QStringLiteral("ok"), true}, {QStringLiteral("file"), name}, {QStringLiteral("url"), coverUrl(name)}};
  } catch (const std::exception& e) {
    return failure(QString::fromUtf8(e.what()));
  }
}

// ---------------------------------------------------------------- folder tags and game group tags

namespace {

QString trimmedTagText(const QString& raw) {
  return raw.simplified().trimmed();
}

bool containsIgnoreCase(const QStringList& list, const QString& needle) {
  for (const QString& entry : list)
    if (entry.compare(needle, Qt::CaseInsensitive) == 0) return true;
  return false;
}

int indexIgnoreCase(const QStringList& list, const QString& needle) {
  for (int i = 0; i < list.size(); ++i)
    if (list.at(i).compare(needle, Qt::CaseInsensitive) == 0) return i;
  return -1;
}

bool isBuiltinGameLabel(const QString& label, const QStringList& stores) {
  if (label.compare(QLatin1String("Steam"), Qt::CaseInsensitive) == 0 ||
      label.compare(QLatin1String("Epic Games"), Qt::CaseInsensitive) == 0 ||
      label.compare(QLatin1String("Added manually"), Qt::CaseInsensitive) == 0)
    return true;
  return containsIgnoreCase(stores, label);
}

QString cleanFolderPath(const QString& path) {
  QString out = path;
  while (out.size() > 1 && (out.endsWith(QLatin1Char('/')) || out.endsWith(QLatin1Char('\\')))) out.chop(1);
  return out;
}

// A folder keeps its device/inode when it is renamed or moved on the same filesystem. Recording it lets a
// watched folder be found again after a rename (and Windows falls back to matching the files inside).
QString folderIdentity(const QString& path) {
#if !defined(Q_OS_WIN)
  struct stat info {};
  const QByteArray encoded = QFile::encodeName(path);
  if (encoded.isEmpty() || ::stat(encoded.constData(), &info) != 0) return {};
  return QStringLiteral("%1:%2").arg(static_cast<qulonglong>(info.st_dev)).arg(static_cast<qulonglong>(info.st_ino));
#else
  Q_UNUSED(path);
  return {};
#endif
}

QString relativePathInFolder(const QString& path, const QString& folder) {
  const QString p = QDir::fromNativeSeparators(QDir::cleanPath(path));
  const QString f = QDir::fromNativeSeparators(QDir::cleanPath(folder));
  if (p.size() <= f.size() + 1) return {};
  const Qt::CaseSensitivity cs = rancha::kWindowsPaths ? Qt::CaseInsensitive : Qt::CaseSensitive;
  if (p.left(f.size()).compare(f, cs) != 0 || p.at(f.size()) != QLatin1Char('/')) return {};
  return p.mid(f.size() + 1);
}

}  // namespace

void LibraryModel::loadFolderTags() {
  folderTagDefs_.clear();
  groupTagAssignments_.clear();
  gameTagOrder_.clear();
  try {
    QFile file(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().folderTags())));
    if (!file.exists()) return;
    if (!file.open(QIODevice::ReadOnly)) {
      qWarning("Could not read the folder tags: %s", qPrintable(file.errorString()));
      return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return;
    const QJsonObject root = doc.object();
    const QJsonObject tags = root.value(QStringLiteral("tags")).toObject();
    for (auto it = tags.constBegin(); it != tags.constEnd(); ++it) {
      QStringList list;
      for (const QJsonValue& value : it.value().toArray()) {
        const QString tag = trimmedTagText(value.toString());
        if (!tag.isEmpty() && !containsIgnoreCase(list, tag)) list << tag;
      }
      if (!it.key().isEmpty() && !list.isEmpty()) folderTagDefs_.insert(it.key(), list);
    }
    const QJsonObject assignments = root.value(QStringLiteral("assignments")).toObject();
    for (auto it = assignments.constBegin(); it != assignments.constEnd(); ++it) {
      const QString tag = trimmedTagText(it.value().toString());
      if (!it.key().isEmpty() && !tag.isEmpty()) groupTagAssignments_.insert(it.key(), tag);
    }
    for (const QJsonValue& value : root.value(QStringLiteral("gameOrder")).toArray()) {
      const QString tag = trimmedTagText(value.toString());
      if (!tag.isEmpty() && !containsIgnoreCase(gameTagOrder_, tag)) gameTagOrder_ << tag;
    }
  } catch (const std::exception& error) {
    qWarning("Could not read the folder tags: %s", error.what());
  }
}

bool LibraryModel::saveFolderTags(QString* error) {
  try {
    QJsonObject tags;
    for (auto it = folderTagDefs_.constBegin(); it != folderTagDefs_.constEnd(); ++it) {
      QJsonArray list;
      for (const QString& tag : it.value()) list.append(tag);
      tags.insert(it.key(), list);
    }
    QJsonObject assignments;
    for (auto it = groupTagAssignments_.constBegin(); it != groupTagAssignments_.constEnd(); ++it)
      assignments.insert(it.key(), it.value());
    QJsonArray order;
    for (const QString& tag : gameTagOrder_) order.append(tag);
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("tags")] = tags;
    root[QStringLiteral("assignments")] = assignments;
    root[QStringLiteral("gameOrder")] = order;
    const QString path = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().folderTags()));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
      if (error) *error = file.errorString();
      return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
      if (error) *error = file.errorString();
      return false;
    }
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = QString::fromUtf8(exception.what());
    return false;
  }
}

QStringList LibraryModel::orderedGameTags() const {
  static const QString kManual = QStringLiteral("Added manually");
  const QStringList custom = folderTagDefs_.value(QStringLiteral("games"));
  const QStringList stores = availableStores();
  QStringList valid;
  auto addToValid = [&](const QString& label) {
    if (!label.isEmpty() && !containsIgnoreCase(valid, label)) valid << label;
  };
  addToValid(QStringLiteral("Epic Games"));
  addToValid(QStringLiteral("Steam"));
  for (const QString& store : stores) addToValid(store);
  for (const QString& tag : custom) addToValid(tag);
  addToValid(kManual);

  QStringList result;
  auto addResult = [&](const QString& label) {
    const int at = indexIgnoreCase(valid, label);
    if (at < 0) return;
    const QString canonical = valid.at(at);
    if (!containsIgnoreCase(result, canonical)) result << canonical;
  };

  if (!gameTagOrder_.isEmpty()) {
    for (const QString& label : gameTagOrder_) addResult(label);
  } else {
    // The old look: stores alphabetically (Epic Games, Steam, ...), games added by hand last.
    QStringList defaultOrder;
    for (const QString& label : valid) {
      if (label.compare(kManual, Qt::CaseInsensitive) == 0) continue;
      defaultOrder << label;
    }
    std::sort(defaultOrder.begin(), defaultOrder.end(), [](const QString& a, const QString& b) {
      return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    for (const QString& label : defaultOrder) addResult(label);
    addResult(kManual);
  }

  // The built-in labels always exist, even when no game uses them yet; custom tags and connected stores
  // also appear (before "Added manually" when they were not in the saved order).
  auto insertBeforeManual = [&](const QString& label) {
    if (containsIgnoreCase(result, label)) return;
    const int manualAt = indexIgnoreCase(result, kManual);
    if (manualAt >= 0) result.insert(manualAt, label);
    else result << label;
  };
  insertBeforeManual(QStringLiteral("Epic Games"));
  insertBeforeManual(QStringLiteral("Steam"));
  for (const QString& store : stores) insertBeforeManual(store);
  for (const QString& tag : custom) insertBeforeManual(tag);
  if (!containsIgnoreCase(result, kManual)) result << kManual;
  return result;
}

QString LibraryModel::canonicalFolderTag(const QString& folderId, const QString& tag) const {
  const QString wanted = trimmedTagText(tag);
  if (wanted.isEmpty()) return {};
  if (folderId == QLatin1String("games")) {
    const QStringList order = orderedGameTags();
    const int at = indexIgnoreCase(order, wanted);
    return at >= 0 ? order.at(at) : wanted;
  }
  const QStringList defs = folderTagDefs_.value(folderId);
  const int at = indexIgnoreCase(defs, wanted);
  return at >= 0 ? defs.at(at) : wanted;
}

QString LibraryModel::folderTagFolderFor(const rancha::Item& item) const {
  if (item.kind == rancha::ItemKind::Collection) return {};
  const auto section = rancha::topSectionOf(items_, byId_, item.parentId);
  if (!section) return {};
  const std::string& sectionId = items_[*section].id;
  if (item.kind == rancha::ItemKind::Launchable && sectionId == "games") return QStringLiteral("games");
  if ((item.kind == rancha::ItemKind::Video || item.kind == rancha::ItemKind::Readable) &&
      (sectionId == "video" || sectionId == "reading")) {
    if (!item.parentId) return {};
    return QString::fromStdString(*item.parentId);
  }
  return {};
}

QString LibraryModel::gameGroupTagFor(const rancha::Item& item) const {
  const QString assigned = groupTagAssignments_.value(QString::fromStdString(item.id));
  if (assigned.isEmpty()) return {};
  return canonicalFolderTag(QStringLiteral("games"), assigned);
}

QString LibraryModel::gameGroupLabelFor(const rancha::Item& item) const {
  if (item.kind != rancha::ItemKind::Launchable) return {};
  const QString assigned = groupTagAssignments_.value(QString::fromStdString(item.id));
  if (!assigned.isEmpty()) return canonicalFolderTag(QStringLiteral("games"), assigned);
  const QString store = storeStateFor(item).store.trimmed();
  if (store.isEmpty()) return QStringLiteral("Added manually");
  if (store.compare(QLatin1String("Steam"), Qt::CaseInsensitive) == 0) return QStringLiteral("Steam");
  if (store.compare(QLatin1String("Epic Games"), Qt::CaseInsensitive) == 0) return QStringLiteral("Epic Games");
  return store;
}

QString LibraryModel::assignedGroupTag(const QString& itemId) const {
  return groupTagAssignments_.value(itemId);
}

QString LibraryModel::groupTagFolderFor(const QString& itemId) const {
  const rancha::Item* item = find(itemId.toStdString());
  if (!item) return {};
  return folderTagFolderFor(*item);
}

QVariantList LibraryModel::folderTagList(const QString& folderId) const {
  QVariantList list;
  if (folderId.isEmpty()) return list;
  if (folderId == QLatin1String("games")) {
    QHash<QString, int> counts;
    for (const rancha::Item& item : items_) {
      if (item.kind != rancha::ItemKind::Launchable) continue;
      const auto section = rancha::topSectionOf(items_, byId_, item.parentId);
      if (!section || items_[*section].id != "games") continue;
      const QString label = gameGroupLabelFor(item);
      if (label.isEmpty()) continue;
      counts[label.toLower()]++;
    }
    const QStringList order = orderedGameTags();
    const QStringList stores = availableStores();
    for (const QString& tag : order) {
      const bool builtin = isBuiltinGameLabel(tag, stores);
      list.append(QVariantMap{{QStringLiteral("tag"), tag},
                              {QStringLiteral("count"), counts.value(tag.toLower())},
                              {QStringLiteral("builtin"), builtin},
                              {QStringLiteral("canDelete"), !builtin}});
    }
    return list;
  }
  QStringList defs = folderTagDefs_.value(folderId);
  // Tags that only live in old assignments (hand-edited files) still show up, after the defined ones.
  for (auto it = groupTagAssignments_.constBegin(); it != groupTagAssignments_.constEnd(); ++it) {
    const auto item = byId_.find(it.key().toStdString());
    if (item == byId_.end()) continue;
    if (folderTagFolderFor(items_[item->second]) != folderId) continue;
    if (!containsIgnoreCase(defs, it.value())) defs << it.value();
  }
  QHash<QString, int> counts;
  for (const rancha::Item& item : items_) {
    if (!item.parentId || QString::fromStdString(*item.parentId) != folderId) continue;
    if (item.kind == rancha::ItemKind::Collection) continue;
    const QString assigned = groupTagAssignments_.value(QString::fromStdString(item.id));
    if (!assigned.isEmpty()) counts[assigned.toLower()]++;
  }
  for (const QString& tag : defs) {
    list.append(QVariantMap{{QStringLiteral("tag"), tag},
                            {QStringLiteral("count"), counts.value(tag.toLower())},
                            {QStringLiteral("builtin"), false},
                            {QStringLiteral("canDelete"), true}});
  }
  return list;
}

QString LibraryModel::addFolderTag(const QString& folderId, const QString& tag) {
  const QString clean = trimmedTagText(tag);
  if (folderId.isEmpty()) return QStringLiteral("Open a folder first.");
  if (clean.isEmpty()) return QStringLiteral("Type a tag first.");
  if (clean.size() > 60) return QStringLiteral("That tag is too long.");
  if (folderId == QLatin1String("games")) {
    const QStringList order = orderedGameTags();
    if (containsIgnoreCase(order, clean)) return QStringLiteral("That tag already exists.");
    QStringList custom = folderTagDefs_.value(QStringLiteral("games"));
    custom << clean;
    folderTagDefs_.insert(QStringLiteral("games"), custom);
    QStringList next = order;
    const int manualAt = indexIgnoreCase(next, QStringLiteral("Added manually"));
    if (manualAt >= 0) next.insert(manualAt, clean);
    else next << clean;
    gameTagOrder_ = next;
  } else {
    QStringList defs = folderTagDefs_.value(folderId);
    if (containsIgnoreCase(defs, clean)) return QStringLiteral("That tag already exists.");
    defs << clean;
    folderTagDefs_.insert(folderId, defs);
  }
  QString error;
  if (!saveFolderTags(&error)) return QStringLiteral("Could not save the tags: %1").arg(error);
  emit folderTagsChanged();
  rebuild();
  return {};
}

QString LibraryModel::removeFolderTag(const QString& folderId, const QString& tag) {
  const QString clean = trimmedTagText(tag);
  if (clean.isEmpty()) return {};
  if (folderId == QLatin1String("games")) {
    const QStringList stores = availableStores();
    const bool builtin = isBuiltinGameLabel(clean, stores);
    if (builtin) return QStringLiteral("This tag always exists and cannot be deleted.");
    QStringList custom = folderTagDefs_.value(QStringLiteral("games"));
    const int at = indexIgnoreCase(custom, clean);
    if (at < 0) return QStringLiteral("That tag no longer exists.");
    const QString label = custom.takeAt(at);
    folderTagDefs_.insert(QStringLiteral("games"), custom);
    const int orderAt = indexIgnoreCase(gameTagOrder_, label);
    if (orderAt >= 0) gameTagOrder_.removeAt(orderAt);
    for (auto it = groupTagAssignments_.begin(); it != groupTagAssignments_.end();) {
      bool matches = it.value().compare(label, Qt::CaseInsensitive) == 0;
      if (matches) {
        const auto item = byId_.find(it.key().toStdString());
        matches = item != byId_.end() && folderTagFolderFor(items_[item->second]) == QLatin1String("games");
      }
      if (matches) it = groupTagAssignments_.erase(it);
      else ++it;
    }
  } else {
    QStringList defs = folderTagDefs_.value(folderId);
    const int at = indexIgnoreCase(defs, clean);
    if (at < 0) return QStringLiteral("That tag no longer exists.");
    const QString label = defs.takeAt(at);
    if (defs.isEmpty()) folderTagDefs_.remove(folderId);
    else folderTagDefs_.insert(folderId, defs);
    for (auto it = groupTagAssignments_.begin(); it != groupTagAssignments_.end();) {
      bool matches = it.value().compare(label, Qt::CaseInsensitive) == 0;
      if (matches) {
        const auto item = byId_.find(it.key().toStdString());
        matches = item != byId_.end() && folderTagFolderFor(items_[item->second]) == folderId;
      }
      if (matches) it = groupTagAssignments_.erase(it);
      else ++it;
    }
  }
  QString error;
  if (!saveFolderTags(&error)) return QStringLiteral("Could not save the tags: %1").arg(error);
  emit folderTagsChanged();
  rebuild();
  return {};
}

QString LibraryModel::moveFolderTag(const QString& folderId, const QString& tag, int delta) {
  if (delta == 0) return {};
  const QString clean = trimmedTagText(tag);
  auto swapIn = [&](QStringList& list) -> bool {
    const int at = indexIgnoreCase(list, clean);
    if (at < 0) return false;
    const int to = at + (delta > 0 ? 1 : -1);
    if (to < 0 || to >= list.size()) return false;
    list.swapItemsAt(at, to);
    return true;
  };
  bool moved = false;
  if (folderId == QLatin1String("games")) {
    QStringList order = orderedGameTags();
    moved = swapIn(order);
    if (!moved) return {};
    gameTagOrder_ = order;
  } else {
    QStringList defs = folderTagDefs_.value(folderId);
    moved = swapIn(defs);
    if (!moved) return {};
    folderTagDefs_.insert(folderId, defs);
  }
  QString error;
  if (!saveFolderTags(&error)) return QStringLiteral("Could not save the tags: %1").arg(error);
  emit folderTagsChanged();
  rebuild();
  return {};
}

QString LibraryModel::assignGroupTag(const QStringList& ids, const QString& tag) {
  const QString clean = trimmedTagText(tag);
  bool changed = false;
  int touched = 0;
  for (const QString& id : ids) {
    const rancha::Item* item = find(id.toStdString());
    if (!item) continue;
    const QString folder = folderTagFolderFor(*item);
    if (folder.isEmpty()) continue;
    ++touched;
    if (clean.isEmpty()) {
      if (groupTagAssignments_.remove(id)) changed = true;
      continue;
    }
    QString canonical;
    if (folder == QLatin1String("games")) {
      QStringList order = orderedGameTags();
      const int at = indexIgnoreCase(order, clean);
      if (at >= 0) canonical = order.at(at);
      else {
        canonical = clean;
        QStringList custom = folderTagDefs_.value(QStringLiteral("games"));
        custom << canonical;
        folderTagDefs_.insert(QStringLiteral("games"), custom);
        const int manualAt = indexIgnoreCase(order, QStringLiteral("Added manually"));
        if (manualAt >= 0) order.insert(manualAt, canonical);
        else order << canonical;
        gameTagOrder_ = order;
      }
    } else {
      QStringList defs = folderTagDefs_.value(folder);
      const int at = indexIgnoreCase(defs, clean);
      if (at >= 0) canonical = defs.at(at);
      else {
        canonical = clean;
        defs << canonical;
        folderTagDefs_.insert(folder, defs);
      }
    }
    if (groupTagAssignments_.value(id) != canonical) {
      groupTagAssignments_.insert(id, canonical);
      changed = true;
    }
  }
  if (touched == 0) return QStringLiteral("Tags can be set on videos, reading items and games in their folders.");
  if (!changed) return {};
  QString error;
  if (!saveFolderTags(&error)) return QStringLiteral("Could not save the tags: %1").arg(error);
  emit folderTagsChanged();
  rebuild();
  return {};
}

// ---------------------------------------------------------------- imported folder sync

namespace {

bool syncAllowsKind(rancha::ScanContent content, rancha::ItemKind kind) {
  if (kind == rancha::ItemKind::Collection) return false;
  switch (content) {
    case rancha::ScanContent::Games:
    case rancha::ScanContent::All: return true;
    case rancha::ScanContent::Roms: return kind == rancha::ItemKind::Launchable;
    case rancha::ScanContent::Videos: return kind == rancha::ItemKind::Video;
    case rancha::ScanContent::Comics: return kind == rancha::ItemKind::Readable;
    case rancha::ScanContent::Music: return kind == rancha::ItemKind::Audio;
  }
  return false;
}

QString defaultSectionForContent(rancha::ScanContent content) {
  switch (content) {
    case rancha::ScanContent::Games:
    case rancha::ScanContent::Roms: return QStringLiteral("games");
    case rancha::ScanContent::Videos: return QStringLiteral("video");
    case rancha::ScanContent::Comics: return QStringLiteral("reading");
    case rancha::ScanContent::Music: return QStringLiteral("music");
    case rancha::ScanContent::All: break;
  }
  return {};
}

}  // namespace

void LibraryModel::rememberImportedFolder(const FolderImport::ImportSource& input,
                                          const std::optional<std::string>& parentId,
                                          const std::unordered_set<std::string>& beforeChildren) {
  SyncSource source;
  source.root = cleanFolderPath(QString::fromStdString(input.rootPath));
  if (source.root.isEmpty()) return;
  source.rootId = folderIdentity(source.root);
  source.content = QString::fromLatin1(rancha::toString(input.content));
  source.parentId = parentId ? QString::fromStdString(*parentId) : QString();
  // A watched folder always keeps its whole tree in step (subfolders are checked too).
  source.subfolders = true;
  source.allPrograms = input.allPrograms;
  source.gameFolders = input.gameFolders;
  source.layout = input.layout == rancha::scan::Layout::Flat ? QStringLiteral("flat") : QStringLiteral("tree");
  source.wrap = input.wrap;
  source.wrapName = QString::fromStdString(input.wrapName);
  source.emulator = QString::fromStdString(input.emulator);
  source.volumeId = QString::fromStdString(rancha::volumeIdentityUtf8(source.root.toStdString()));
  source.managed = false;
  // The one new collection made at the top of the import (the wrap folder, or the only new top folder).
  QStringList newCollections;
  for (const rancha::Item& item : items_) {
    if (item.kind == rancha::ItemKind::Collection && item.parentId == parentId && !beforeChildren.count(item.id))
      newCollections << QString::fromStdString(item.id);
  }
  if (newCollections.size() == 1) source.collectionId = newCollections.first();

  bool replaced = false;
  for (SyncSource& old : syncSources_) {
    if (old.root == source.root && old.content == source.content) {
      if (source.collectionId.isEmpty()) source.collectionId = old.collectionId;
      if (source.ignorePatterns.isEmpty()) source.ignorePatterns = old.ignorePatterns;
      old = source;
      replaced = true;
      break;
    }
  }
  if (!replaced) syncSources_.append(source);
  QString error;
  if (!saveSyncSources(&error)) qWarning("Could not save the watched folders: %s", qPrintable(error));
  refreshFolderWatch();
}

void LibraryModel::loadSyncSources() {
  syncSources_.clear();
  try {
    QFile file(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().folderSync())));
    if (file.exists()) {
      if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Could not read the watched folders: %s", qPrintable(file.errorString()));
      } else {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (doc.isObject()) {
          for (const QJsonValue& value : doc.object().value(QStringLiteral("sources")).toArray()) {
            const QJsonObject map = value.toObject();
            SyncSource source;
            source.root = cleanFolderPath(map.value(QStringLiteral("root")).toString());
            if (source.root.isEmpty()) continue;
            source.rootId = map.value(QStringLiteral("rootId")).toString();
            if (source.rootId.isEmpty()) source.rootId = folderIdentity(source.root);
            source.content = map.value(QStringLiteral("content")).toString(QStringLiteral("all"));
            source.parentId = map.value(QStringLiteral("parentId")).toString();
            source.collectionId = map.value(QStringLiteral("collectionId")).toString();
            source.subfolders = true;  // watched folders always include their subfolders
            source.allPrograms = map.value(QStringLiteral("allPrograms")).toBool(false);
            source.gameFolders = map.value(QStringLiteral("gameFolders")).toBool(false);
            source.layout = map.value(QStringLiteral("layout")).toString(QStringLiteral("tree"));
            source.wrap = map.value(QStringLiteral("wrap")).toBool(false);
            source.wrapName = map.value(QStringLiteral("wrapName")).toString();
            source.emulator = map.value(QStringLiteral("emulator")).toString();
            source.volumeId = map.value(QStringLiteral("volumeId")).toString();
            // Old files have no "managed" flag: sources inside ~/Rancha were made by Rancha for manual files,
            // every other source was imported by the user with "Add a folder".
            source.managed = map.contains(QStringLiteral("managed"))
                ? map.value(QStringLiteral("managed")).toBool(false)
                : (pathUnderForCompare(source.root, managedRootPath()) ||
                   samePathForCompare(source.root, managedRootPath()));
            if (source.volumeId.isEmpty() && QDir(source.root).exists())
              source.volumeId = QString::fromStdString(rancha::volumeIdentityUtf8(source.root.toStdString()));
            for (const QJsonValue& pattern : map.value(QStringLiteral("ignorePatterns")).toArray())
              if (!pattern.toString().trimmed().isEmpty()) source.ignorePatterns << pattern.toString().trimmed();
            bool duplicate = false;
            for (const SyncSource& old : syncSources_) {
              if (old.root == source.root && old.content == source.content) { duplicate = true; break; }
            }
            if (!duplicate) syncSources_.append(source);
          }
        }
      }
    }
  } catch (const std::exception& error) {
    qWarning("Could not read the watched folders: %s", error.what());
    syncSources_.clear();
  }
  refreshFolderWatch();
}

bool LibraryModel::saveSyncSources(QString* error) {
  try {
    QJsonArray list;
    for (const SyncSource& source : syncSources_) {
      QJsonObject map;
      map[QStringLiteral("root")] = source.root;
      map[QStringLiteral("rootId")] = source.rootId;
      map[QStringLiteral("content")] = source.content;
      map[QStringLiteral("parentId")] = source.parentId;
      map[QStringLiteral("collectionId")] = source.collectionId;
      map[QStringLiteral("subfolders")] = source.subfolders;
      map[QStringLiteral("allPrograms")] = source.allPrograms;
      map[QStringLiteral("gameFolders")] = source.gameFolders;
      map[QStringLiteral("layout")] = source.layout;
      map[QStringLiteral("wrap")] = source.wrap;
      map[QStringLiteral("wrapName")] = source.wrapName;
      map[QStringLiteral("emulator")] = source.emulator;
      map[QStringLiteral("volumeId")] = source.volumeId;
      map[QStringLiteral("managed")] = source.managed;
      QJsonArray patterns;
      for (const QString& pattern : source.ignorePatterns) patterns.append(pattern);
      map[QStringLiteral("ignorePatterns")] = patterns;
      list.append(map);
    }
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("sources")] = list;
    const QString path = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().folderSync()));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
      if (error) *error = file.errorString();
      return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
      if (error) *error = file.errorString();
      return false;
    }
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = QString::fromUtf8(exception.what());
    return false;
  }
}

void LibraryModel::refreshFolderWatch() {
  if (!syncWatcher_) return;
  const QStringList old = syncWatcher_->directories();
  if (!old.isEmpty()) syncWatcher_->removePaths(old);
  syncDirRoots_.clear();
  QStringList dirs;
  constexpr int kMaxDirs = 4000;
  for (const SyncSource& source : syncSources_) {
    const QString clean = cleanFolderPath(source.root);
    if (clean.isEmpty()) continue;
    auto addDir = [&](const QString& dir) {
      if (dirs.size() >= kMaxDirs) return;
      const QString key = QDir::cleanPath(dir);
      if (!QDir(key).exists()) return;
      auto found = syncDirRoots_.find(key);
      if (found == syncDirRoots_.end()) found = syncDirRoots_.insert(key, QStringList{});
      if (!found->contains(source.root)) found->append(source.root);
      if (!dirs.contains(key)) dirs << key;
    };
    // Watch the parent too: a renamed/deleted root changes its parent, and when the old path is gone this
    // is the event that makes us look for the folder under its new name.
    const QString parent = QFileInfo(clean).absolutePath();
    if (!parent.isEmpty() && parent != clean) addDir(parent);
    if (!QDir(clean).exists()) continue;
    addDir(clean);
    // Watched folders always recurse, so a new or renamed subfolder is picked up as well.
    QDirIterator it(clean, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && dirs.size() < kMaxDirs) addDir(it.next());
  }
  if (!dirs.isEmpty()) syncWatcher_->addPaths(dirs);
}

void LibraryModel::queueSyncRoots(const QStringList& roots) {
  if (roots.isEmpty()) return;
  for (const QString& root : roots) syncPendingRoots_.insert(cleanFolderPath(root));
  if (!syncRunning_ && syncTimer_) syncTimer_->start();
}

void LibraryModel::rescanAddedFolders() {
  if (!repo_ || syncSources_.isEmpty()) return;
  QStringList roots;
  for (const SyncSource& source : syncSources_) roots << source.root;
  for (const QString& root : roots) syncPendingRoots_.insert(cleanFolderPath(root));
  if (syncTimer_) syncTimer_->stop();
  runPendingSync();
}

QString LibraryModel::findRelocatedRoot(const SyncSource& source) const {
  const QString oldRoot = cleanFolderPath(source.root);
  if (oldRoot.isEmpty()) return {};
  const QFileInfo oldInfo(oldRoot);
  const QString parentPath = oldInfo.absolutePath();
  if (parentPath.isEmpty() || !QDir(parentPath).exists()) return {};
  QStringList candidates;
  const QFileInfoList siblings =
      QDir(parentPath).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
  for (const QFileInfo& entry : siblings) {
    const QString path = cleanFolderPath(entry.absoluteFilePath());
    if (path == oldRoot) continue;
    candidates << path;
  }
  if (candidates.isEmpty()) return {};
  // A rename on the same filesystem keeps the inode: this is exact and works even for an empty folder.
  if (!source.rootId.isEmpty()) {
    for (const QString& candidate : candidates) {
      if (folderIdentity(candidate) == source.rootId) return candidate;
    }
  }
  // Fallback (Windows, or a move across filesystems): find the sibling that holds the same library files.
  if (!repo_) return {};
  struct Leaf {
    QString relative;
  };
  std::vector<Leaf> leaves;
  try {
    for (const rancha::Item& item : repo_->listItems()) {
      if (!item.target || item.target->empty()) continue;
      const QString relative = relativePathInFolder(QString::fromStdString(*item.target), oldRoot);
      if (!relative.isEmpty()) leaves.push_back({relative});
    }
  } catch (const std::exception&) {
    return {};
  }
  if (leaves.empty()) return {};
  QString best;
  int bestMatched = 0;
  const int need = std::max(1, (static_cast<int>(leaves.size()) + 1) / 2);
  for (const QString& candidate : candidates) {
    int matched = 0;
    for (const Leaf& leaf : leaves) {
      if (QFileInfo::exists(candidate + QLatin1Char('/') + leaf.relative)) ++matched;
    }
    if (matched > bestMatched) {
      bestMatched = matched;
      best = candidate;
    }
  }
  return bestMatched >= need ? best : QString();
}

bool LibraryModel::relocateSyncSource(int sourceIndex, const QString& newRootRaw) {
  if (!repo_ || sourceIndex < 0 || sourceIndex >= syncSources_.size()) return false;
  const QString oldRoot = cleanFolderPath(syncSources_[sourceIndex].root);
  const QString newRoot = cleanFolderPath(newRootRaw);
  if (oldRoot.isEmpty() || newRoot.isEmpty() || oldRoot == newRoot) return false;
  int changed = 0;
  try {
    const std::vector<rancha::Item> all = repo_->listItems();
    for (const rancha::Item& item : all) {
      if (item.kind == rancha::ItemKind::Collection || !item.target || item.target->empty()) continue;
      const QString relative = relativePathInFolder(QString::fromStdString(*item.target), oldRoot);
      if (relative.isEmpty()) continue;
      rancha::ItemPatch patch;
      patch.target = rancha::Nullable((newRoot + QLatin1Char('/') + relative).toStdString());
      repo_->updateItem(item.id, patch);
      ++changed;
    }
    // The wrapper collection created from the folder's name follows a rename of the root folder.
    SyncSource& source = syncSources_[sourceIndex];
    if (source.wrap && !source.collectionId.isEmpty()) {
      const QString oldName = QFileInfo(oldRoot).fileName();
      const QString newName = QFileInfo(newRoot).fileName();
      for (const rancha::Item& item : all) {
        if (item.id != source.collectionId.toStdString() || item.kind != rancha::ItemKind::Collection) continue;
        if (oldName.isEmpty() || newName.isEmpty()) break;
        if (QString::fromStdString(item.name).compare(oldName, Qt::CaseInsensitive) != 0) break;
        if (rancha::isProtectedSection(item.id, item.parentId)) break;
        rancha::ItemPatch patch;
        patch.name = newName.toStdString();
        repo_->updateItem(item.id, patch);
        ++changed;
        break;
      }
    }
  } catch (const std::exception& error) {
    qWarning("Could not follow a renamed watched folder: %s", error.what());
    return false;
  }
  SyncSource& source = syncSources_[sourceIndex];
  source.root = newRoot;
  source.rootId = folderIdentity(newRoot);
  source.subfolders = true;
  QString error;
  if (!saveSyncSources(&error)) qWarning("Could not save the watched folders: %s", qPrintable(error));
  if (changed > 0) refresh();
  qInfo("Watched folder %s was renamed to %s; updated %d library entries.", qPrintable(oldRoot), qPrintable(newRoot),
        changed);
  return true;
}

void LibraryModel::ensureManagedSource(const QString& root, const QString& parentId) {
  const QString clean = cleanFolderPath(root);
  if (clean.isEmpty()) return;
  for (SyncSource& source : syncSources_) {
    if (QDir::cleanPath(source.root).compare(clean, rancha::kWindowsPaths ? Qt::CaseInsensitive : Qt::CaseSensitive) == 0 &&
        source.content == QLatin1String("all")) {
      if (source.parentId.isEmpty()) source.parentId = parentId;
      QString error;
      if (!saveSyncSources(&error)) qWarning("Could not save the watched folders: %s", qPrintable(error));
      refreshFolderWatch();
      queueSyncRoots({clean});
      return;
    }
  }
  SyncSource source;
  source.root = clean;
  source.rootId = folderIdentity(clean);
  source.content = QStringLiteral("all");
  source.parentId = parentId;
  source.subfolders = true;
  source.layout = QStringLiteral("flat");
  source.wrap = false;
  source.volumeId = QString::fromStdString(rancha::volumeIdentityUtf8(clean.toStdString()));
  source.managed = true;
  syncSources_.append(source);
  QString error;
  if (!saveSyncSources(&error)) qWarning("Could not save the watched folders: %s", qPrintable(error));
  refreshFolderWatch();
  queueSyncRoots({clean});
}

void LibraryModel::runPendingSync() {
  if (syncRunning_ || fileBusy_ || syncPendingRoots_.isEmpty() || !repo_ || syncSources_.isEmpty()) return;
  const QStringList roots = syncPendingRoots_.values();
  syncPendingRoots_.clear();
  std::vector<SyncSource> sources;
  QStringList relocatedRoots;
  for (const QString& root : roots) {
    for (int i = 0; i < syncSources_.size(); ++i) {
      if (syncSources_[i].root != root) continue;
      const QString clean = cleanFolderPath(syncSources_[i].root);
      if (!clean.isEmpty() && !QDir(clean).exists()) {
        const QString moved = findRelocatedRoot(syncSources_[i]);
        if (!moved.isEmpty() && relocateSyncSource(i, moved)) {
          if (!relocatedRoots.contains(moved)) relocatedRoots << moved;
        }
      }
      SyncSource source = syncSources_[i];
      source.subfolders = true;
      sources.push_back(source);
    }
  }
  if (!relocatedRoots.isEmpty()) emit foldersSynced(relocatedRoots);
  if (sources.empty()) return;
  syncRunning_ = true;
  emit syncStatusChanged();
  const QString manifestsDir = QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root)));
  const int epoch = syncEpoch_;
  auto results = std::make_shared<std::vector<SyncScanResult>>();
  syncPool_.start([this, sources, results, manifestsDir, epoch] {
    for (const SyncSource& source : sources) {
      SyncScanResult result;
      result.source = source;
      result.epoch = epoch;
      try {
        const std::string rootPath = source.root.toStdString();
        const auto manifestPath = rancha::pathFromUtf8(
            (manifestsDir + QLatin1Char('/') +
             QString::fromStdString(rancha::files::manifestKey(rootPath, source.content.toStdString())) +
             QStringLiteral(".json"))
                .toStdString());
        result.manifest = rancha::files::loadManifest(manifestPath);
        std::error_code ec;
        if (!std::filesystem::is_directory(rancha::pathFromUtf8(rootPath), ec)) {
          result.missing = true;  // an unplugged drive or a removed folder keeps its items
          const auto parent = rancha::pathFromUtf8(rootPath).parent_path();
          QString parentVolume = QString::fromStdString(rancha::volumeIdentityUtf8(rancha::utf8Of(parent)));
          if (QString::fromStdString(rancha::volumeIdentityUtf8(rootPath)).isEmpty() && !source.volumeId.isEmpty() &&
              parentVolume != source.volumeId)
            result.unplugged = true;
          if (parentVolume.isEmpty() && !source.volumeId.isEmpty()) result.unplugged = true;
        } else {
          rancha::ScanOptions options;
          options.content = rancha::scanContentFromString(source.content.toStdString());
          options.subfolders = true;  // always check subfolders in a watched folder
          options.allPrograms = source.allPrograms;
          options.gameFolders = source.gameFolders;
          for (const QString& pattern : source.ignorePatterns) options.ignorePatterns.push_back(pattern.toStdString());
          options.dirCache = &result.manifest.dirCache;
          result.scan = rancha::scanFolder(rootPath, options);
          result.scanEntries = rancha::files::flattenScan(*result.scan);
          result.match = rancha::files::matchManifest(result.manifest, result.scanEntries, true);
          const std::string volume = rancha::volumeIdentityUtf8(rootPath);
          if (!volume.empty()) result.manifest.volumeId = volume;
        }
      } catch (const std::exception& error) {
        result.problem = QString::fromUtf8(error.what());
      }
      results->push_back(std::move(result));
    }
    QMetaObject::invokeMethod(
        this, [this, results] { finishFolderSync(results); }, Qt::QueuedConnection);
  });
}

void LibraryModel::finishFolderSync(const std::shared_ptr<std::vector<SyncScanResult>>& results) {
  syncRunning_ = false;
  if (!repo_ || fileBusy_) {
    emit syncStatusChanged();
    if (!fileBusy_ && !syncPendingRoots_.isEmpty() && syncTimer_) syncTimer_->start(300);
    return;
  }
  QStringList changedRoots;
  const std::int64_t now = rancha::files::nowMs();
  const QString manifestsDir = QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root)));
  for (SyncScanResult& result : *results) {
    if (result.epoch != syncEpoch_) continue;  // stale scan from before a file operation
    if (!result.problem.isEmpty()) {
      qWarning("Could not check the watched folder %s: %s", qPrintable(result.source.root), qPrintable(result.problem));
      addActivity(QStringLiteral("sync-error"), QStringLiteral("Could not check %1: %2").arg(result.source.root, result.problem));
      continue;
    }
    if (result.missing) {
      // Never delete anything for a disconnected drive or a temporarily missing folder: mark the state instead.
      const QString rootQ = cleanFolderPath(result.source.root);
      const std::string root = rootQ.toStdString();
      const QString state = result.unplugged ? QStringLiteral("unplugged") : QStringLiteral("missing");
      std::vector<rancha::FileRecordUpdate> updates;
      int stateChanges = 0;
      try {
        const auto all = repo_->listItems();
        for (const rancha::Item& item : all) {
          if (item.kind == rancha::ItemKind::Collection || !item.target || item.target->empty()) continue;
          if (!rancha::isUnderFolder(*item.target, root)) continue;
          if (item.fileState == state.toStdString()) continue;
          rancha::FileRecordUpdate update;
          update.id = item.id;
          update.fileState = state.toStdString();
          if (!item.missingSince || *item.missingSince <= 0) update.missingSince = item.missingSince.value_or(now);
          updates.push_back(update);
          ++stateChanges;
        }
        if (!updates.empty()) repo_->updateFileRecords(updates);
      } catch (const std::exception& error) {
        qWarning("Could not update missing states for %s: %s", qPrintable(result.source.root), error.what());
      }
      for (auto& entry : result.manifest.entries) {
        if (entry.state == "deleted") continue;
        entry.state = state.toStdString();
        if (entry.missingSince <= 0) entry.missingSince = now;
      }
      result.manifest.root = root;
      result.manifest.content = result.source.content.toStdString();
      result.manifest.updatedAt = now;
      const QString path = manifestsDir + QLatin1Char('/') +
                           QString::fromStdString(rancha::files::manifestKey(root, result.source.content.toStdString())) +
                           QStringLiteral(".json");
      std::string error;
      rancha::files::saveManifest(rancha::pathFromUtf8(path.toStdString()), result.manifest, &error);
      if (stateChanges > 0) {
        if (!changedRoots.contains(result.source.root)) changedRoots << result.source.root;
        addActivity(result.unplugged ? QStringLiteral("unplugged") : QStringLiteral("missing"),
                    result.unplugged
                        ? QStringLiteral("%1 is not connected; %2 kept in the library").arg(result.source.root).arg(plural(stateChanges, "item", "items"))
                        : QStringLiteral("%1 is missing; %2 kept in the library").arg(result.source.root).arg(plural(stateChanges, "item", "items")));
      }
      continue;
    }
    if (!result.scan) continue;
    if (applyFolderSync(result.source, *result.scan, result.scanEntries, result.manifest, result.match) &&
        !changedRoots.contains(result.source.root))
      changedRoots << result.source.root;
  }
  lastSyncText_ = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"));
  refreshFolderWatch();
  if (!changedRoots.isEmpty()) emit foldersSynced(changedRoots);
  emit syncStatusChanged();
  if (!syncPendingRoots_.isEmpty() && syncTimer_) syncTimer_->start(300);
}

bool LibraryModel::applyFolderSync(const SyncSource& source, const rancha::FolderScan& scan,
                                   const std::vector<rancha::files::ScanEntry>& scanEntries,
                                   rancha::files::SourceManifest& manifest,
                                   const rancha::files::ManifestMatch& match) {
  if (!repo_ || scan.truncated) return false;
  const QString rootQ = cleanFolderPath(source.root);
  const std::string root = rootQ.toStdString();
  if (root.empty()) return false;
  const rancha::ScanContent content = rancha::scanContentFromString(source.content.toStdString());
  const bool treeLayout = source.layout != QLatin1String("flat");
  const std::int64_t now = rancha::files::nowMs();
  const QString manifestsDir = QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root)));
  struct PendingImport {
    std::size_t scanIndex = 0;
    int nextIndex = 0;
    bool hasItem = false;
  };
  std::vector<rancha::FileRecordUpdate> updates;
  bool changed = false;

  // A fresh copy of the library, including items created below in this pass.
  std::vector<rancha::Item> working;
  std::unordered_map<std::string, std::size_t> indexById;
  try {
    working = repo_->listItems();
  } catch (const std::exception& error) {
    qWarning("Could not read the library during folder sync: %s", error.what());
    return false;
  }
  for (std::size_t i = 0; i < working.size(); ++i) indexById.emplace(working[i].id, i);
  auto findItem = [&](const std::string& id) -> const rancha::Item* {
    const auto found = indexById.find(id);
    return found == indexById.end() ? nullptr : &working[found->second];
  };
  auto addWorking = [&](const rancha::Item& item) {
    indexById[item.id] = working.size();
    working.push_back(item);
  };
  auto itemExists = [&](const std::string& id) { return indexById.count(id) > 0; };
  auto isCollectionItem = [&](const std::string& id) -> bool {
    const rancha::Item* item = findItem(id);
    return item && item->kind == rancha::ItemKind::Collection;
  };
  auto effectiveParent = [&](const std::string& id) -> bool {
    const rancha::Item* item = findItem(id);
    return item && !rancha::isProtectedSection(item->id, item->parentId);
  };

  // Existing library files under this source root: adopted on the first manifest pass and used for parent inference.
  std::unordered_map<std::string, std::string> pathItems;
  for (const rancha::Item& item : working) {
    if (item.kind == rancha::ItemKind::Collection || !item.target || item.target->empty()) continue;
    if (!rancha::isUnderFolder(*item.target, root)) continue;
    pathItems.emplace(rancha::pathKey(*item.target), item.id);
  }

  std::unordered_map<std::string, std::size_t> scanByRel;
  for (std::size_t i = 0; i < scanEntries.size(); ++i)
    scanByRel.emplace(rancha::pathKey(scanEntries[i].relativePath), i);

  std::vector<rancha::files::ManifestEntry> next;
  next.reserve(manifest.entries.size() + scanEntries.size());
  std::vector<int> nextForScan(scanEntries.size(), -1);
  std::vector<int> oldIndexForNext;
  std::vector<bool> scanConsumed(scanEntries.size(), false);
  std::unordered_set<std::string> claimed;
  std::vector<PendingImport> pendingFiles;  // (scan index, next index) needing a new library item
  int movedCount = 0, renamedCount = 0, missingCount = 0, duplicateCount = 0, newCount = 0, restoredCount = 0;

  auto copyScanFields = [](rancha::files::ManifestEntry& entry, const rancha::files::ScanEntry& se) {
    entry.relativePath = se.relativePath;
    entry.absolutePath = se.absolutePath;
    entry.kind = se.isDirectory ? "directory" : "file";
    entry.scanName = se.name;
    entry.info = se.info;
    if (se.isDirectory) {
      entry.info.exists = true;
      entry.info.isDirectory = true;
    } else {
      entry.info.isDirectory = false;
      if (!se.partialHash.empty()) entry.partialHash = se.partialHash;
    }
  };
  auto pushNext = [&](rancha::files::ManifestEntry entry, int oldIdx, int scanIdx) {
    const int index = static_cast<int>(next.size());
    next.push_back(std::move(entry));
    oldIndexForNext.push_back(oldIdx);
    if (scanIdx >= 0 && scanIdx < static_cast<int>(nextForScan.size())) nextForScan[static_cast<std::size_t>(scanIdx)] = index;
    return index;
  };

  // Deleted (removed from the library, file left on disk) markers keep the file out of new imports.
  for (std::size_t oi = 0; oi < manifest.entries.size(); ++oi) {
    rancha::files::ManifestEntry old = manifest.entries[oi];
    if (old.state == "deleted") {
      const auto foundScan = scanByRel.find(rancha::pathKey(old.relativePath));
      if (foundScan != scanByRel.end() && !scanConsumed[foundScan->second]) {
        copyScanFields(old, scanEntries[foundScan->second]);
        old.state = "deleted";
        old.itemId.clear();
        old.collectionId.clear();
        old.missingSince = 0;
        scanConsumed[foundScan->second] = true;
      }
      pushNext(std::move(old), static_cast<int>(oi), -1);
      continue;
    }
    if (old.state == "duplicate") {
      const auto foundScan = scanByRel.find(rancha::pathKey(old.relativePath));
      if (foundScan != scanByRel.end() && !scanConsumed[foundScan->second]) {
        copyScanFields(old, scanEntries[foundScan->second]);
        old.state = "duplicate";
        old.itemId.clear();
        scanConsumed[foundScan->second] = true;
        pushNext(std::move(old), static_cast<int>(oi), -1);
      } else {
        old.state = "missing";
        old.missingSince = old.missingSince > 0 ? old.missingSince : now;
        pushNext(std::move(old), static_cast<int>(oi), -1);
      }
      continue;
    }
    const auto matchedNew = match.oldToNew.size() > oi ? match.oldToNew[oi] : std::nullopt;
    if (!matchedNew || *matchedNew >= scanEntries.size()) {
      // The file is gone from the source, but the library entry is kept and marked missing (safe/recoverable).
      rancha::files::ManifestEntry e = old;
      e.state = "missing";
      if (e.missingSince <= 0) e.missingSince = now;
      if (old.kind != "directory" && !old.itemId.empty()) {
        const rancha::Item* item = findItem(old.itemId);
        if (item) {
          claimed.insert(old.itemId);
          if (item->fileState != "missing" && item->fileState != "unplugged") {
            rancha::FileRecordUpdate update;
            update.id = old.itemId;
            update.fileState = "missing";
            update.missingSince = now;
            updates.push_back(update);
            ++missingCount;
          }
        }
      }
      pushNext(std::move(e), static_cast<int>(oi), -1);
      continue;
    }
    const std::size_t ni = *matchedNew;
    const rancha::files::ScanEntry& se = scanEntries[ni];
    scanConsumed[ni] = true;
    rancha::files::ManifestEntry e = old;
    copyScanFields(e, se);
    e.state = "available";
    e.missingSince = 0;
    const bool wasMissing = old.state == "missing" || old.state == "unplugged";
    if (old.kind == "directory") {
      // Collection mapping is resolved in the directory pass below.
    } else {
      bool hasItem = !old.itemId.empty() && itemExists(old.itemId);
      if (!hasItem) {
        const auto existing = pathItems.find(rancha::pathKey(se.absolutePath));
        if (existing != pathItems.end() && !claimed.count(existing->second)) {
          // Adopt the library item already pointing at this new path (for example after a rename).
          e.itemId = existing->second;
          claimed.insert(existing->second);
          hasItem = true;
        }
      }
      if (hasItem) {
        claimed.insert(e.itemId);
        const int nextIndex = pushNext(e, static_cast<int>(oi), static_cast<int>(ni));
        pendingFiles.push_back({ni, nextIndex, true});  // existing item: update its record
      } else {
        e.itemId.clear();
        const int nextIndex = pushNext(e, static_cast<int>(oi), static_cast<int>(ni));
        pendingFiles.push_back({ni, nextIndex, false});  // item gone from DB: import again
      }
      (void)wasMissing;
      continue;
    }
    pushNext(std::move(e), static_cast<int>(oi), static_cast<int>(ni));
  }

  // Unmatched scan entries: adopt an existing item at the same path or import a new one.
  std::vector<int> pendingScanEntries;
  for (std::size_t ni = 0; ni < scanEntries.size(); ++ni) {
    if (scanConsumed[ni]) continue;
    const rancha::files::ScanEntry& se = scanEntries[ni];
    rancha::files::ManifestEntry e;
    copyScanFields(e, se);
    e.autoName = true;
    e.state = "available";
    e.missingSince = 0;
    e.itemId.clear();
    e.collectionId.clear();
    if (!se.isDirectory) {
      const auto existing = pathItems.find(rancha::pathKey(se.absolutePath));
      if (existing != pathItems.end() && !claimed.count(existing->second)) {
        e.itemId = existing->second;
        claimed.insert(existing->second);
        if (const rancha::Item* item = findItem(existing->second)) e.autoName = item->name == se.name;
        const int nextIndex = pushNext(std::move(e), -1, static_cast<int>(ni));
        pendingFiles.push_back({ni, nextIndex, true});
        continue;
      }
    }
    const int nextIndex = pushNext(std::move(e), -1, static_cast<int>(ni));
    pendingScanEntries.push_back(nextIndex);
  }

  // Where the import puts things (tree layout maps directories to collections, flat layout uses one folder).
  std::optional<std::string> importParent;
  if (!source.parentId.isEmpty()) {
    if (itemExists(source.parentId.toStdString())) importParent = source.parentId.toStdString();
    else {
      const QString fallback = defaultSectionForContent(content);
      if (!fallback.isEmpty() && itemExists(fallback.toStdString())) importParent = fallback.toStdString();
    }
  }
  auto findChildCollection = [&](const std::optional<std::string>& parent, const QString& name) -> std::optional<std::string> {
    if (name.trimmed().isEmpty()) return std::nullopt;
    for (const rancha::Item& item : working) {
      if (item.kind != rancha::ItemKind::Collection) continue;
      if (item.parentId != parent) continue;
      if (QString::fromStdString(item.name).compare(name, Qt::CaseInsensitive) == 0) return item.id;
    }
    return std::nullopt;
  };
  std::unordered_map<std::string, std::string> dirCollection;
  if (treeLayout) {
    // Infer the directory -> collection map from existing files' parent chains (works before the first manifest).
    for (const rancha::Item& item : working) {
      if (item.kind == rancha::ItemKind::Collection || !item.target || item.target->empty()) continue;
      if (!rancha::isUnderFolder(*item.target, root) || !item.parentId) continue;
      std::string rel = rancha::relativeToUtf8(*item.target, root);
      if (rel.empty()) continue;
      std::string dir;
      const auto slash = rel.rfind('/');
      if (slash != std::string::npos) dir = rel.substr(0, slash);
      std::optional<std::string> coll = item.parentId;
      for (int guard = 0; guard < 128 && coll && itemExists(*coll); ++guard) {
        dirCollection.emplace(rancha::pathKey(dir), *coll);
        if (dir.empty()) break;
        const auto up = dir.rfind('/');
        dir = up == std::string::npos ? std::string() : dir.substr(0, up);
        const rancha::Item* parent = findItem(*coll);
        if (!parent || !parent->parentId) {
          coll.reset();
          break;
        }
        coll = parent->parentId;
      }
    }
    // Existing manifest directory entries know their collection too.
    for (const rancha::files::ManifestEntry& entry : next) {
      if (entry.kind == "directory" && !entry.collectionId.empty() && itemExists(entry.collectionId))
        dirCollection.emplace(rancha::pathKey(entry.relativePath), entry.collectionId);
    }
  }
  auto findWrapper = [&]() -> std::optional<std::string> {
    if (!source.collectionId.isEmpty() && itemExists(source.collectionId.toStdString()))
      return source.collectionId.toStdString();
    if (treeLayout) {
      const auto found = dirCollection.find(rancha::pathKey(std::string()));
      if (found != dirCollection.end() && itemExists(found->second) && effectiveParent(found->second)) return found->second;
    }
    if (source.wrap) {
      const QString wrapName =
          source.wrapName.trimmed().isEmpty() ? QString::fromStdString(scan.rootName) : source.wrapName.trimmed();
      if (auto found = findChildCollection(importParent, wrapName)) return found;
    }
    return std::nullopt;
  };
  bool hasPendingFile = false;
  for (const auto& pending : pendingFiles) {
    const rancha::files::ScanEntry& se = scanEntries[pending.scanIndex];
    if (!pending.hasItem && !se.isDirectory) {
      hasPendingFile = true;
      break;
    }
  }
  for (const int index : pendingScanEntries) {
    if (next[static_cast<std::size_t>(index)].kind != "directory") {
      hasPendingFile = true;
      break;
    }
  }
  std::optional<std::string> rootTarget;
  bool wrapperMissing = false;
  const auto wrapper = findWrapper();
  if (treeLayout) {
    if (source.wrap) {
      if (wrapper) rootTarget = wrapper;
      else {
        wrapperMissing = true;
        rootTarget = importParent;
      }
    } else {
      rootTarget = importParent;
    }
  } else {
    if (wrapper) rootTarget = wrapper;
    else {
      for (const rancha::Item& item : working) {
        if (item.kind == rancha::ItemKind::Collection || !item.target || item.target->empty()) continue;
        if (!rancha::isUnderFolder(*item.target, root) || !item.parentId) continue;
        if (isCollectionItem(*item.parentId)) {
          rootTarget = *item.parentId;
          break;
        }
      }
      if (!rootTarget) {
        if (source.wrap) wrapperMissing = true;
        rootTarget = importParent;
      }
    }
  }
  if (wrapperMissing && source.wrap && hasPendingFile) {
    try {
      rancha::NewItem newWrapper;
      newWrapper.parentId = importParent;
      newWrapper.kind = rancha::ItemKind::Collection;
      newWrapper.name = source.wrapName.trimmed().isEmpty() ? scan.rootName : source.wrapName.trimmed().toStdString();
      const rancha::Item created = repo_->createItem(newWrapper);
      rootTarget = created.id;
      addWorking(created);
      changed = true;
    } catch (const std::exception& error) {
      qWarning("Could not make the collection for a watched folder: %s", error.what());
    }
  }
  if (treeLayout && rootTarget) {
    dirCollection[rancha::pathKey(std::string())] = *rootTarget;
    if (source.wrap && rootTarget != importParent) {
      for (SyncSource& stored : syncSources_) {
        if (stored.root == source.root && stored.content == source.content) stored.collectionId = QString::fromStdString(*rootTarget);
      }
    }
  }
  auto parentKeyOf = [](const std::string& relativePath) {
    const auto slash = relativePath.rfind('/');
    return slash == std::string::npos ? std::string() : relativePath.substr(0, slash);
  };

  // Directory pass first (parents before children), then files use the completed directory -> collection map.
  std::vector<std::size_t> directoryScans;
  for (std::size_t ni = 0; ni < scanEntries.size(); ++ni) {
    if (scanEntries[ni].isDirectory && nextForScan[ni] >= 0) directoryScans.push_back(ni);
  }
  std::sort(directoryScans.begin(), directoryScans.end(), [&](std::size_t a, std::size_t b) {
    return scanEntries[a].depth < scanEntries[b].depth;
  });
  for (const std::size_t ni : directoryScans) {
    const rancha::files::ScanEntry& se = scanEntries[ni];
    const int index = nextForScan[ni];
    rancha::files::ManifestEntry& e = next[static_cast<std::size_t>(index)];
    if (!treeLayout) {
      e.collectionId.clear();
      e.itemId.clear();
      e.state = "available";
      continue;
    }
    const std::string parentRel = parentKeyOf(se.relativePath);
    auto parentFound = dirCollection.find(rancha::pathKey(parentRel));
    std::optional<std::string> parentColl = parentFound != dirCollection.end() ? std::optional<std::string>(parentFound->second) : rootTarget;
    if (!parentColl || !itemExists(*parentColl)) parentColl = rootTarget ? rootTarget : importParent;
    std::optional<std::string> collId;
    if (!e.collectionId.empty() && isCollectionItem(e.collectionId)) collId = e.collectionId;
    if (!collId) collId = findChildCollection(parentColl, QString::fromStdString(se.name));
    const int oldIdx = oldIndexForNext[static_cast<std::size_t>(index)];
    const std::string oldScanName = oldIdx >= 0 ? manifest.entries[static_cast<std::size_t>(oldIdx)].scanName : se.name;
    if (!collId) {
      try {
        rancha::NewItem folder;
        folder.parentId = parentColl;
        folder.kind = rancha::ItemKind::Collection;
        folder.name = se.name;
        const rancha::Item created = repo_->createItem(folder);
        collId = created.id;
        addWorking(created);
        changed = true;
      } catch (const std::exception& error) {
        qWarning("Could not create the collection for %s: %s", se.absolutePath.c_str(), error.what());
        continue;
      }
    } else {
      const rancha::Item* collection = findItem(*collId);
      if (collection) {
        bool needMove = false;
        if (collection->name == oldScanName && se.name != oldScanName) {
          try {
            rancha::ItemPatch patch;
            patch.name = se.name;
            repo_->updateItem(*collId, patch);
            changed = true;
            renamedCount += 1;
          } catch (const std::exception&) {
          }
        }
        if (parentColl && collection->parentId != *parentColl && itemExists(*parentColl) && effectiveParent(*collId)) {
          try {
            repo_->moveItem(*collId, *parentColl);
            needMove = true;
            changed = true;
            movedCount += 1;
          } catch (const std::exception&) {
          }
        }
        if (needMove) e.collectionId = *collId;
      }
    }
    if (collId) {
      e.collectionId = *collId;
      e.itemId.clear();
      dirCollection[rancha::pathKey(se.relativePath)] = *collId;
    }
  }

  // Duplicate content from other manifests: a copy elsewhere in the library is not imported a second time.
  std::vector<rancha::files::ManifestEntry> otherEntries;
  const QDir manifestsDirObj(manifestsDir);
  if (manifestsDirObj.exists()) {
    const QFileInfoList files = manifestsDirObj.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
    for (const QFileInfo& info : files) {
      const auto other = rancha::files::loadManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString()));
      for (const auto& entry : other.entries) {
        if (entry.kind == "file" && !entry.itemId.empty() && entry.state != "deleted" && !entry.partialHash.empty())
          otherEntries.push_back(entry);
      }
    }
  }
  const QFileInfoList manifestsRoot = QDir(manifestsDir).entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
  Q_UNUSED(manifestsRoot);
  for (const auto& entry : next) {
    if (entry.kind == "file" && !entry.itemId.empty() && entry.state != "deleted" && !entry.partialHash.empty())
      otherEntries.push_back(entry);
  }
  auto duplicateOf = [&](const rancha::files::ScanEntry& se) -> bool {
    if (se.partialHash.empty()) return false;
    for (const auto& entry : otherEntries) {
      if (rancha::pathKey(entry.absolutePath) == rancha::pathKey(se.absolutePath)) continue;
      if (entry.info.size == se.info.size && entry.partialHash == se.partialHash) return true;
    }
    return false;
  };

  std::vector<std::string> syncCores;
  if (content == rancha::ScanContent::Roms && !source.emulator.isEmpty()) {
    const auto profiles = settingsEmulators();
    const auto found = std::find_if(profiles.begin(), profiles.end(), [&](const rancha::EmulatorProfile& p) {
      return p.id == source.emulator.toStdString();
    });
    if (found != profiles.end() && found->retroarch && !QString::fromStdString(found->exe).trimmed().isEmpty()) {
      try {
        const auto folders =
            rancha::coresFolders(*found, rancha::kPlatform, QDir::homePath().toStdString(), ranchaCoresFolders());
        for (const auto& entry : rancha::installedCores(folders, rancha::listFolderNames)) syncCores.push_back(entry.first);
      } catch (const std::exception&) {
        syncCores.clear();
      }
    }
  }

  // File pass: update existing items and import new files.
  for (const PendingImport& pending : pendingFiles) {
    const rancha::files::ScanEntry& se = scanEntries[pending.scanIndex];
    rancha::files::ManifestEntry& e = next[static_cast<std::size_t>(pending.nextIndex)];
    const int oldIdx = oldIndexForNext[static_cast<std::size_t>(pending.nextIndex)];
    const std::string oldScanName = oldIdx >= 0 ? manifest.entries[static_cast<std::size_t>(oldIdx)].scanName : se.name;
    const rancha::Item* item = e.itemId.empty() ? nullptr : findItem(e.itemId);
    if (pending.hasItem && item) {
      bool need = false;
      rancha::FileRecordUpdate update;
      update.id = item->id;
      if (!item->target || rancha::pathKey(*item->target) != rancha::pathKey(se.absolutePath)) {
        update.target = se.absolutePath;
        need = true;
        ++movedCount;
      }
      if (item->name == oldScanName && se.name != oldScanName) {
        update.name = se.name;
        need = true;
        ++renamedCount;
      }
      if (treeLayout) {
        const std::string parentRel = parentKeyOf(se.relativePath);
        const auto parentFound = dirCollection.find(rancha::pathKey(parentRel));
        const std::optional<std::string> desired =
            parentFound != dirCollection.end() ? std::optional<std::string>(parentFound->second) : rootTarget;
        if (desired && itemExists(*desired) && item->parentId != *desired) {
          update.parentId = *desired;
          need = true;
        }
      }
      if (item->fileState != "available" || item->missingSince) {
        update.fileState = "available";
        update.missingSince = 0;
        need = true;
        if (item->fileState == "missing" || item->fileState == "unplugged") ++restoredCount;
      }
      if (need) {
        updates.push_back(update);
        changed = true;
      }
      e.itemId = item->id;
      e.state = "available";
      e.missingSince = 0;
      continue;
    }
    // A new file (or an old item whose database entry disappeared).
    if (duplicateOf(se)) {
      e.state = "duplicate";
      e.itemId.clear();
      ++duplicateCount;
      continue;
    }
    std::optional<std::string> parentColl;
    if (treeLayout) {
      const auto found = dirCollection.find(rancha::pathKey(parentKeyOf(se.relativePath)));
      parentColl = found != dirCollection.end() ? std::optional<std::string>(found->second) : rootTarget;
    } else {
      parentColl = rootTarget;
    }
    if (!parentColl || !itemExists(*parentColl)) parentColl = rootTarget ? rootTarget : importParent;
    if (!parentColl || !itemExists(*parentColl)) {
      e.state = "missing";
      qWarning("Could not find a library folder for %s", se.absolutePath.c_str());
      continue;
    }
    try {
      rancha::NewItem input;
      input.parentId = parentColl;
      input.kind = se.kind;
      input.name = se.name;
      input.target = se.absolutePath;
      input.fileState = "available";
      if (content == rancha::ScanContent::Roms && !source.emulator.isEmpty()) {
        input.emulator = source.emulator.toStdString();
        if (!syncCores.empty()) input.core = rancha::likelyCore(se.absolutePath, syncCores);
      }
      const rancha::Item created = repo_->createItem(input);
      addWorking(created);
      e.itemId = created.id;
      e.state = "available";
      e.missingSince = 0;
      e.autoName = true;
      ++newCount;
      changed = true;
    } catch (const std::exception& error) {
      qWarning("Could not add %s from a watched folder: %s", se.absolutePath.c_str(), error.what());
    }
  }
  // Unmatched scan entries that were directories only (no directory needs creating in flat layout).
  for (const int index : pendingScanEntries) {
    rancha::files::ManifestEntry& e = next[static_cast<std::size_t>(index)];
    if (e.kind == "file" && e.itemId.empty() && e.state == "available") {
      // already reported; keep entry so the next scan can retry.
    }
  }

  try {
    if (!updates.empty()) repo_->updateFileRecords(updates);
  } catch (const std::exception& error) {
    qWarning("Could not update items after a watched folder changed: %s", error.what());
  }

  manifest.entries = std::move(next);
  manifest.root = root;
  manifest.content = source.content.toStdString();
  const std::string freshVolume = rancha::volumeIdentityUtf8(root);
  if (!freshVolume.empty()) manifest.volumeId = freshVolume;
  else if (manifest.volumeId.empty()) manifest.volumeId = source.volumeId.toStdString();
  manifest.updatedAt = now;
  const QString manifestPath = manifestsDir + QLatin1Char('/') +
                               QString::fromStdString(rancha::files::manifestKey(root, source.content.toStdString())) +
                               QStringLiteral(".json");
  std::string manifestError;
  if (!rancha::files::saveManifest(rancha::pathFromUtf8(manifestPath.toStdString()), manifest, &manifestError))
    qWarning("Could not save the folder manifest for %s: %s", root.c_str(), manifestError.c_str());
  for (SyncSource& stored : syncSources_) {
    if (stored.root == source.root && stored.content == source.content && !manifest.volumeId.empty())
      stored.volumeId = QString::fromStdString(manifest.volumeId);
  }
  QString saveError;
  if (!saveSyncSources(&saveError)) qWarning("Could not save the watched folders: %s", qPrintable(saveError));
  if (changed || movedCount + renamedCount + missingCount + duplicateCount + newCount + restoredCount > 0) {
    QStringList parts;
    if (newCount > 0) parts << QStringLiteral("added %1").arg(newCount);
    if (movedCount > 0) parts << QStringLiteral("found %1 moved").arg(movedCount);
    if (renamedCount > 0) parts << QStringLiteral("followed %1 rename(s)").arg(renamedCount);
    if (missingCount > 0) parts << QStringLiteral("%1 missing").arg(missingCount);
    if (restoredCount > 0) parts << QStringLiteral("%1 back").arg(restoredCount);
    if (duplicateCount > 0) parts << QStringLiteral("%1 duplicate(s) skipped").arg(duplicateCount);
    if (!parts.isEmpty()) {
      QString message = QStringLiteral("%1: %2").arg(rootQ, parts.join(QStringLiteral(", ")));
      addActivity(QStringLiteral("sync"), message);
      qInfo("%s", qPrintable(message));
    }
  }
  if (changed) {
    refresh();
    if (SongListModel* songs = SongListModel::instance()) songs->reload();
  }
  return changed;
}

// ================================================================ real file management (Remove / DELETE / Trash / undo)

namespace {

QString formatByteSize(qint64 bytes) {
  if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
  const char* units[] = {"KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  int unit = -1;
  do {
    value /= 1024.0;
    ++unit;
  } while (value >= 1024.0 && unit < 3);
  return QStringLiteral("%1 %2").arg(value, 0, 'f', value >= 10.0 ? 0 : 1).arg(QLatin1String(units[unit]));
}

QJsonObject itemSnapshotJson(const rancha::Item& item) {
  QJsonObject map;
  map[QStringLiteral("id")] = QString::fromStdString(item.id);
  if (item.parentId) map[QStringLiteral("parentId")] = QString::fromStdString(*item.parentId);
  else map[QStringLiteral("parentId")] = QJsonValue::Null;
  map[QStringLiteral("kind")] = QString::fromLatin1(rancha::toString(item.kind));
  map[QStringLiteral("name")] = QString::fromStdString(item.name);
  map[QStringLiteral("description")] = QString::fromStdString(item.description);
  map[QStringLiteral("target")] = item.target ? QJsonValue(QString::fromStdString(*item.target)) : QJsonValue(QJsonValue::Null);
  map[QStringLiteral("coverFile")] = item.coverFile ? QJsonValue(QString::fromStdString(*item.coverFile)) : QJsonValue(QJsonValue::Null);
  map[QStringLiteral("wallpaperFile")] =
      item.wallpaperFile ? QJsonValue(QString::fromStdString(*item.wallpaperFile)) : QJsonValue(QJsonValue::Null);
  map[QStringLiteral("emulator")] = item.emulator ? QJsonValue(QString::fromStdString(*item.emulator)) : QJsonValue(QJsonValue::Null);
  map[QStringLiteral("core")] = item.core ? QJsonValue(QString::fromStdString(*item.core)) : QJsonValue(QJsonValue::Null);
  map[QStringLiteral("hue")] = item.hue;
  map[QStringLiteral("isFavorite")] = item.isFavorite;
  map[QStringLiteral("isDone")] = item.isDone;
  map[QStringLiteral("sortOrder")] = item.sortOrder;
  map[QStringLiteral("createdAt")] = static_cast<double>(item.createdAt);
  QJsonArray tags;
  for (const std::string& tag : item.tags) tags.append(QString::fromStdString(tag));
  map[QStringLiteral("tags")] = tags;
  return map;
}

std::optional<std::string> jsonOptionalString(const QJsonObject& object, const QString& key) {
  const QJsonValue value = object.value(key);
  if (!value.isString()) return std::nullopt;
  const QString text = value.toString();
  if (text.isNull()) return std::nullopt;
  return text.toStdString();
}

rancha::NewItem newItemFromSnapshot(const QJsonObject& map, QString* id) {
  rancha::NewItem item;
  if (id) *id = map.value(QStringLiteral("id")).toString();
  item.id = map.value(QStringLiteral("id")).toString().toStdString();
  item.parentId = jsonOptionalString(map, QStringLiteral("parentId"));
  if (item.parentId && item.parentId->empty()) item.parentId.reset();
  item.kind = rancha::itemKindFromString(map.value(QStringLiteral("kind")).toString().toStdString());
  item.name = map.value(QStringLiteral("name")).toString().toStdString();
  item.description = jsonOptionalString(map, QStringLiteral("description"));
  item.target = jsonOptionalString(map, QStringLiteral("target"));
  if (item.target && item.target->empty()) item.target.reset();
  item.coverFile = jsonOptionalString(map, QStringLiteral("coverFile"));
  item.wallpaperFile = jsonOptionalString(map, QStringLiteral("wallpaperFile"));
  item.emulator = jsonOptionalString(map, QStringLiteral("emulator"));
  item.core = jsonOptionalString(map, QStringLiteral("core"));
  item.hue = map.value(QStringLiteral("hue")).toInt();
  item.isFavorite = map.value(QStringLiteral("isFavorite")).toBool(false);
  item.isDone = map.value(QStringLiteral("isDone")).toBool(false);
  item.fileState = QStringLiteral("available").toStdString();
  for (const QJsonValue& tag : map.value(QStringLiteral("tags")).toArray()) {
    const std::string text = tag.toString().trimmed().toStdString();
    if (!text.empty()) item.tags.push_back(text);
  }
  return item;
}

}  // namespace

void LibraryModel::loadActivityLog() {
  activityLog_.clear();
  try {
    QFile file(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().activityLog())));
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return;
    activityLog_ = doc.object().value(QStringLiteral("entries")).toArray().toVariantList();
  } catch (const std::exception&) {
    activityLog_.clear();
  }
}

void LibraryModel::saveActivityLog() const {
  try {
    QJsonArray list;
    for (const QVariant& entry : activityLog_) list.append(QJsonValue::fromVariant(entry));
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("entries")] = list;
    const QString path = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().activityLog()));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.commit();
  } catch (const std::exception&) {
  }
}

void LibraryModel::addActivity(const QString& kind, const QString& text) {
  QVariantMap entry;
  entry[QStringLiteral("time")] = static_cast<qint64>(QDateTime::currentMSecsSinceEpoch());
  entry[QStringLiteral("kind")] = kind;
  entry[QStringLiteral("text")] = text;
  activityLog_.prepend(entry);
  while (activityLog_.size() > 200) activityLog_.removeLast();
  saveActivityLog();
  emit activityLogChanged();
}

void LibraryModel::loadUndoStack() {
  undoStack_ = {};
  try {
    QFile file(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().fileUndo())));
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (doc.isObject()) undoStack_ = doc.object().value(QStringLiteral("operations")).toArray();
  } catch (const std::exception&) {
    undoStack_ = {};
  }
}

void LibraryModel::saveUndoStack() const {
  try {
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("operations")] = undoStack_;
    const QString path = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().fileUndo()));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.commit();
  } catch (const std::exception&) {
  }
}

void LibraryModel::pushUndo(const QJsonObject& operation) {
  undoStack_.append(operation);
  while (undoStack_.size() > 20) undoStack_.removeFirst();
  saveUndoStack();
  emit fileUndoChanged();
}

QString LibraryModel::undoLabel() const {
  if (undoStack_.isEmpty()) return {};
  return undoStack_.last().toObject().value(QStringLiteral("label")).toString();
}

QString LibraryModel::snapshotFor(const std::string& itemId) const {
  const auto found = byId_.find(itemId);
  if (found == byId_.end()) return {};
  const rancha::Item& item = items_[found->second];
  auto readingJson = [&](const std::string& id) -> QJsonValue {
    if (!repo_) return QJsonValue::Null;
    try {
      if (const auto reading = repo_->getReadingState(id)) {
        QJsonObject state;
        state[QStringLiteral("page")] = reading->page;
        state[QStringLiteral("pageCount")] = reading->pageCount;
        state[QStringLiteral("direction")] = QString::fromStdString(reading->direction);
        return state;
      }
    } catch (const std::exception&) {
    }
    return QJsonValue::Null;
  };
  auto withGroupTag = [&](QJsonObject map, const std::string& id) {
    const QString tag = groupTagAssignments_.value(QString::fromStdString(id));
    if (!tag.isEmpty()) map[QStringLiteral("groupTag")] = tag;
    return map;
  };
  QJsonObject root;
  root[QStringLiteral("item")] = withGroupTag(itemSnapshotJson(item), itemId);
  QJsonArray ancestors;
  std::vector<const rancha::Item*> chain;
  std::optional<std::string> parent = item.parentId;
  for (int guard = 0; parent && guard < 128; ++guard) {
    const auto up = byId_.find(*parent);
    if (up == byId_.end()) break;
    chain.push_back(&items_[up->second]);
    parent = items_[up->second].parentId;
  }
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) ancestors.append(itemSnapshotJson(**it));
  root[QStringLiteral("ancestors")] = ancestors;
  if (const QJsonValue reading = readingJson(itemId); reading.isObject())
    root[QStringLiteral("reading")] = reading;
  // The whole subtree below the item travels with it, so restoring a deleted folder or collection brings
  // all of its children (with their tags and reading progress) back together.
  QJsonArray descendants;
  std::unordered_set<std::string> seen{item.id};
  std::vector<std::string> queue{item.id};
  for (std::size_t head = 0; head < queue.size(); ++head) {
    const std::string current = queue[head];
    for (const rancha::Item& child : items_) {
      if (!child.parentId || *child.parentId != current) continue;
      if (!seen.insert(child.id).second) continue;
      QJsonObject entry;
      entry[QStringLiteral("item")] = withGroupTag(itemSnapshotJson(child), child.id);
      if (const QJsonValue reading = readingJson(child.id); reading.isObject())
        entry[QStringLiteral("reading")] = reading;
      descendants.append(entry);
      queue.push_back(child.id);
    }
  }
  root[QStringLiteral("descendants")] = descendants;
  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString LibraryModel::restoreSnapshot(const QString& snapshot, QString* error) {
  if (!repo_) {
    if (error) *error = QStringLiteral("The library is not open.");
    return {};
  }
  QJsonParseError parseError;
  const QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
    if (error) *error = QStringLiteral("The saved Trash entry is damaged.");
    return {};
  }
  const QJsonObject root = doc.object();
  const QJsonObject itemMap = root.value(QStringLiteral("item")).toObject();
  const QString mainId = itemMap.value(QStringLiteral("id")).toString();
  if (mainId.isEmpty()) {
    if (error) *error = QStringLiteral("The saved Trash entry has no item.");
    return {};
  }
  try {
    for (const QJsonValue& value : root.value(QStringLiteral("ancestors")).toArray()) {
      const QJsonObject map = value.toObject();
      const QString ancestorId = map.value(QStringLiteral("id")).toString();
      if (ancestorId.isEmpty() || repo_->getItem(ancestorId.toStdString())) continue;
      QString ignored;
      rancha::NewItem ancestor = newItemFromSnapshot(map, &ignored);
      ancestor.kind = rancha::ItemKind::Collection;
      ancestor.target.reset();
      if (ancestor.parentId && !repo_->getItem(*ancestor.parentId)) ancestor.parentId.reset();
      repo_->createItem(ancestor);
    }
    if (repo_->getItem(mainId.toStdString())) {
      // Already present (for example the user added it again while it was in the Trash): keep the existing item.
      return mainId;
    }
    rancha::NewItem item = newItemFromSnapshot(itemMap, nullptr);
    if (item.parentId && !repo_->getItem(*item.parentId)) item.parentId.reset();
    repo_->createItem(item);
    bool tagsChanged = false;
    auto rememberGroupTag = [&](const std::string& id, const QJsonObject& map) {
      const QString tag = map.value(QStringLiteral("groupTag")).toString();
      if (tag.isEmpty()) return;
      const QString key = QString::fromStdString(id);
      if (groupTagAssignments_.value(key) != tag) {
        groupTagAssignments_.insert(key, tag);
        tagsChanged = true;
      }
    };
    rememberGroupTag(mainId.toStdString(), itemMap);
    auto saveReading = [&](const std::string& id, const QJsonValue& value) {
      if (!value.isObject()) return;
      const QJsonObject state = value.toObject();
      rancha::ReadingState reading;
      reading.page = state.value(QStringLiteral("page")).toInt();
      reading.pageCount = state.value(QStringLiteral("pageCount")).toInt();
      reading.direction = state.value(QStringLiteral("direction")).toString(QStringLiteral("ltr")).toStdString();
      repo_->saveReadingState(id, reading);
    };
    saveReading(mainId.toStdString(), root.value(QStringLiteral("reading")));
    for (const QJsonValue& value : root.value(QStringLiteral("descendants")).toArray()) {
      const QJsonObject entry = value.toObject();
      const QJsonObject map = entry.value(QStringLiteral("item")).toObject();
      const QString descendantId = map.value(QStringLiteral("id")).toString();
      if (descendantId.isEmpty() || repo_->getItem(descendantId.toStdString())) continue;
      QString ignored;
      rancha::NewItem child = newItemFromSnapshot(map, &ignored);
      if (child.parentId && !repo_->getItem(*child.parentId)) child.parentId.reset();
      repo_->createItem(child);
      rememberGroupTag(descendantId.toStdString(), map);
      saveReading(descendantId.toStdString(), entry.value(QStringLiteral("reading")));
    }
    if (tagsChanged) {
      QString ignoredTagsError;
      saveFolderTags(&ignoredTagsError);
    }
    return mainId;
  } catch (const std::exception& exception) {
    if (error) *error = QString::fromUtf8(exception.what());
    return {};
  }
}

void LibraryModel::refreshTrashState() {
  if (trash_) trash_->load();
  emit trashChanged();
}

QVariantList LibraryModel::trashEntries() const {
  QVariantList out;
  if (!trash_) return out;
  const_cast<rancha::files::TrashStore*>(trash_.get())->load();
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  for (const rancha::files::TrashEntry& entry : trash_->entries()) {
    const qint64 remaining = entry.expiresAt - now;
    const int days = remaining <= 0 ? 0 : static_cast<int>((remaining + 86400000 - 1) / 86400000);
    QVariantMap map;
    map[QStringLiteral("id")] = QString::fromStdString(entry.id);
    map[QStringLiteral("name")] = QString::fromStdString(entry.name);
    map[QStringLiteral("kind")] = QString::fromLatin1(rancha::toString(entry.kind));
    map[QStringLiteral("itemId")] = QString::fromStdString(entry.itemId);
    map[QStringLiteral("originalPath")] = QString::fromStdString(entry.originalPath);
    map[QStringLiteral("sizeBytes")] = static_cast<qint64>(entry.sizeBytes);
    map[QStringLiteral("sizeText")] = formatByteSize(entry.sizeBytes);
    map[QStringLiteral("deletedAt")] = static_cast<qint64>(entry.deletedAt);
    map[QStringLiteral("expiresAt")] = static_cast<qint64>(entry.expiresAt);
    map[QStringLiteral("daysLeft")] = days;
    map[QStringLiteral("isDirectory")] = entry.isDirectory;
    out.append(map);
  }
  return out;
}

int LibraryModel::trashCount() const { return trashEntries().size(); }

QString LibraryModel::trashSizeText() const {
  if (!trash_) return QStringLiteral("0 B");
  const_cast<rancha::files::TrashStore*>(trash_.get())->load();
  return formatByteSize(static_cast<qint64>(trash_->totalBytes()));
}

QString LibraryModel::trashRoot() const {
  return QString::fromStdString(rancha::utf8Of(rancha::files::TrashStore(rancha::files::managedRoot()).trashDir()));
}

QString LibraryModel::managedRootPath() const {
  return QString::fromStdString(rancha::utf8Of(rancha::files::managedRoot()));
}

QVariantList LibraryModel::syncSourceList() const {
  QVariantList out;
  for (const SyncSource& source : syncSources_) {
    QVariantMap map;
    map[QStringLiteral("root")] = source.root;
    map[QStringLiteral("content")] = source.content;
    map[QStringLiteral("parentId")] = source.parentId;
    map[QStringLiteral("layout")] = source.layout;
    map[QStringLiteral("subfolders")] = source.subfolders;
    map[QStringLiteral("volumeId")] = source.volumeId;
    QStringList patterns;
    for (const QString& pattern : source.ignorePatterns) patterns << pattern;
    map[QStringLiteral("ignorePatterns")] = patterns;
    bool exists = QDir(source.root).exists();
    map[QStringLiteral("available")] = exists;
    out.append(map);
  }
  return out;
}

QString LibraryModel::syncSummary() const {
  if (syncSources_.isEmpty()) return QStringLiteral("No watched folders yet");
  if (syncRunning_) return QStringLiteral("Checking %1…").arg(plural(static_cast<int>(syncSources_.size()), "watched folder", "watched folders"));
  int available = 0;
  for (const SyncSource& source : syncSources_)
    if (QDir(source.root).exists()) ++available;
  return QStringLiteral("%1 of %2 available · checked %3")
      .arg(available)
      .arg(syncSources_.size())
      .arg(lastSyncText_.isEmpty() ? QStringLiteral("just now") : lastSyncText_);
}

QString LibraryModel::setSourceIgnorePatterns(const QString& root, const QStringList& patterns) {
  const QString clean = cleanFolderPath(root);
  bool found = false;
  for (SyncSource& source : syncSources_) {
    if (source.root != clean) continue;
    QStringList cleaned;
    for (const QString& pattern : patterns) {
      const QString trimmed = pattern.trimmed();
      if (!trimmed.isEmpty() && !containsIgnoreCase(cleaned, trimmed)) cleaned << trimmed;
    }
    source.ignorePatterns = cleaned;
    found = true;
  }
  if (!found) return QStringLiteral("That folder is not being watched.");
  QString error;
  if (!saveSyncSources(&error)) return error;
  queueSyncRoots({clean});
  emit syncStatusChanged();
  return {};
}

QString LibraryModel::removeItems(const QStringList& ids) {
  if (!repo_) return notOpen();
  const auto list = toStd(deletable(ids));
  if (list.empty()) return QStringLiteral("The main sections cannot be removed.");
  // Items inside an imported folder stay under Rancha's control: only DELETE (moving the file to Trash) is allowed.
  // The imported folder itself (a collection or a folder item at the source root) may still be removed.
  for (const std::string& id : list) {
    const rancha::Item* item = find(id);
    if (!item) continue;
    bool inside = false;
    bool root = false;
    if (item->shortcutOf) continue;
    importedFolderState(*item, &inside, &root);
    if (inside)
      return QStringLiteral("Items in an imported folder can only be deleted with DELETE.");
  }
  // The imported folder itself: remember which sources to stop watching once it leaves the library.
  std::vector<std::string> importedRoots;
  for (const std::string& id : list) {
    const rancha::Item* item = find(id);
    if (!item) continue;
    bool inside = false;
    bool root = false;
    if (item->shortcutOf) continue;
    importedFolderState(*item, &inside, &root);
    if (root) importedRoots.push_back(id);
  }
  // Everything below a chosen collection leaves the library as well.
  std::vector<std::string> allIds = list;
  for (const std::string& id : list) {
    std::vector<std::string> stack{id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      for (const rancha::Item& item : items_) {
        if (item.parentId && *item.parentId == current) {
          if (std::find(allIds.begin(), allIds.end(), item.id) == allIds.end()) allIds.push_back(item.id);
          stack.push_back(item.id);
        }
      }
    }
  }
  try {
    const auto result = repo_->deleteMany(list);
    if (covers_)
      for (const auto& file : result.covers) covers_->remove(file);
    for (const std::string& id : allIds) {
      groupTagAssignments_.remove(QString::fromStdString(id));
      markManifestItemDeleted(id);
    }
    // A removed imported folder must not be watched (and re-imported) any more.
    for (const std::string& id : importedRoots)
      if (const rancha::Item* item = find(id)) detachImportedSourceForItem(*item);
    QString tagsError;
    saveFolderTags(&tagsError);
    refresh();
    if (SongListModel* songs = SongListModel::instance()) songs->reload();
    setStatus(QStringLiteral("Removed %1 from the library. The files were not touched.").arg(plural(result.deleted, "item", "items")));
    addActivity(QStringLiteral("remove"), QStringLiteral("Removed %1 from the library (files kept)").arg(plural(result.deleted, "item", "items")));
    return {};
  } catch (const std::exception& error) {
    return QString::fromUtf8(error.what());
  }
}

QVariantMap LibraryModel::previewDelete(const QStringList& ids) const {
  const std::unordered_set<std::string> chosen = [&] {
    std::unordered_set<std::string> set;
    for (const QString& id : deletable(ids)) set.insert(id.toStdString());
    return set;
  }();
  std::unordered_set<std::string> all;
  for (const std::string& id : chosen) {
    std::vector<std::string> stack{id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!all.insert(current).second) continue;
      for (const rancha::Item& item : items_)
        if (item.parentId && *item.parentId == current) stack.push_back(item.id);
    }
  }
  qint64 bytes = 0;
  int files = 0, missing = 0, collections = 0;
  std::unordered_set<std::string> paths;
  for (const std::string& id : all) {
    const rancha::Item* item = find(id);
    if (!item) continue;
    if (item->kind == rancha::ItemKind::Collection) {
      ++collections;
      continue;
    }
    if (!item->target || item->target->empty()) {
      ++missing;
      continue;
    }
    const QString key = QString::fromStdString(rancha::pathKey(*item->target));
    if (!paths.insert(key.toStdString()).second) continue;
    const rancha::PathInfo info = rancha::pathInfoUtf8(*item->target, true);
    if (info.exists) {
      ++files;
      bytes += static_cast<qint64>(rancha::files::pathSize(rancha::pathFromUtf8(*item->target)));
    } else {
      ++missing;
    }
  }
  return {{QStringLiteral("items"), static_cast<int>(all.size())},
          {QStringLiteral("files"), files},
          {QStringLiteral("collections"), collections},
          {QStringLiteral("missing"), missing},
          {QStringLiteral("bytes"), bytes},
          {QStringLiteral("sizeText"), formatByteSize(bytes)}};
}

QString LibraryModel::deleteFiles(const QStringList& ids) {
  if (!repo_) return notOpen();
  if (!trash_) return QStringLiteral("The Trash is not available.");
  const auto allowed = toStd(deletable(ids));
  if (allowed.empty()) return QStringLiteral("The main sections cannot be deleted.");
  // Outermost chosen items: descendants are handled once with their parent.
  std::unordered_set<std::string> chosen;
  for (const std::string& id : allowed) chosen.insert(id);
  std::vector<std::string> roots;
  for (const std::string& id : allowed) {
    bool nested = false;
    std::optional<std::string> parent;
    if (const rancha::Item* item = find(id)) parent = item->parentId;
    for (int guard = 0; parent && guard < 128; ++guard) {
      if (chosen.count(*parent)) {
        nested = true;
        break;
      }
      const auto up = byId_.find(*parent);
      if (up == byId_.end()) break;
      parent = items_[up->second].parentId;
    }
    if (!nested) roots.push_back(id);
  }
  // Every item in the chosen subtrees, each kept as a restorable snapshot.
  std::vector<std::string> subtree;
  std::unordered_set<std::string> subtreeSet;
  for (const std::string& id : roots) {
    std::vector<std::string> stack{id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!subtreeSet.insert(current).second) continue;
      if (const rancha::Item* item = find(current)) {
        if (!rancha::isProtectedSection(item->id, item->parentId)) subtree.push_back(current);
      }
      for (const rancha::Item& item : items_)
        if (item.parentId && *item.parentId == current) stack.push_back(item.id);
    }
  }
  const QString managedRootQ = QDir::cleanPath(managedRootPath());
  const QString trashDirQ = QDir::cleanPath(trashRoot());
  const QString appDataQ = QDir::cleanPath(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().root)));
  auto protectedTarget = [&](const QString& path) {
    const QString clean = QDir::cleanPath(path);
    const Qt::CaseSensitivity cs = rancha::kWindowsPaths ? Qt::CaseInsensitive : Qt::CaseSensitive;
    const auto same = [&](const QString& a, const QString& b) { return a.compare(b, cs) == 0; };
    const auto under = [&](const QString& child, const QString& parent) {
      return same(child, parent) || rancha::isUnderFolder(child.toStdString(), parent.toStdString());
    };
    if (clean.isEmpty()) return true;
    // Never delete Rancha itself, Trash, the .data folder or one of their parent folders (the home folder).
    if (under(managedRootQ, clean) || under(trashDirQ, clean) || under(appDataQ, clean)) return true;
    // Never delete anything inside Trash or the app's own .data files.
    if (under(clean, trashDirQ) || under(clean, appDataQ)) return true;
    if (same(clean, QDir::rootPath()) || same(clean, QDir::homePath())) return true;
    return false;
  };
  trash_->load();
  const qint64 now = static_cast<qint64>(rancha::files::nowMs());
  std::vector<rancha::files::TrashEntry> created;
  auto rollback = [&] {
    for (auto it = created.rbegin(); it != created.rend(); ++it) {
      if (!it->storedPath.empty()) {
        std::string ignored;
        trash_->restore(it->id, std::nullopt, &ignored);
      } else {
        trash_->dropEntry(it->id);
      }
    }
  };
  // The filesystem units to move: every selected item whose path still exists, except paths already inside
  // another unit (a selected folder is moved as a whole, including untracked files and its children).
  std::vector<std::string> candidates;
  for (const std::string& id : subtree) {
    const rancha::Item* item = find(id);
    if (!item || !item->target || item->target->empty()) continue;
    if (!rancha::pathInfoUtf8(*item->target, true).exists) continue;
    if (protectedTarget(QString::fromStdString(*item->target))) continue;
    candidates.push_back(id);
  }
  std::sort(candidates.begin(), candidates.end(), [&](const std::string& a, const std::string& b) {
    const rancha::Item* ia = find(a);
    const rancha::Item* ib = find(b);
    const std::string ta = ia && ia->target ? *ia->target : std::string();
    const std::string tb = ib && ib->target ? *ib->target : std::string();
    return ta.size() < tb.size();
  });
  std::vector<std::string> unitPaths;
  std::vector<std::string> units;
  for (const std::string& id : candidates) {
    const rancha::Item* item = find(id);
    if (!item || !item->target) continue;
    bool nested = false;
    for (const std::string& path : unitPaths) {
      if (*item->target == path || rancha::isUnderFolder(*item->target, path)) {
        nested = true;
        break;
      }
    }
    if (nested) continue;
    unitPaths.push_back(*item->target);
    units.push_back(id);
  }
  for (const std::string& id : units) {
    const rancha::Item* item = find(id);
    if (!item || !item->target) continue;
    const QString snapshot = snapshotFor(id);
    std::string error;
    auto entry = trash_->moveToTrash(rancha::pathFromUtf8(*item->target), item->id, item->name, item->kind,
                                     snapshot.toStdString(), now, &error);
    if (!entry) {
      rollback();
      return QStringLiteral("Could not move “%1” to the Trash: %2")
          .arg(QString::fromStdString(item->name), QString::fromStdString(error));
    }
    created.push_back(*entry);
  }
  // Everything the moved entries already carry (their ancestors and descendants) is covered; anything else
  // in the selected subtrees (collections and missing files with no file of their own) keeps a snapshot entry.
  std::unordered_set<std::string> covered;
  for (const std::string& unitId : units) {
    std::optional<std::string> parent;
    if (const rancha::Item* item = find(unitId)) parent = item->parentId;
    for (int guard = 0; parent && guard < 128; ++guard) {
      covered.insert(*parent);
      const auto up = byId_.find(*parent);
      if (up == byId_.end()) break;
      parent = items_[up->second].parentId;
    }
    std::vector<std::string> stack{unitId};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!covered.insert(current).second) continue;
      for (const rancha::Item& item : items_)
        if (item.parentId && *item.parentId == current) stack.push_back(item.id);
    }
  }
  std::unordered_set<std::string> uncovered;
  for (const std::string& id : subtree)
    if (!covered.count(id)) uncovered.insert(id);
  for (const std::string& id : subtree) {
    if (!uncovered.count(id)) continue;
    const rancha::Item* item = find(id);
    if (!item) continue;
    if (item->parentId && uncovered.count(*item->parentId)) continue;  // inside another uncovered entry
    const QString snapshot = snapshotFor(id);
    std::string error;
    auto entry = trash_->addSnapshotOnly(item->id, item->name, item->kind, snapshot.toStdString(), now, &error);
    if (!entry) {
      rollback();
      return QStringLiteral("Could not update the Trash: %1").arg(QString::fromStdString(error));
    }
    created.push_back(*entry);
  }
  try {
    const auto result = repo_->deleteMany(subtree);
    if (result.deleted == 0) {
      rollback();
      return QStringLiteral("Nothing was deleted.");
    }
  } catch (const std::exception& error) {
    rollback();
    return QString::fromUtf8(error.what());
  }
  for (const std::string& id : subtree) {
    groupTagAssignments_.remove(QString::fromStdString(id));
    markManifestItemDeleted(id);
  }
  QString tagsError;
  saveFolderTags(&tagsError);
  // Empty folders left behind by individually trashed files are removed from disk.
  for (const rancha::files::TrashEntry& entry : created) {
    if (entry.storedPath.empty()) continue;
    QString parent = QFileInfo(QString::fromStdString(entry.originalPath)).absolutePath();
    for (int guard = 0; guard < 64 && !parent.isEmpty(); ++guard) {
      const QString clean = QDir::cleanPath(parent);
      if (clean == managedRootQ || clean == trashDirQ || clean == appDataQ || clean == QDir::homePath() ||
          clean == QDir::rootPath())
        break;
      bool isRoot = false;
      for (const SyncSource& source : syncSources_) {
        if (source.root == clean) {
          isRoot = true;
          break;
        }
      }
      if (isRoot) break;
      QDir dir(clean);
      if (!dir.exists() || !dir.isEmpty()) break;
      if (!QDir().rmdir(clean)) break;
      parent = QFileInfo(clean).absolutePath();
    }
  }
  QJsonArray entryIds;
  QStringList names;
  for (const auto& entry : created) {
    entryIds.append(QString::fromStdString(entry.id));
    names << QString::fromStdString(entry.name);
  }
  QJsonObject operation;
  operation[QStringLiteral("type")] = QStringLiteral("trash");
  operation[QStringLiteral("label")] = names.size() == 1
      ? QStringLiteral("Restore “%1” from Trash").arg(names.first())
      : QStringLiteral("Restore %1 items from Trash").arg(names.size());
  operation[QStringLiteral("entryIds")] = entryIds;
  operation[QStringLiteral("at")] = static_cast<double>(now);
  pushUndo(operation);
  refreshTrashState();
  refresh();
  if (SongListModel* songs = SongListModel::instance()) songs->reload();
  setStatus(QStringLiteral("Moved %1 to Trash. They are kept for 30 days.").arg(plural(static_cast<int>(created.size()), "item", "items")));
  addActivity(QStringLiteral("delete"), QStringLiteral("Moved %1 to Trash (%2)")
      .arg(plural(static_cast<int>(created.size()), "item", "items"),
           formatByteSize(static_cast<qint64>(trash_->totalBytes()))));
  return {};
}

QString LibraryModel::restoreTrash(const QString& entryId) {
  if (!repo_) return notOpen();
  if (!trash_) return QStringLiteral("The Trash is not available.");
  trash_->load();
  const std::string id = entryId.toStdString();
  rancha::files::TrashEntry entry;
  bool found = false;
  for (const auto& candidate : trash_->entries()) {
    if (candidate.id == id) {
      entry = candidate;
      found = true;
      break;
    }
  }
  if (!found) return QStringLiteral("This Trash entry no longer exists.");
  std::string moveError;
  const auto restoredPath = trash_->restore(id, std::nullopt, &moveError);
  if (!restoredPath) return QStringLiteral("Could not restore the file: %1").arg(QString::fromStdString(moveError));
  QString snapshot = QString::fromStdString(entry.snapshot);
  const QString restoredPathQ = QString::fromStdString(rancha::utf8Of(*restoredPath));
  if (!entry.storedPath.empty() && !restoredPathQ.isEmpty() && !snapshot.isEmpty()) {
    const std::string oldPath = entry.originalPath;
    const std::string newPath = restoredPathQ.toStdString();
    auto rewriteTarget = [&](QJsonObject& map) {
      const QString target = map.value(QStringLiteral("target")).toString();
      if (target.isEmpty()) return;
      const std::string targetStd = target.toStdString();
      if (targetStd == oldPath) {
        map[QStringLiteral("target")] = restoredPathQ;
      } else if (rancha::isUnderFolder(targetStd, oldPath)) {
        map[QStringLiteral("target")] =
            QString::fromStdString(newPath + targetStd.substr(oldPath.size()));
      }
    };
    QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8());
    if (doc.isObject()) {
      QJsonObject root = doc.object();
      QJsonObject item = root.value(QStringLiteral("item")).toObject();
      rewriteTarget(item);
      root[QStringLiteral("item")] = item;
      QJsonArray descendants = root.value(QStringLiteral("descendants")).toArray();
      for (int i = 0; i < descendants.size(); ++i) {
        QJsonObject holder = descendants.at(i).toObject();
        QJsonObject child = holder.value(QStringLiteral("item")).toObject();
        rewriteTarget(child);
        holder[QStringLiteral("item")] = child;
        descendants[i] = holder;
      }
      root[QStringLiteral("descendants")] = descendants;
      snapshot = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
    }
  }
  QString error;
  const QString restoredId = snapshot.trimmed().isEmpty() ? QString() : restoreSnapshot(snapshot, &error);
  if (!error.isEmpty()) {
    // Put the file straight back in the Trash so a failed library restore never frees it early.
    if (!entry.storedPath.empty()) {
      std::string reError;
      trash_->moveToTrash(*restoredPath, entry.itemId, entry.name, entry.kind, entry.snapshot, entry.deletedAt, &reError);
      refreshTrashState();
    }
    return QStringLiteral("The library entry could not be restored: %1").arg(error);
  }
  if (!restoredId.isEmpty() && !restoredPathQ.isEmpty()) restoreManifestItem(restoredId.toStdString(), restoredPathQ);
  if (!restoredId.isEmpty() && !snapshot.isEmpty()) {
    const QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8());
    if (doc.isObject()) {
      for (const QJsonValue& value : doc.object().value(QStringLiteral("descendants")).toArray()) {
        const QJsonObject child = value.toObject().value(QStringLiteral("item")).toObject();
        const QString childId = child.value(QStringLiteral("id")).toString();
        const QString childTarget = child.value(QStringLiteral("target")).toString();
        if (!childId.isEmpty() && !childTarget.isEmpty())
          restoreManifestItem(childId.toStdString(), childTarget);
      }
    }
  }
  refreshTrashState();
  refresh();
  if (SongListModel* songs = SongListModel::instance()) songs->reload();
  setStatus(QStringLiteral("Restored “%1” from Trash.").arg(QString::fromStdString(entry.name)));
  addActivity(QStringLiteral("restore"), QStringLiteral("Restored “%1” from Trash").arg(QString::fromStdString(entry.name)));
  return {};
}

QString LibraryModel::emptyTrash() {
  if (!trash_) return QStringLiteral("The Trash is not available.");
  trash_->load();
  const auto result = trash_->emptyAll();
  // Undo entries that pointed at the emptied Trash can no longer work.
  for (int i = undoStack_.size() - 1; i >= 0; --i) {
    if (undoStack_.at(i).toObject().value(QStringLiteral("type")).toString() == QLatin1String("trash"))
      undoStack_.removeAt(i);
  }
  saveUndoStack();
  emit fileUndoChanged();
  refreshTrashState();
  setStatus(QStringLiteral("Trash emptied: %1 permanently deleted.").arg(plural(result.entries, "item", "items")));
  addActivity(QStringLiteral("trash-empty"), QStringLiteral("Emptied the Trash (%1, %2 freed)")
      .arg(plural(result.entries, "item", "items"), formatByteSize(static_cast<qint64>(result.bytes))));
  return {};
}

void LibraryModel::purgeTrash() {
  if (!trash_) return;
  trash_->load();
  const auto result = trash_->purgeExpired(static_cast<std::int64_t>(QDateTime::currentMSecsSinceEpoch()));
  if (result.entries > 0) {
    addActivity(QStringLiteral("trash-purge"),
                QStringLiteral("Removed %1 older than 30 days from the Trash").arg(plural(result.entries, "item", "items")));
    refreshTrashState();
  }
}

void LibraryModel::markManifestItemDeleted(const std::string& itemId) {
  try {
    const QDir dir(QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root))));
    if (!dir.exists()) return;
    const QFileInfoList files = dir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
    const std::string idStr = itemId;
    for (const QFileInfo& info : files) {
      auto manifest = rancha::files::loadManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString()));
      bool changed = false;
      for (auto& entry : manifest.entries) {
        if (entry.itemId == idStr) {
          entry.itemId.clear();
          entry.state = "deleted";
          entry.missingSince = 0;
          changed = true;
        }
        if (!entry.collectionId.empty() && entry.collectionId == idStr) {
          entry.collectionId.clear();
          entry.state = "deleted";
          entry.missingSince = 0;
          changed = true;
        }
      }
      if (changed) {
        manifest.updatedAt = rancha::files::nowMs();
        rancha::files::saveManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString()), manifest);
      }
    }
  } catch (const std::exception&) {
  }
}

void LibraryModel::restoreManifestItem(const std::string& itemId, const QString& targetPath) {
  try {
    const QDir dir(QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root))));
    if (!dir.exists()) return;
    const QFileInfoList files = dir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
    const std::string key = rancha::pathKey(targetPath.toStdString());
    for (const QFileInfo& info : files) {
      auto manifest = rancha::files::loadManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString()));
      bool changed = false;
      for (auto& entry : manifest.entries) {
        if (entry.state == "deleted" && rancha::pathKey(entry.absolutePath) == key) {
          entry.itemId = itemId;
          entry.state = "available";
          entry.missingSince = 0;
          entry.relativePath = rancha::relativeToUtf8(targetPath.toStdString(), manifest.root);
          changed = true;
        }
      }
      if (changed) {
        manifest.updatedAt = rancha::files::nowMs();
        rancha::files::saveManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString()), manifest);
      }
    }
  } catch (const std::exception&) {
  }
}

void LibraryModel::rewriteManifestsForPath(const QString& oldPath, const QString& newPath, const QString& newName) {
  try {
    const QDir dir(QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root))));
    if (!dir.exists()) return;
    const QFileInfoList files = dir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
    const std::string oldStd = oldPath.toStdString();
    const std::string newStd = newPath.toStdString();
    auto normalized = [](const std::string& p) {
      QString clean = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromStdString(p)));
      if (rancha::kWindowsPaths) clean = clean.toLower();
      return clean;
    };
    const QString oldKey = normalized(oldStd);
    const auto rewrite = [&](const std::string& path) -> std::optional<std::string> {
      const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromStdString(path)));
      const QString key = normalized(path);
      if (key == oldKey) return newStd;
      if (key.size() > oldKey.size() && key.startsWith(oldKey) && key.at(oldKey.size()) == QLatin1Char('/'))
        return newStd + clean.mid(oldKey.size()).toStdString();
      return std::nullopt;
    };
    for (const QFileInfo& info : files) {
      const QString oldFile = info.absoluteFilePath();
      auto manifest = rancha::files::loadManifest(rancha::pathFromUtf8(oldFile.toStdString()));
      bool changed = false;
      std::string newRoot = manifest.root;
      if (const auto rootNew = rewrite(manifest.root)) {
        newRoot = *rootNew;
        changed = true;
      }
      for (auto& entry : manifest.entries) {
        bool rewritten = false;
        if (const auto absoluteNew = rewrite(entry.absolutePath)) {
          entry.absolutePath = *absoluteNew;
          rewritten = true;
        }
        if (entry.absolutePath == newStd && !newName.isEmpty()) {
          const std::string scanName = rancha::nameFromPath(newStd, entry.kind == "directory");
          entry.scanName = scanName;
          entry.autoName = true;
        }
        if (const auto relNew = rewrite(manifest.root + "/" + entry.relativePath)) {
          const std::string rel = rancha::relativeToUtf8(*relNew, newRoot);
          if (rel != entry.relativePath) {
            entry.relativePath = rel;
            rewritten = true;
          }
        }
        if (rewritten) {
          entry.absolutePath = newRoot + "/" + entry.relativePath;
          const rancha::PathInfo fresh = rancha::pathInfoUtf8(entry.absolutePath, true);
          if (fresh.exists) entry.info = fresh;
          changed = true;
        }
      }
      if (!changed) continue;
      manifest.root = newRoot;
      manifest.updatedAt = rancha::files::nowMs();
      const QString newFile = QString::fromStdString(
          rancha::utf8Of(rancha::files::manifestFile(rancha::pathFromUtf8(dir.absolutePath().toStdString()), newRoot,
                                                     manifest.content)));
      std::string error;
      if (rancha::files::saveManifest(rancha::pathFromUtf8(newFile.toStdString()), manifest, &error)) {
        if (QDir::cleanPath(newFile) != QDir::cleanPath(oldFile)) QFile::remove(oldFile);
      }
    }
  } catch (const std::exception&) {
  }
}

QString LibraryModel::renameFile(const QString& id, const QString& newNameRaw) {
  if (!repo_) return notOpen();
  const rancha::Item* item = find(id.toStdString());
  if (!item) return QStringLiteral("This item is no longer in the library.");
  if (!item->target || item->target->empty()) return QStringLiteral("This item has no file to rename.");
  const QString oldPath = QString::fromStdString(*item->target);
  const QString trimmed = newNameRaw.trimmed();
  if (trimmed.isEmpty()) return QStringLiteral("Type a new name.");
  if (trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\')) || trimmed == QLatin1String("..") ||
      trimmed == QLatin1String("."))
    return QStringLiteral("A name cannot contain a folder separator.");
  const QFileInfo oldInfo(oldPath);
  const QString newPath = QDir::cleanPath(oldInfo.absolutePath() + QLatin1Char('/') + trimmed);
  if (newPath == oldPath) return QStringLiteral("The name is unchanged.");
  if (!oldInfo.exists()) return QStringLiteral("The file no longer exists on disk: %1").arg(oldPath);
  const QFileInfo newInfo(newPath);
  if (newInfo.exists() && rancha::pathKey(newPath.toStdString()) != rancha::pathKey(oldPath.toStdString()))
    return QStringLiteral("A file named “%1” already exists here.").arg(trimmed);
  std::string moveError;
  if (!rancha::files::movePath(rancha::pathFromUtf8(oldPath.toStdString()), rancha::pathFromUtf8(newPath.toStdString()),
                               &moveError))
    return QStringLiteral("Could not rename the file: %1").arg(QString::fromStdString(moveError));
  // Rename updates the item and every child whose path was inside a renamed folder.
  const std::string oldStd = oldPath.toStdString();
  const std::string newStd = newPath.toStdString();
  const QString oldScanName = QString::fromStdString(rancha::nameFromPath(oldStd, oldInfo.isDir()));
  const bool autoName = QString::fromStdString(item->name) == oldScanName;
  const QString newScanName = QString::fromStdString(rancha::nameFromPath(newStd, oldInfo.isDir()));
  std::vector<rancha::FileRecordUpdate> updates;
  QJsonArray undoEntries;
  for (const rancha::Item& candidate : items_) {
    if (!candidate.target || candidate.target->empty()) continue;
    const std::string& target = *candidate.target;
    std::string nextTarget;
    if (target == oldStd) nextTarget = newStd;
    else if (rancha::isUnderFolder(target, oldStd)) nextTarget = newStd + target.substr(oldStd.size());
    else continue;
    rancha::FileRecordUpdate update;
    update.id = candidate.id;
    update.target = nextTarget;
    if (candidate.id == item->id && autoName) update.name = newScanName.toStdString();
    update.fileState = "available";
    update.missingSince = 0;
    updates.push_back(update);
    QJsonObject undo;
    undo[QStringLiteral("id")] = QString::fromStdString(candidate.id);
    undo[QStringLiteral("from")] = QString::fromStdString(target);
    undo[QStringLiteral("to")] = QString::fromStdString(nextTarget);
    if (candidate.id == item->id) {
      undo[QStringLiteral("oldName")] = QString::fromStdString(candidate.name);
      undo[QStringLiteral("newName")] = autoName ? newScanName : QString::fromStdString(candidate.name);
    }
    undoEntries.append(undo);
  }
  try {
    repo_->updateFileRecords(updates);
  } catch (const std::exception& error) {
    std::string rollbackError;
    rancha::files::movePath(rancha::pathFromUtf8(newStd), rancha::pathFromUtf8(oldStd), &rollbackError);
    return QString::fromUtf8(error.what());
  }
  rewriteManifestsForPath(oldPath, newPath, autoName ? newScanName : QString());
  QJsonObject operation;
  operation[QStringLiteral("type")] = QStringLiteral("move");
  operation[QStringLiteral("label")] = QStringLiteral("Rename “%1” to “%2”").arg(QFileInfo(oldPath).fileName(), trimmed);
  operation[QStringLiteral("entries")] = undoEntries;
  operation[QStringLiteral("at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
  pushUndo(operation);
  refresh();
  if (SongListModel* songs = SongListModel::instance()) songs->reload();
  setStatus(QStringLiteral("Renamed to “%1”.").arg(trimmed));
  addActivity(QStringLiteral("rename"), QStringLiteral("Renamed “%1” to “%2”").arg(QFileInfo(oldPath).fileName(), trimmed));
  return {};
}

QString LibraryModel::moveFileTo(const QString& id, const QString& destinationFolder) {
  return moveCopyAsync(QStringList{id}, QString(), destinationFolder, false,
                       QStringLiteral("move-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
}

QString LibraryModel::undoFileOperation() {
  if (!repo_) return notOpen();
  if (undoStack_.isEmpty()) return QStringLiteral("Nothing to undo.");
  const QJsonObject operation = undoStack_.last().toObject();
  const QString type = operation.value(QStringLiteral("type")).toString();
  if (type == QLatin1String("move")) {
    const QJsonArray entries = operation.value(QStringLiteral("entries")).toArray();
    std::vector<rancha::FileRecordUpdate> updates;
    struct Moved {
      QString from;
      QString to;
      QString id;
      QString newName;
      bool hasNames = false;
    };
    std::vector<Moved> moved;
    for (const QJsonValue& value : entries) {
      const QJsonObject map = value.toObject();
      Moved m;
      m.from = map.value(QStringLiteral("from")).toString();
      m.to = map.value(QStringLiteral("to")).toString();
      m.id = map.value(QStringLiteral("id")).toString();
      if (map.contains(QStringLiteral("oldName"))) {
        m.hasNames = true;
        m.newName = map.value(QStringLiteral("oldName")).toString();
      }
      moved.push_back(m);
    }
    std::vector<int> topmost;
    for (int i = 0; i < static_cast<int>(moved.size()); ++i) {
      bool nested = false;
      for (int j = 0; j < static_cast<int>(moved.size()); ++j) {
        if (i == j) continue;
        const std::string ti = moved[i].to.toStdString();
        const std::string tj = moved[j].to.toStdString();
        if (ti == tj) {
          if (j < i) nested = true;
        } else if (rancha::isUnderFolder(ti, tj)) {
          nested = true;
        }
        if (nested) break;
      }
      if (!nested) topmost.push_back(i);
    }
    struct Undone {
      int top = 0;
      QString from;
      QString to;
    };
    std::vector<Undone> undone;
    int failed = 0;
    for (int index : topmost) {
      const Moved& top = moved[index];
      if (!QFileInfo::exists(top.to) || QFileInfo::exists(top.from)) {
        ++failed;
        continue;
      }
      std::string moveError;
      if (!rancha::files::movePath(rancha::pathFromUtf8(top.to.toStdString()),
                                   rancha::pathFromUtf8(top.from.toStdString()), &moveError)) {
        ++failed;
        continue;
      }
      undone.push_back({index, top.from, top.to});
    }
    // Update every item inside each moved-back unit, not just its root path.
    for (const Undone& u : undone) {
      const std::string topTo = u.to.toStdString();
      for (const Moved& m : moved) {
        const std::string toStd = m.to.toStdString();
        if (toStd != topTo && !rancha::isUnderFolder(toStd, topTo)) continue;
        rancha::FileRecordUpdate update;
        update.id = m.id.toStdString();
        update.target = m.from.toStdString();
        if (m.hasNames) update.name = m.newName.toStdString();
        update.fileState = "available";
        update.missingSince = 0;
        updates.push_back(update);
      }
    }
    if (!updates.empty()) {
      try {
        repo_->updateFileRecords(updates);
      } catch (const std::exception& error) {
        for (auto it = undone.rbegin(); it != undone.rend(); ++it) {
          std::string ignored;
          rancha::files::movePath(rancha::pathFromUtf8(it->from.toStdString()),
                                  rancha::pathFromUtf8(it->to.toStdString()), &ignored);
        }
        return QString::fromUtf8(error.what());
      }
    }
    for (const Undone& u : undone) {
      const Moved& top = moved[u.top];
      rewriteManifestsForPath(u.to, u.from, top.hasNames ? top.newName : QString());
    }
    undoStack_.removeLast();
    saveUndoStack();
    emit fileUndoChanged();
    refresh();
    if (SongListModel* songs = SongListModel::instance()) songs->reload();
    setStatus(failed == 0 ? QStringLiteral("Undid the last file operation.")
                          : QStringLiteral("Undid the operation (%1 could not be moved back).").arg(failed));
    addActivity(QStringLiteral("undo"), QStringLiteral("Undid “%1”").arg(operation.value(QStringLiteral("label")).toString()));
    return failed == 0 ? QString() : QStringLiteral("%1 file(s) could not be moved back.").arg(failed);
  }
  if (type == QLatin1String("trash")) {
    const QJsonArray ids = operation.value(QStringLiteral("entryIds")).toArray();
    QStringList problems;
    for (const QJsonValue& value : ids) {
      const QString problem = restoreTrash(value.toString());
      if (!problem.isEmpty()) problems << problem;
    }
    undoStack_.removeLast();
    saveUndoStack();
    emit fileUndoChanged();
    return problems.join(QLatin1Char(' '));
  }
  undoStack_.removeLast();
  saveUndoStack();
  emit fileUndoChanged();
  return QStringLiteral("Unknown operation.");
}
