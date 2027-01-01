#include "LibraryModel.h"
#include "AutoCoverProvider.h"
#include "SongListModel.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <functional>

#include "GameRunner.h"
#include "ReaderAccess.h"
#include "SettingsAccess.h"
#include "ThemeBridge.h"
#include "rancha/cover.h"
#include "rancha/data_paths.h"
#include "rancha/launch.h"
#include "rancha/sample_library.h"
#include "rancha/settings.h"

LibraryModel::LibraryModel(QObject* parent) : QAbstractListModel(parent) {
  musicScanPool_.setMaxThreadCount(1);
  syncPool_.setMaxThreadCount(1);
  fileOpPool_.setMaxThreadCount(1);
  filePreviewPool_.setMaxThreadCount(2);
  syncWatcher_ = new QFileSystemWatcher(this);
  syncTimer_ = new QTimer(this);
  syncTimer_->setSingleShot(true);
  syncTimer_->setInterval(1500);  // a copy of many files settles first
  connect(syncWatcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString& dir) {
    const QStringList roots = syncDirRoots_.value(QDir::cleanPath(dir));
    if (roots.isEmpty()) return;
    for (const QString& root : roots) syncPendingRoots_.insert(root);
    syncTimer_->start();
  });
  connect(syncTimer_, &QTimer::timeout, this, [this] { runPendingSync(); });
  // A safety reconciliation pass: file-system watches can miss events (renames, network mounts, a watcher
  // limit), so every watched folder is checked again once a minute.
  syncPeriodicTimer_ = new QTimer(this);
  syncPeriodicTimer_->setInterval(60000);
  connect(syncPeriodicTimer_, &QTimer::timeout, this, &LibraryModel::rescanAddedFolders);
  syncPeriodicTimer_->start();
  trash_ = std::make_unique<rancha::files::TrashStore>(rancha::files::managedRoot());
  loadActivityLog();
  loadUndoStack();
  FolderImport::Hooks hooks;
  hooks.existingKeys = [this] { return repo_ ? repo_->existingTargets() : std::unordered_set<std::string>{}; };
  hooks.importTree = [this](const std::optional<std::string>& parentId, const std::vector<rancha::ImportNode>& nodes,
                            const FolderImport::ImportSource& source) {
    if (!repo_) throw std::runtime_error("The library is not open, so nothing can be added (this is the sample library).");
    std::unordered_set<std::string> before;
    for (const rancha::Item& item : items_) {
      if (item.kind == rancha::ItemKind::Collection && item.parentId == parentId) before.insert(item.id);
    }
    const auto result = repo_->importTree(parentId, nodes);
    refresh();
    rememberImportedFolder(source, parentId, before);
    return result;
  };
  folderImport_ = new FolderImport(std::move(hooks), this);
  connect(folderImport_, &FolderImport::imported, this, &LibraryModel::setStatus);
  connect(folderImport_, &FolderImport::imported, this,
          [this] { emit folderImported(folderImport_->folderPath()); });  // before the queue moves on

  // "Add Steam games" (R10c): each game points at steam://rungameid/<id>; the cover Steam keeps is copied in.
  SteamImport::Hooks steamHooks;
  steamHooks.existingKeys = [this] { return repo_ ? repo_->existingTargets() : std::unordered_set<std::string>{}; };
  steamHooks.addGames = [this](const std::vector<SteamImport::Pick>& picks) {
    if (!repo_) throw std::runtime_error("The library is not open, so nothing can be added (this is the sample library).");
    auto known = repo_->existingTargets();
    int added = 0;
    for (const SteamImport::Pick& pick : picks) {
      if (!known.insert(rancha::pathKey(pick.link)).second) continue;  // already in the library
      rancha::NewItem item;
      item.kind = rancha::ItemKind::Launchable;
      item.name = pick.name;
      item.target = pick.link;
      if (pick.coverPath && covers_) {
        QImage image(QString::fromStdString(*pick.coverPath));
        if (!image.isNull()) {
          if (image.width() > 600 || image.height() > 900)
            image = image.scaled(600, 900, Qt::KeepAspectRatio, Qt::SmoothTransformation);
          QByteArray bytes;
          QBuffer buffer(&bytes);
          buffer.open(QIODevice::WriteOnly);
          if (image.save(&buffer, "JPG", 90)) {
            try {
              item.coverFile = covers_->add(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
            } catch (const std::exception&) {
              // no cover: the game is still added
            }
          }
        }
      }
      repo_->createItem(item);
      ++added;
    }
    refresh();
    return added;
  };
  steamImport_ = new SteamImport(std::move(steamHooks), this);
  connect(steamImport_, &SteamImport::imported, this, &LibraryModel::setStatus);

  BackupBridge::Hooks backupHooks;
  backupHooks.available = [this] { return repo_ != nullptr; };
  backupHooks.source = [this] {
    return rancha::BackupSource{[this](const std::string& file) { repo_->snapshotTo(file); },
                                 [this] { return repo_->countItems(); }};
  };
  backup_ = new BackupBridge(std::move(backupHooks), this);

  ReaderBridge::Hooks readerHooks;
  readerHooks.item = [this](const std::string& id) -> std::optional<rancha::Item> {
    const auto found = byId_.find(id);
    if (found == byId_.end()) return std::nullopt;
    return items_[found->second];
  };
  readerHooks.readingState = [this](const std::string& id) -> std::optional<rancha::ReadingState> {
    if (!repo_) return std::nullopt;
    try {
      return repo_->getReadingState(id);
    } catch (const std::exception&) {
      return std::nullopt;
    }
  };
  readerHooks.saveReadingState = [this](const std::string& id, const rancha::ReadingState& state) {
    if (!repo_) return;
    try {
      repo_->saveReadingState(id, state);
    } catch (const std::exception& error) {
      qWarning("Could not save the reading position: %s", error.what());
    }
  };
  readerHooks.convertToChapters = [this](const std::string& id, const std::vector<rancha::Chapter>& chapters, int resumePage,
                                         const std::string& resumeDirection, const std::optional<std::string>& keepCover) {
    if (!repo_) throw std::runtime_error("The library is not open, so this comic cannot be split into chapters.");
    repo_->convertToChapters(id, chapters, resumePage, resumeDirection, keepCover);
  };
  readerHooks.saveCover = [this](const QImage& image) -> std::optional<std::string> {
    if (!covers_ || image.isNull()) return std::nullopt;
    QImage canvas = image;
    if (canvas.width() > 600 || canvas.height() > 900)
      canvas = canvas.scaled(600, 900, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!canvas.save(&buffer, "JPG", 90)) return std::nullopt;
    try {
      return covers_->add(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
    } catch (const std::exception&) {
      return std::nullopt;
    }
  };
  readerHooks.libraryChanged = [this] { refresh(); };
  reader_ = new ReaderBridge(std::move(readerHooks), this);
  setActiveReaderBridge(reader_);
  connect(reader_, &ReaderBridge::closed, this, [this] { refresh(); });
  connect(reader_, &ReaderBridge::converted, this, [this](const QString& id, const QString& name) {
    setStatus(QStringLiteral("“%1” has several chapters. Each one is an item now; open the one you want.").arg(name));
    open(id);
  });
  connect(reader_, &ReaderBridge::openFailed, this, [this](const QString& message) {
    setStatus(QStringLiteral("Could not open the book: %1").arg(message));
  });

  try {
    gameStats_ = std::make_unique<rancha::GameStatsStore>(rancha::dataPaths().gameStats());
  } catch (const std::exception&) {
    gameStats_.reset();  // no data folder: playtime is not kept
  }
  connect(&GameRunner::instance(), &GameRunner::itemStarted, this, [this](const QString& id) {
    if (!gameStartedMs_.contains(id)) gameStartedMs_.insert(id, QDateTime::currentMSecsSinceEpoch());
    setItemRunning(id, true);
  });
  connect(&GameRunner::instance(), &GameRunner::itemFinished, this, [this](const QString& id) {
    recordGameSession(id);
    setItemRunning(id, false);
  });

  // The sort chosen in the top bar is a saved setting (settings.json "sort"); the installed-first grouping
  // is applied on top of it in rebuild().
  if (auto* store = sharedSettingsStoreOrNull()) sort_ = rancha::sortModeFromString(store->get().sort);

  loadLibrary();
}

int LibraryModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(view_.size()); }

QHash<int, QByteArray> LibraryModel::roleNames() const {
  return {{IdRole, "itemId"},         {NameRole, "name"},          {KindRole, "kind"},
          {IsFolderRole, "isFolder"}, {HueRole, "hue"},            {FavoriteRole, "isFavorite"},
          {DoneRole, "isDone"},       {InitialsRole, "initials"},  {TopColorRole, "topColor"},
          {BottomColorRole, "bottomColor"}, {GlowColorRole, "glowColor"}, {TagsRole, "tags"},
          {CountRole, "childCount"}, {SubtitleRole, "subtitle"}, {LocationRole, "location"},
          {CoverUrlRole, "coverUrl"}, {TargetRole, "target"},  {ParentIdRole, "parentId"},
          {ProtectedRole, "isProtected"}, {SelectedRole, "isSelected"}, {MissingRole, "isMissing"},
          {StoreRole, "store"}, {StoreNotInstalledRole, "storeNotInstalled"}, {RunningRole, "isRunning"},
          {GroupKeyRole, "groupKey"}, {ShortcutRole, "isShortcut"}};
}

namespace {
QString songCoverUrlFor(const QString& path) {
  if (path.isEmpty()) return {};
  return QStringLiteral("image://rancha-songcover/") + QString::fromLatin1(QUrl::toPercentEncoding(path));
}

QVariantMap audioSongInfo(const rancha::Item& item) {
  if (item.kind != rancha::ItemKind::Audio) return {};
  if (SongListModel* songs = SongListModel::instance()) return songs->songById(QString::fromStdString(item.id));
  return {};
}

QString audioSubtitle(const QVariantMap& song) {
  const QString artist = song.value(QStringLiteral("artist")).toString();
  const QString album = song.value(QStringLiteral("album")).toString();
  if (!artist.isEmpty() && !album.isEmpty()) return artist + QStringLiteral(" · ") + album;
  return !artist.isEmpty() ? artist : album;
}
}  // namespace

QVariant LibraryModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(view_.size())) return {};
  const std::size_t at = view_[static_cast<std::size_t>(index.row())];
  const rancha::Item& raw = items_[at];
  const rancha::Item item = displayItem(raw);
  const bool shortcut = raw.shortcutOf.has_value();
  const QVariantMap song = audioSongInfo(item);
  const QString songTitle = song.value(QStringLiteral("title")).toString();
  const QString displayName = (role == NameRole || role == Qt::DisplayRole) && !songTitle.isEmpty()
                                  ? songTitle
                                  : QString::fromStdString(item.name);
  switch (role) {
    case IdRole: return QString::fromStdString(raw.id);
    case NameRole: case Qt::DisplayRole: return displayName;
    case KindRole: return QString::fromLatin1(rancha::toString(item.kind));
    case IsFolderRole: return item.kind == rancha::ItemKind::Collection;
    case HueRole: return item.hue;
    case FavoriteRole: return item.isFavorite;
    case DoneRole: return item.isDone;
    case InitialsRole: return QString::fromStdString(rancha::initials(displayName.toStdString()));
    case TopColorRole: return ThemeBridge::toQt(rancha::coverColors(item.hue).top);
    case BottomColorRole: return ThemeBridge::toQt(rancha::coverColors(item.hue).bottom);
    case GlowColorRole: return ThemeBridge::toQt(rancha::coverColors(item.hue).glow);
    case TagsRole: {
      QStringList tags;
      for (const auto& t : item.tags) tags << QString::fromStdString(t);
      return tags;
    }
    case CountRole: {
      const auto it = counts_.find(shortcut ? item.id : raw.id);
      return it == counts_.end() ? 0 : it->second;
    }
    case LocationRole: return QString::fromStdString(rancha::locationOf(items_, byId_, at));
    case CoverUrlRole: {
      if (item.coverFile) return coverUrl(QString::fromStdString(*item.coverFile));
      const StoreUiState state = storeStateFor(item);
      if (!state.cover.isEmpty()) return state.cover;
      // A song without a chosen cover shows its embedded cover, like the Music page.
      if (!song.isEmpty() && song.value(QStringLiteral("hasCover")).toBool()) {
        const QString url = songCoverUrlFor(song.value(QStringLiteral("path")).toString());
        if (!url.isEmpty()) return url;
      }
      return AutoCoverProvider::urlFor(item);  // R8: a book/video without a chosen cover shows its first page/frame
    }
    case TargetRole: return item.target ? QString::fromStdString(*item.target) : QString();
    case ParentIdRole: return raw.parentId ? QString::fromStdString(*raw.parentId) : QString();
    case ProtectedRole: return !shortcut && rancha::isProtectedSection(raw.id, raw.parentId);
    case SelectedRole: return selection_.ids.count(raw.id) > 0;
    case MissingRole: return missingIds_.count(raw.id) > 0 || (shortcut && missingIds_.count(item.id) > 0);
    case StoreRole: return storeStateFor(item).store;
    case StoreNotInstalledRole: return storeStateFor(item).notInstalled;
    case RunningRole: return runningIds_.contains(QString::fromStdString(shortcut ? item.id : raw.id));
    case GroupKeyRole: return index.row() < static_cast<int>(rowGroupKeys_.size()) ? rowGroupKeys_[index.row()] : QString();
    case ShortcutRole: return shortcut;
    case SubtitleRole: {
      // A song shows its artist / album like in the Music page, in every view (All, Recent, Favorites, folders).
      if (item.kind == rancha::ItemKind::Audio) {
        const QString sub = audioSubtitle(song);
        if (!sub.isEmpty()) return sub;
      }
      // In a flat list (search, filters, All / Favorites / Recent) the line says where the item lives.
      if (flat_) return QString::fromStdString(rancha::locationOf(items_, byId_, at));
      if (item.kind == rancha::ItemKind::Collection) {
        const auto it = counts_.find(item.id);
        const int n = it == counts_.end() ? 0 : it->second;
        return n == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(n);
      }
      return QString();  // the Electron cards show NO kind label (owner's choice); only folders say "N items"
    }
    default: return {};
  }
}

QVariantMap LibraryModel::cardAt(int row) const {
  QVariantMap map;
  if (row < 0 || row >= static_cast<int>(view_.size())) return map;
  const QModelIndex idx = index(row, 0);
  auto put = [&](const char* name, int role) { map.insert(QString::fromLatin1(name), data(idx, role)); };
  put("id", IdRole);
  put("name", NameRole);
  put("kind", KindRole);
  put("initials", InitialsRole);
  put("subtitle", SubtitleRole);
  put("coverUrl", CoverUrlRole);
  put("topColor", TopColorRole);
  put("bottomColor", BottomColorRole);
  put("glowColor", GlowColorRole);
  put("isFolder", IsFolderRole);
  put("isFavorite", FavoriteRole);
  put("isSelected", SelectedRole);
  put("isMissing", MissingRole);
  put("storeNotInstalled", StoreNotInstalledRole);
  put("isRunning", RunningRole);
  put("isShortcut", ShortcutRole);
  return map;
}

void LibraryModel::refreshAudioMetadata() {
  if (!query_.trimmed().isEmpty()) {
    rebuild();  // the song tags an active search matches just changed
    return;
  }
  if (view_.empty()) return;
  emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1),
                   {NameRole, InitialsRole, CoverUrlRole, SubtitleRole});
}

QString LibraryModel::viewType() const {
  switch (viewType_) {
    case rancha::ViewType::All: return QStringLiteral("all");
    case rancha::ViewType::Favorites: return QStringLiteral("favorites");
    case rancha::ViewType::Recent: return QStringLiteral("recent");
    case rancha::ViewType::Folder: break;
  }
  return QStringLiteral("folder");
}

QVariantList LibraryModel::breadcrumb() const {
  QVariantList list;
  if (viewType_ != rancha::ViewType::Folder) return list;
  for (std::size_t i : rancha::pathTo(items_, currentId_)) {
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(items_[i].id);
    m[QStringLiteral("name")] = QString::fromStdString(items_[i].name);
    list.append(m);
  }
  return list;
}

QVariantList LibraryModel::sections() const {
  QVariantList list;
  for (std::size_t i : rancha::childrenOf(items_, "", rancha::SortMode::Custom)) {
    if (items_[i].kind != rancha::ItemKind::Collection) continue;  // only real collections become sidebar tabs
    QVariantMap m;
    m[QStringLiteral("id")] = QString::fromStdString(items_[i].id);
    m[QStringLiteral("name")] = QString::fromStdString(items_[i].name);
    m[QStringLiteral("hue")] = items_[i].hue;
    list.append(m);
  }
  return list;
}

QStringList LibraryModel::runningItemIds() const {
  QStringList list;
  for (const QString& id : runningIds_) list << id;
  return list;
}

bool LibraryModel::loadHidden() {
  hiddenKeys_.clear();
  hiddenEntries_.clear();
  try {
    QFile file(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().hiddenGames())));
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly)) {
      qWarning("Could not read the hidden games list: %s", qPrintable(file.errorString()));
      return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return false;
    const QJsonArray list = doc.object().value(QStringLiteral("hidden")).toArray();
    for (const QJsonValue& value : list) {
      const QJsonObject entry = value.toObject();
      const QString key = entry.value(QStringLiteral("key")).toString();
      const QString target = entry.value(QStringLiteral("target")).toString();
      if (key.isEmpty() || target.isEmpty() || hiddenKeys_.contains(key)) continue;
      hiddenKeys_.insert(key);
      QVariantMap map;
      map[QStringLiteral("key")] = key;
      map[QStringLiteral("name")] = entry.value(QStringLiteral("name")).toString();
      map[QStringLiteral("target")] = target;
      map[QStringLiteral("store")] = entry.value(QStringLiteral("store")).toString();
      map[QStringLiteral("cover")] = entry.value(QStringLiteral("cover")).toString();
      map[QStringLiteral("itemId")] = entry.value(QStringLiteral("itemId")).toString();
      hiddenEntries_.append(map);
    }
  } catch (const std::exception& error) {
    qWarning("Could not read the hidden games list: %s", error.what());
    return false;
  }
  return true;
}

bool LibraryModel::saveHidden(QString* error) {
  try {
    const auto paths = rancha::dataPaths();
    QJsonArray list;
    for (const QVariant& value : hiddenEntries_) {
      const QVariantMap map = value.toMap();
      QJsonObject entry;
      entry[QStringLiteral("key")] = map.value(QStringLiteral("key")).toString();
      entry[QStringLiteral("name")] = map.value(QStringLiteral("name")).toString();
      entry[QStringLiteral("target")] = map.value(QStringLiteral("target")).toString();
      entry[QStringLiteral("store")] = map.value(QStringLiteral("store")).toString();
      entry[QStringLiteral("cover")] = map.value(QStringLiteral("cover")).toString();
      entry[QStringLiteral("itemId")] = map.value(QStringLiteral("itemId")).toString();
      list.append(entry);
    }
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("hidden")] = list;
    const QString path = QString::fromStdString(rancha::utf8Of(paths.hiddenGames()));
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

std::vector<rancha::Item> LibraryModel::withoutHidden(std::vector<rancha::Item> items) {
  if (hiddenKeys_.isEmpty()) return items;
  std::vector<rancha::Item> visible;
  visible.reserve(items.size());
  for (auto& item : items) {
    const bool hidable = item.kind == rancha::ItemKind::Launchable && item.target && !item.target->empty() &&
                         !rancha::isProtectedSection(item.id, item.parentId);
    if (!hidable) {
      visible.push_back(std::move(item));
      continue;
    }
    const QString key = QString::fromStdString(rancha::pathKey(*item.target));
    if (!hiddenKeys_.contains(key)) {
      visible.push_back(std::move(item));
      continue;
    }
    // Keep the saved entry in step with the library item (a rename or a store cover that arrived later).
    for (QVariant& value : hiddenEntries_) {
      QVariantMap entry = value.toMap();
      if (entry.value(QStringLiteral("key")).toString() != key) continue;
      entry[QStringLiteral("name")] = QString::fromStdString(item.name);
      entry[QStringLiteral("target")] = QString::fromStdString(*item.target);
      entry[QStringLiteral("itemId")] = QString::fromStdString(item.id);
      const StoreUiState state = storeStateFor(item);
      if (!state.store.isEmpty()) entry[QStringLiteral("store")] = state.store;
      if (!state.cover.isEmpty()) entry[QStringLiteral("cover")] = state.cover;
      value = entry;
      break;
    }
  }
  return visible;
}

void LibraryModel::setItemRunning(const QString& id, bool running) {
  if (id.isEmpty()) return;
  if (running) {
    if (runningIds_.contains(id)) return;
    runningIds_.insert(id);
  } else if (!runningIds_.remove(id)) {
    return;
  }
  const int row = rowOf(id);
  if (row >= 0) emit dataChanged(index(row), index(row), {RunningRole});
  emit bigPictureChanged();
  emit runningChanged();
}

LibraryModel::StoreUiState LibraryModel::storeStateFor(const rancha::Item& item) const {
  if (!item.target) return {};
  const auto found = storeStates_.constFind(QString::fromStdString(*item.target));
  return found == storeStates_.constEnd() ? StoreUiState{} : *found;
}

QStringList LibraryModel::selectedTags() const {
  QStringList list;
  for (const auto& tag : tags_) list << QString::fromStdString(tag);
  return list;
}

std::optional<std::string> LibraryModel::tabRootId() const {
  if (viewType_ != rancha::ViewType::Folder || currentId_.empty()) return std::nullopt;
  const auto found = byId_.find(currentId_);
  if (found == byId_.end()) return std::nullopt;
  const rancha::Item* item = &items_[found->second];
  for (int guard = 0; item->parentId && guard < 128; ++guard) {
    const auto parent = byId_.find(*item->parentId);
    if (parent == byId_.end()) break;
    item = &items_[parent->second];
  }
  if (item->kind != rancha::ItemKind::Collection) return std::nullopt;
  return item->id;
}

bool LibraryModel::tabSearch() const { return tabRootId().has_value(); }

QString LibraryModel::searchPlaceholder() const {
  const auto root = tabRootId();
  if (!root) return QStringLiteral("Search");
  const auto found = byId_.find(*root);
  if (found == byId_.end()) return QStringLiteral("Search");
  if (*root == "games") return QStringLiteral("Search in games");
  if (*root == "video") return QStringLiteral("Search in videos");
  if (*root == "reading") return QStringLiteral("Search in reading");
  if (*root == "apps") return QStringLiteral("Search in apps");
  if (*root == "music") return QStringLiteral("Search in musics");
  const QString name = QString::fromStdString(items_[found->second].name).trimmed();
  if (name.isEmpty()) return QStringLiteral("Search");
  return QStringLiteral("Search in ") + name.toLower();
}

QStringList LibraryModel::availableStores() const {
  QStringList stores;
  for (auto it = storeStates_.constBegin(); it != storeStates_.constEnd(); ++it) {
    const QString name = it.value().store.trimmed();
    if (!name.isEmpty() && !stores.contains(name, Qt::CaseInsensitive)) stores << name;
  }
  std::sort(stores.begin(), stores.end(), [](const QString& a, const QString& b) {
    return a.compare(b, Qt::CaseInsensitive) < 0;
  });
  return stores;
}

void LibraryModel::setGameFilter(const QString& value) {
  QString next = value.trimmed().toLower();
  if (next != QLatin1String("installed") && next != QLatin1String("emulated")) next = QStringLiteral("all");
  if (next == gameFilter_) return;
  gameFilter_ = next;
  rebuild();
  emit gameFilterChanged();
}

QString LibraryModel::groupLabel(const QString& key) const {
  for (const QVariant& entry : groups_) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("key")).toString() == key) return map.value(QStringLiteral("label")).toString();
  }
  return {};
}

QString LibraryModel::groupKind(const QString& key) const {
  for (const QVariant& entry : groups_) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("key")).toString() == key) return map.value(QStringLiteral("kind")).toString();
  }
  return {};
}

int LibraryModel::groupCount(const QString& key) const {
  for (const QVariant& entry : groups_) {
    const QVariantMap map = entry.toMap();
    if (map.value(QStringLiteral("key")).toString() == key) return map.value(QStringLiteral("count")).toInt();
  }
  return 0;
}

void LibraryModel::setSortMode(const QString& value) {
  const auto mode = rancha::sortModeFromString(value.toStdString());
  if (mode == sort_) return;
  sort_ = mode;
  if (auto* store = sharedSettingsStoreOrNull()) {
    try {
      store->update(nlohmann::json{{"sort", std::string(rancha::toString(mode))}});
    } catch (const std::exception& error) {
      qWarning("Could not save the sort order: %s", error.what());
    }
  }
  rebuild();
  emit sortModeChanged();
}

void LibraryModel::setQuery(const QString& value) {
  if (value == query_) return;
  query_ = value;
  rebuild();
  emit queryChanged();
}

void LibraryModel::setSearchHere(bool value) {
  if (value == searchHere_) return;
  searchHere_ = value;
  rebuild();
  emit queryChanged();
}

void LibraryModel::toggleTag(const QString& tag) {
  const std::string wanted = tag.toStdString();
  const std::string lower = rancha::lowerAscii(wanted);
  const auto found = std::find_if(tags_.begin(), tags_.end(),
                                  [&](const std::string& t) { return rancha::lowerAscii(t) == lower; });
  if (found != tags_.end()) tags_.erase(found);
  else tags_.push_back(wanted);
  rebuild();
  emit queryChanged();
}

void LibraryModel::clearTags() {
  if (tags_.empty()) return;
  tags_.clear();
  rebuild();
  emit queryChanged();
}

bool LibraryModel::exists(const Place& place) const {
  return place.type != rancha::ViewType::Folder || place.folderId.empty() || byId_.count(place.folderId) > 0;
}

void LibraryModel::go(rancha::ViewType type, std::string folderId, bool record) {
  if (record) history_ = rancha::visit(history_, here(), Place{type, folderId}, std::equal_to<Place>{});
  viewType_ = type;
  currentId_ = std::move(folderId);
  // Like the Electron app's navigate(): a new place starts with an empty search and no tag filter.
  query_.clear();
  tags_.clear();
  searchHere_ = false;
  rebuild();
  emit locationChanged();
  emit queryChanged();
}

void LibraryModel::open(const QString& id) { go(rancha::ViewType::Folder, id.toStdString()); }
void LibraryModel::showAll() { go(rancha::ViewType::All, {}); }
void LibraryModel::showFavorites() { go(rancha::ViewType::Favorites, {}); }
void LibraryModel::showRecent() { go(rancha::ViewType::Recent, {}); }

void LibraryModel::openRow(int row) {
  if (row < 0 || row >= static_cast<int>(view_.size())) return;
  const rancha::Item& item = items_[view_[static_cast<std::size_t>(row)]];
  if (item.shortcutOf) {
    openShortcut(item);
    return;
  }
  if (item.kind == rancha::ItemKind::Collection) open(QString::fromStdString(item.id));
  else if (rancha::opensGameScreen(items_, byId_, item)) emit gameScreenRequested(QString::fromStdString(item.id));
  else launch(QString::fromStdString(item.id));
}

// A shortcut first shows the original's place (its parent folder, with the original selected) and then opens
// the original itself: enters a folder or launches the file / game screen, so the shortcut is not just a
// pointer to a folder. Everything needed is copied before navigating or launching (the library may refresh).
void LibraryModel::openShortcut(const rancha::Item& shortcut) {
  const rancha::Item* source = shortcutSource(shortcut);
  if (!source) {
    setStatus(QStringLiteral("The original item of this shortcut no longer exists."));
    return;
  }
  const std::string sourceId = source->id;
  const rancha::ItemKind kind = source->kind;
  const bool gameScreen = rancha::opensGameScreen(items_, byId_, *source);
  const QString pinId = QString::fromStdString(shortcut.id);
  const QString originalId = QString::fromStdString(sourceId);
  showInFolder(pinId);
  if (kind == rancha::ItemKind::Collection) open(originalId);
  else if (gameScreen) emit gameScreenRequested(originalId);
  else launch(originalId);
}

void LibraryModel::back() {
  const auto step = rancha::stepBack(history_, here(), [this](const Place& place) { return exists(place); });
  if (!step) return;
  history_ = step->history;
  go(step->target.type, step->target.folderId, false);
}

void LibraryModel::forward() {
  const auto step = rancha::stepForward(history_, here(), [this](const Place& place) { return exists(place); });
  if (!step) return;
  history_ = step->history;
  go(step->target.type, step->target.folderId, false);
}

void LibraryModel::up() {
  if (viewType_ != rancha::ViewType::Folder) {
    open(QString());
    return;
  }
  if (currentId_.empty()) return;
  std::string parent;
  const auto found = byId_.find(currentId_);
  if (found != byId_.end() && items_[found->second].parentId) parent = *items_[found->second].parentId;
  open(QString::fromStdString(parent));
}

void LibraryModel::toggleFavorite(int row) {
  if (row < 0 || row >= static_cast<int>(view_.size())) return;
  toggleFavoriteById(QString::fromStdString(items_[view_[static_cast<std::size_t>(row)]].id));
}

void LibraryModel::loadLibrary() {
  closeLibrary();
  loadHidden();
  loadFolderTags();
  try {
    const auto paths = rancha::dataPaths();
    db_ = std::make_unique<rancha::db::Database>(paths.library());
    repo_ = std::make_unique<rancha::ItemRepository>(*db_);
    // The covers folder (pictures the user chose). It was never opened before, so saving a cover always failed.
    covers_ = std::make_unique<rancha::CoverStore>(paths.covers());
    libraryError_.clear();
    repo_->pruneShortcuts();
    auto items = repo_->listItems();
    // Repair libraries written by the old per-game import dialogs: it created launchables at the top level,
    // where they showed up as broken sidebar tabs. Put them inside the matching main section.
    {
      std::vector<std::string> toGames, toReading, toVideo, toMusic;
      for (const auto& item : items) {
        if (item.parentId || item.kind == rancha::ItemKind::Collection) continue;
        switch (item.kind) {
          case rancha::ItemKind::Launchable: toGames.push_back(item.id); break;
          case rancha::ItemKind::Readable: toReading.push_back(item.id); break;
          case rancha::ItemKind::Video: toVideo.push_back(item.id); break;
          case rancha::ItemKind::Audio: toMusic.push_back(item.id); break;
          default: break;
        }
      }
      bool changed = false;
      try {
        if (!toGames.empty()) { repo_->moveMany(toGames, std::string("games")); changed = true; }
        if (!toReading.empty()) { repo_->moveMany(toReading, std::string("reading")); changed = true; }
        if (!toVideo.empty()) { repo_->moveMany(toVideo, std::string("video")); changed = true; }
        if (!toMusic.empty()) { repo_->moveMany(toMusic, std::string("music")); changed = true; }
      } catch (const std::exception& error) {
        qWarning("Could not move old top-level games into their sections: %s", error.what());
      }
      if (changed) items = repo_->listItems();
    }
    // R8: drop automatic covers of items that no longer exist (autoCovers.ts sweeps when the library opens).
    std::vector<std::string> ids;
    ids.reserve(items.size());
    for (const auto& item : items) ids.push_back(item.id);
    AutoCoverProvider::sweep(ids);
    loadSyncSources();
    if (trash_) {
      trash_->load();
      trash_->purgeExpired(rancha::files::nowMs());
      refreshTrashState();
    }
    showItems(std::move(items));
    if (backup_) backup_->maybeRunAutoBackup();
  } catch (const std::exception& error) {
    closeLibrary();
    libraryError_ = QString::fromUtf8(error.what());
    qWarning("Could not open the library, showing the sample instead: %s", error.what());
    showItems(rancha::sampleItems(QDateTime::currentMSecsSinceEpoch()));
  }
  emit hiddenChanged();  // the hidden list may have changed on disk before this load
}

void LibraryModel::loadSample() {
  closeLibrary();
  showItems(rancha::sampleItems(QDateTime::currentMSecsSinceEpoch()));
}

void LibraryModel::loadStress(int count) {
  if (count < 1) count = 1;
  closeLibrary();
  showItems(rancha::stressItems(static_cast<std::size_t>(count), QDateTime::currentMSecsSinceEpoch()));
}

void LibraryModel::setStatus(const QString& text) {
  status_ = text;
  emit statusChanged();
}

void LibraryModel::clearStatus() { setStatus(QString()); }

void LibraryModel::refresh() {
  if (!repo_) return;
  try {
    items_ = withoutHidden(repo_->listItems());
  } catch (const std::exception& error) {
    qWarning("Could not read the library again: %s", error.what());
    return;
  }
  reindex();
  emit dataReset();
  rebuild();
  emit locationChanged();  // counts and names on the path may have changed
}

void LibraryModel::refreshKeepingView() {
  if (!repo_) return;
  if (view_.empty()) {
    refresh();
    return;
  }
  // Keep the displayed rows by id. A background update (metadata, tags, cover) changes fields only, so the view
  // does not need a model reset; emitting dataChanged repaints the cards and keeps the scroll position.
  std::vector<std::string> shownIds;
  shownIds.reserve(view_.size());
  for (const std::size_t at : view_) shownIds.push_back(items_[at].id);
  try {
    items_ = withoutHidden(repo_->listItems());
  } catch (const std::exception& error) {
    qWarning("Could not read the library again: %s", error.what());
    return;
  }
  reindex();
  std::vector<std::size_t> kept;
  kept.reserve(shownIds.size());
  for (const std::string& id : shownIds) {
    const auto found = byId_.find(id);
    if (found == byId_.end()) {
      refresh();  // something disappeared under us: fall back to a full rebuild
      return;
    }
    kept.push_back(found->second);
  }
  view_ = std::move(kept);
  emit dataChanged(index(0), index(static_cast<int>(view_.size()) - 1));
}

void LibraryModel::closeLibrary() {
  covers_.reset();
  repo_.reset();
  db_.reset();
}

void LibraryModel::showItems(std::vector<rancha::Item> items) {
  items_ = withoutHidden(std::move(items));
  reindex();
  history_ = {};  // another library: the old places mean nothing here
  emit dataReset();
  go(rancha::ViewType::Folder, {}, false);
}

void LibraryModel::rebuild() {
  rancha::ViewRequest request;
  request.type = viewType_;
  if (!currentId_.empty()) request.folderId = currentId_;
  request.query = query_.toStdString();
  // The genre tags of Games (the Filters button) apply only inside the Games section. Folder tags are
  // a separate thing (headers and order, below) and never hide items.
  const auto tabRoot = tabRootId();
  const bool gamesTab = tabRoot && *tabRoot == "games";
  if (gamesTab) request.filters.tags = tags_;
  // played / store are refined below on top of the name order (the core does not know game stats or stores).
  request.sort = (sort_ == rancha::SortMode::Played || sort_ == rancha::SortMode::Store) ? rancha::SortMode::Name : sort_;
  request.searchHere = searchHere_;
  if (tabRoot) request.searchScopeFolderId = tabRoot;
  // Audio rows are named after their file; let the search also see the song's own tags (title, artist, album)
  // wherever the library is searched (Home, Favorites, searches outside the Music page).
  if (SongListModel* songs = SongListModel::instance()) {
    request.songText = [songs](const std::string& id) -> std::optional<rancha::SongText> {
      const QVariantMap song = songs->songById(QString::fromStdString(id));
      if (song.isEmpty()) return std::nullopt;
      rancha::SongText text;
      text.title = song.value(QStringLiteral("title")).toString().toStdString();
      QString extra = song.value(QStringLiteral("artist")).toString();
      const QString album = song.value(QStringLiteral("album")).toString();
      if (!album.isEmpty()) {
        if (!extra.isEmpty()) extra += QLatin1Char(' ');
        extra += album;
      }
      text.extra = extra.toStdString();
      return text;
    };
  }
  auto result = rancha::buildView(items_, byId_, request);

  const bool globalSearch = !query_.trimmed().isEmpty() && !searchHere_ && !tabRoot;
  bool inGames = false;
  if (viewType_ == rancha::ViewType::Folder && !currentId_.empty() && !globalSearch) {
    std::string id = currentId_;
    for (int guard = 0; guard < 128 && !inGames; ++guard) {
      const auto found = byId_.find(id);
      if (found == byId_.end()) break;
      const rancha::Item& folder = items_[found->second];
      if (folder.id == "games") { inGames = true; break; }
      if (!folder.parentId) break;
      id = *folder.parentId;
    }
  }
  const bool grouping = inGames && viewType_ == rancha::ViewType::Folder && !globalSearch;
  // Video / Reading: the tags of the open folder put the tagged items under headers, untagged items last.
  bool inTagFolderSection = false;
  if (viewType_ == rancha::ViewType::Folder && !currentId_.empty() && !globalSearch && !result.flat) {
    const auto section = rancha::topSectionOf(items_, byId_, currentId_);
    if (section) {
      const std::string& sectionId = items_[*section].id;
      inTagFolderSection = sectionId == "video" || sectionId == "reading";
    }
  }

  // Game filter (All games / Installed / Emulated): independent from tags.
  // Only the Games section is filtered (its bar is hidden elsewhere), including searches inside Games.
  if (gameFilter_ != QLatin1String("all") && inGames) {
    result.items.erase(
        std::remove_if(result.items.begin(), result.items.end(),
                       [&](std::size_t index) {
                         const rancha::Item& item = items_[index];
                         if (item.kind != rancha::ItemKind::Launchable) return false;
                         if (gameFilter_ == QLatin1String("emulated")) {
                           const bool hasEmulator = item.emulator.has_value() && !item.emulator->empty();
                           const bool hasCore = item.core.has_value() && !item.core->empty();
                           return !(hasEmulator || hasCore);
                         }
                         // Installed: not a store-only entry and not a missing local file.
                         if (storeStateFor(item).notInstalled) return true;
                         if (missingIds_.count(item.id)) return true;
                         return false;
                       }),
        result.items.end());
  }

  // Store grouping helpers. Collections stay first, then the game tags in their chosen order (the built-in
  // Steam / Epic Games / Added manually are always there, custom tags can be added, reordered and removed),
  // and the games without a tag by their store (games added by hand under "Added manually").
  const QStringList stores = availableStores();
  const QStringList gameOrder = orderedGameTags();
  auto findCI = [](const QStringList& list, const QString& value) -> int {
    for (int i = 0; i < list.size(); ++i)
      if (list.at(i).compare(value, Qt::CaseInsensitive) == 0) return i;
    return -1;
  };
  auto canonicalGameLabel = [&](const QString& raw) -> QString {
    const QString wanted = raw.trimmed();
    const int at = findCI(gameOrder, wanted);
    return at >= 0 ? gameOrder.at(at) : wanted;
  };
  auto gameLabelFor = [&](const rancha::Item& item) -> QString {
    if (item.kind != rancha::ItemKind::Launchable) return {};
    const QString assigned = groupTagAssignments_.value(QString::fromStdString(item.id)).trimmed();
    if (!assigned.isEmpty()) return canonicalGameLabel(assigned);
    const QString store = storeStateFor(item).store.trimmed();
    if (store.isEmpty()) return QStringLiteral("Added manually");
    if (store.compare(QLatin1String("Steam"), Qt::CaseInsensitive) == 0) return QStringLiteral("Steam");
    if (store.compare(QLatin1String("Epic Games"), Qt::CaseInsensitive) == 0) return QStringLiteral("Epic Games");
    return store;
  };
  auto storeGroupFor = [&](const rancha::Item& item) -> QPair<QString, QString> {
    if (item.kind == rancha::ItemKind::Collection) return {QStringLiteral("__collections__"), QStringLiteral("Collections")};
    if (item.kind != rancha::ItemKind::Launchable) return {QStringLiteral("__other__"), QStringLiteral("Other")};
    const QString assigned = groupTagAssignments_.value(QString::fromStdString(item.id)).trimmed();
    const QString label = gameLabelFor(item);
    if (label.compare(QLatin1String("Added manually"), Qt::CaseInsensitive) == 0)
      return {QStringLiteral("__manual__"), QStringLiteral("Added manually")};
    if (label.compare(QLatin1String("Steam"), Qt::CaseInsensitive) == 0)
      return {QStringLiteral("__steam__"), QStringLiteral("Steam")};
    if (label.compare(QLatin1String("Epic Games"), Qt::CaseInsensitive) == 0)
      return {QStringLiteral("__epic__"), QStringLiteral("Epic Games")};
    const QString store = storeStateFor(item).store.trimmed();
    if (assigned.isEmpty() || (!store.isEmpty() && store.compare(label, Qt::CaseInsensitive) == 0) ||
        findCI(stores, label) >= 0) {
      QString storeLabel = label;
      const int at = findCI(stores, label);
      if (at >= 0) storeLabel = stores.at(at);
      return {QStringLiteral("store:") + storeLabel.toLower(), storeLabel};
    }
    return {QStringLiteral("__tag__:") + label.toLower(), label};
  };
  auto groupKindFor = [](const QString& key) -> QString {
    if (key == QLatin1String("__collections__")) return QStringLiteral("collections");
    if (key == QLatin1String("__manual__")) return QStringLiteral("manual");
    if (key == QLatin1String("__other__")) return QStringLiteral("other");
    if (key.startsWith(QLatin1String("__tag__:"))) return QStringLiteral("tag");
    return QStringLiteral("store");
  };
  auto gameOrderRank = [&](const QString& label) -> int {
    const int at = findCI(gameOrder, label);
    return at >= 0 ? at : gameOrder.size();
  };
  auto storeGroupCompare = [&](std::size_t a, std::size_t b) -> bool {
    const auto ga = storeGroupFor(items_[a]);
    const auto gb = storeGroupFor(items_[b]);
    auto category = [](const QString& key) -> int {
      if (key == QLatin1String("__collections__")) return 0;
      if (key == QLatin1String("__other__")) return 999;
      return 1;
    };
    const int ca = category(ga.first), cb = category(gb.first);
    if (ca != cb) return ca < cb;
    if (ca != 1) return false;
    const int ra = gameOrderRank(ga.second), rb = gameOrderRank(gb.second);
    if (ra != rb) return ra < rb;
    return QString::compare(ga.second, gb.second, Qt::CaseInsensitive) < 0;
  };

  // Store / tag sort (flat views too): groups in their order and games added by hand last.
  if (sort_ == rancha::SortMode::Store && !grouping) {
    std::stable_sort(result.items.begin(), result.items.end(), storeGroupCompare);
  }

  // Most played (game-stats.json): longest played first; never played games keep the name order at the end.
  if (sort_ == rancha::SortMode::Played) {
    const rancha::GameStatsStore* stats = gameStats_.get();
    auto seconds = [stats](const rancha::Item& item) -> std::int64_t {
      return stats ? stats->get(item.id).playSeconds : 0;
    };
    std::stable_sort(result.items.begin(), result.items.end(), [&](std::size_t a, std::size_t b) {
      const rancha::Item& ia = items_[a];
      const rancha::Item& ib = items_[b];
      const bool fa = ia.kind == rancha::ItemKind::Collection, fb = ib.kind == rancha::ItemKind::Collection;
      if (fa != fb) return fa;
      return seconds(ia) > seconds(ib);
    });
  }

  std::vector<QString> nextRowGroups;
  QVariantList nextGroups;
  bool nextGrouped = false;
  if (grouping) {
    std::stable_sort(result.items.begin(), result.items.end(), storeGroupCompare);
    // Installed-first inside each store group so a group stays together (unlike the old global partition).
    for (std::size_t i = 0; i < result.items.size();) {
      const QString key = storeGroupFor(items_[result.items[i]]).first;
      std::size_t j = i + 1;
      while (j < result.items.size() && storeGroupFor(items_[result.items[j]]).first == key) ++j;
      if (key != QLatin1String("__collections__") && key != QLatin1String("__manual__") &&
          key != QLatin1String("__other__")) {
        std::stable_partition(result.items.begin() + static_cast<std::ptrdiff_t>(i),
                              result.items.begin() + static_cast<std::ptrdiff_t>(j),
                              [&](std::size_t index) { return !storeStateFor(items_[index]).notInstalled; });
      }
      i = j;
    }
    nextGrouped = true;
    nextRowGroups.assign(result.items.size(), QString());
    for (std::size_t i = 0; i < result.items.size();) {
      const auto group = storeGroupFor(items_[result.items[i]]);
      std::size_t j = i + 1;
      while (j < result.items.size() && storeGroupFor(items_[result.items[j]]).first == group.first) ++j;
      QVariantMap entry;
      entry[QStringLiteral("key")] = group.first;
      entry[QStringLiteral("label")] = group.second;
      entry[QStringLiteral("kind")] = groupKindFor(group.first);
      entry[QStringLiteral("start")] = static_cast<int>(i);
      entry[QStringLiteral("count")] = static_cast<int>(j - i);
      nextGroups.append(entry);
      for (std::size_t k = i; k < j; ++k) nextRowGroups[k] = group.first;
      i = j;
    }
  } else if (inTagFolderSection) {
    // Video / Reading folder: the tags made for this folder group its items, in their chosen order; items
    // without a tag always come after the tagged ones (and no header appears while nothing is tagged yet).
    const QString folderId = QString::fromStdString(currentId_);
    QStringList order = folderTagDefs_.value(folderId);
    auto tagOf = [&](std::size_t index) -> QString {
      const rancha::Item& item = items_[index];
      if (item.kind == rancha::ItemKind::Collection) return {};
      const QString assigned = groupTagAssignments_.value(QString::fromStdString(item.id)).trimmed();
      if (assigned.isEmpty()) return {};
      const int at = findCI(order, assigned);
      return at >= 0 ? order.at(at) : assigned;
    };
    bool anyTagged = false;
    for (const std::size_t index : result.items) {
      const QString tag = tagOf(index);
      if (tag.isEmpty()) continue;
      anyTagged = true;
      if (findCI(order, tag) < 0) order << tag;
    }
    if (anyTagged) {
      auto rankOf = [&](std::size_t index) -> int {
        const QString tag = tagOf(index);
        if (tag.isEmpty()) return order.size();
        const int at = findCI(order, tag);
        return at >= 0 ? at : order.size();
      };
      std::stable_sort(result.items.begin(), result.items.end(), [&](std::size_t a, std::size_t b) {
        return rankOf(a) < rankOf(b);
      });
      nextGrouped = true;
      nextRowGroups.assign(result.items.size(), QString());
      for (std::size_t i = 0; i < result.items.size();) {
        const QString tag = tagOf(result.items[i]);
        std::size_t j = i + 1;
        while (j < result.items.size() && tagOf(result.items[j]) == tag) ++j;
        const QString key = tag.isEmpty() ? QStringLiteral("__untagged__") : QStringLiteral("tag:") + tag.toLower();
        QVariantMap entry;
        entry[QStringLiteral("key")] = key;
        entry[QStringLiteral("label")] = tag.isEmpty() ? QStringLiteral("Untagged") : tag;
        entry[QStringLiteral("kind")] = tag.isEmpty() ? QStringLiteral("untagged") : QStringLiteral("tag");
        entry[QStringLiteral("start")] = static_cast<int>(i);
        entry[QStringLiteral("count")] = static_cast<int>(j - i);
        nextGroups.append(entry);
        for (std::size_t k = i; k < j; ++k) nextRowGroups[k] = key;
        i = j;
      }
    }
  } else if (inGames && viewType_ == rancha::ViewType::Folder && !globalSearch) {
    // Not grouped only when global search is active; installed first still applies to search results.
    std::stable_partition(result.items.begin(), result.items.end(), [&](std::size_t index) {
      return !storeStateFor(items_[index]).notInstalled;
    });
  }

  const bool groupsChangedNow = (nextGrouped != grouped_) || (nextGroups != groups_);
  beginResetModel();
  view_ = std::move(result.items);
  rowGroupKeys_ = std::move(nextRowGroups);
  groups_ = std::move(nextGroups);
  grouped_ = nextGrouped;
  const QString title = QString::fromStdString(result.title);
  const bool changed = title != title_ || result.flat != flat_;
  title_ = title;
  flat_ = result.flat;
  endResetModel();
  if (changed) emit viewChanged();
  if (groupsChangedNow) emit groupsChanged();
}

void LibraryModel::reindex() {
  byId_ = rancha::indexById(items_);
  counts_.clear();
  for (const auto& item : items_) {
    if (item.parentId) ++counts_[*item.parentId];
  }
  allTags_.clear();
  for (const auto& entry : rancha::collectTags(items_)) {
    QVariantMap m;
    m[QStringLiteral("tag")] = QString::fromStdString(entry.tag);
    m[QStringLiteral("count")] = entry.count;
    allTags_.append(m);
  }
  updateMissing();  // a changed library: which files are gone now
}
