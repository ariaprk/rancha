#pragma once
#include <QAbstractListModel>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "FolderImport.h"
#include "SteamImport.h"
#include "BackupBridge.h"
#include "ReaderBridge.h"
#include "rancha/cover_store.h"
#include "rancha/database.h"
#include "rancha/game_stats.h"
#include "rancha/item.h"
#include "rancha/item_repository.h"
#include "rancha/library_files.h"
#include "rancha/library_query.h"
#include "rancha/library_view.h"
#include "rancha/nav_history.h"
#include "rancha/selection.h"
#include "rancha/video_progress.h"

class QFileSystemWatcher;
class QTimer;

// The items on screen, as a list for QML (grid or list views draw only what is visible).
// Q3: the data is the real library (library.db in the data folder, shared with the Electron app).
// When it cannot be opened, the invented sample library is shown and `libraryError` says why.
// Q5: what is shown is decided by rancha::buildView: one folder, or a flat list for a search, a tag filter,
// "All items", "Favorites" and "Recent".
// Q4 / R2: adding, editing, covers, move, delete, multi-select and the bulk changes (LibraryActions.cpp).
class LibraryModel : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(QString currentId READ currentId NOTIFY locationChanged)  // "" = top level
  Q_PROPERTY(QString viewType READ viewType NOTIFY locationChanged)   // folder | all | favorites | recent
  Q_PROPERTY(QVariantList breadcrumb READ breadcrumb NOTIFY locationChanged)  // [{id, name}] from the top down
  Q_PROPERTY(QVariantList sections READ sections NOTIFY dataReset)            // the top-level folders [{id, name, hue}]
  Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY sortModeChanged)
  // Single-select filter of the Games page: all | installed | emulated (independent from tags / stores).
  Q_PROPERTY(QString gameFilter READ gameFilter WRITE setGameFilter NOTIFY gameFilterChanged)
  // When the Games section is grouped by store, viewGroups is [{key, label, kind, start, count}] and
  // groupedView is true; both notify through groupsChanged().
  Q_PROPERTY(QVariantList viewGroups READ viewGroups NOTIFY groupsChanged)
  Q_PROPERTY(bool groupedView READ groupedView NOTIFY groupsChanged)
  Q_PROPERTY(int totalCount READ totalCount NOTIFY dataReset)  // all items in the library
  Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY locationChanged)        // the history has a place behind
  Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY locationChanged)  // a Back can be undone
  Q_PROPERTY(bool usingLibrary READ usingLibrary NOTIFY dataReset)     // false = sample or stress data
  Q_PROPERTY(QString libraryError READ libraryError NOTIFY dataReset)  // why the library could not be opened
  Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)              // the search box
  Q_PROPERTY(bool searchHere READ searchHere WRITE setSearchHere NOTIFY queryChanged)  // only inside the open folder
  Q_PROPERTY(bool tabSearch READ tabSearch NOTIFY locationChanged)                    // inside a top-level tab/section
  Q_PROPERTY(QString searchPlaceholder READ searchPlaceholder NOTIFY locationChanged) // "Search" or "Search in games"
  Q_PROPERTY(QStringList selectedTags READ selectedTags NOTIFY queryChanged)
  Q_PROPERTY(QVariantList allTags READ allTags NOTIFY dataReset)  // [{tag, count}], most used first
  Q_PROPERTY(QString title READ title NOTIFY viewChanged)         // "Favorites", "Search results for “x”"...
  Q_PROPERTY(bool flat READ flat NOTIFY viewChanged)              // a list of matches from many folders
  Q_PROPERTY(FolderImport* folderImport READ folderImport CONSTANT)  // the "Add a folder" dialog
  Q_PROPERTY(SteamImport* steamImport READ steamImport CONSTANT)     // the "Add Steam games" dialog (R10c)
  Q_PROPERTY(BackupBridge* backup READ backup CONSTANT)              // Settings > Backup (Q7)
  Q_PROPERTY(ReaderBridge* reader READ reader CONSTANT)              // the open comic / PDF (R6)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)     // a short message after a change ("Added 3 items.")
  Q_PROPERTY(bool canAdd READ canAdd NOTIFY locationChanged)      // adding works while a folder (or Home) is open
  Q_PROPERTY(QString folderName READ folderName NOTIFY locationChanged)  // "Home" or the open folder's name
  Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
  Q_PROPERTY(QStringList selectedIds READ selectedIds NOTIFY selectionChanged)  // in the order shown
  Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY hiddenChanged)              // hidden launchable items
  Q_PROPERTY(QStringList runningItemIds READ runningItemIds NOTIFY runningChanged)  // games started by Rancha
  // ---- file management, Trash, folder sync status and activity log
  Q_PROPERTY(QVariantList trashEntries READ trashEntries NOTIFY trashChanged)
  Q_PROPERTY(int trashCount READ trashCount NOTIFY trashChanged)
  Q_PROPERTY(QString trashSizeText READ trashSizeText NOTIFY trashChanged)
  Q_PROPERTY(QString trashRoot READ trashRoot CONSTANT)
  Q_PROPERTY(QString managedRootPath READ managedRootPath CONSTANT)
  Q_PROPERTY(QVariantList syncSourceList READ syncSourceList NOTIFY syncStatusChanged)
  Q_PROPERTY(QString syncSummary READ syncSummary NOTIFY syncStatusChanged)
  Q_PROPERTY(bool syncRunning READ syncRunning NOTIFY syncStatusChanged)
  Q_PROPERTY(QVariantList activityLogList READ activityLogList NOTIFY activityLogChanged)
  Q_PROPERTY(bool canUndoFileOperation READ canUndoFileOperation NOTIFY fileUndoChanged)
  Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY fileUndoChanged)
  Q_PROPERTY(bool fileBusy READ fileBusy NOTIFY fileBusyChanged)
  Q_PROPERTY(QString fileBusyText READ fileBusyText NOTIFY fileBusyChanged)

 public:
  enum Roles {
    IdRole = Qt::UserRole + 1,
    NameRole,
    KindRole,
    IsFolderRole,
    HueRole,
    FavoriteRole,
    DoneRole,
    InitialsRole,
    TopColorRole,
    BottomColorRole,
    GlowColorRole,
    TagsRole,
    CountRole,     // items directly inside (folders)
    SubtitleRole,  // the small text under the name (where the item lives, in a flat list)
    LocationRole,  // "Video › Anime" ("Home" at the top level)
    CoverUrlRole,  // file URL of the cover picture, "" for the placeholder
    TargetRole,
    ParentIdRole,
    ProtectedRole,  // one of the five main sections
    SelectedRole,
    MissingRole,  // its file or folder was not found
    StoreRole,             // "Steam" / "Epic Games" for games recognized by GameStoresBridge
    StoreNotInstalledRole, // owned in a connected store but not installed (shown faded)
    RunningRole,           // started by Rancha and still running (shown with a green "Playing" mark)
    GroupKeyRole,          // store group key while the Games section is grouped ("" otherwise)
    ShortcutRole           // a pin in a collection that points at an original item
  };
  explicit LibraryModel(QObject* parent = nullptr);
  ~LibraryModel() override;

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  QString currentId() const { return QString::fromStdString(currentId_); }
  QString viewType() const;
  QVariantList breadcrumb() const;
  QVariantList sections() const;
  QString sortMode() const { return QString::fromLatin1(rancha::toString(sort_)); }
  void setSortMode(const QString& value);

  QStringList availableStores() const;
  QString gameFilter() const { return gameFilter_; }
  void setGameFilter(const QString& value);
  QVariantList viewGroups() const { return groups_; }
  bool groupedView() const { return grouped_; }
  Q_INVOKABLE QString groupLabel(const QString& key) const;
  Q_INVOKABLE QString groupKind(const QString& key) const;
  Q_INVOKABLE int groupCount(const QString& key) const;
  int totalCount() const { return static_cast<int>(items_.size()); }
  bool canGoBack() const { return !history_.back.empty(); }
  bool canGoForward() const { return !history_.forward.empty(); }
  bool usingLibrary() const { return repo_ != nullptr; }
  QString libraryError() const { return libraryError_; }
  QString query() const { return query_; }
  void setQuery(const QString& value);
  bool searchHere() const { return searchHere_; }
  void setSearchHere(bool value);
  bool tabSearch() const;
  QString searchPlaceholder() const;
  QStringList selectedTags() const;
  QVariantList allTags() const { return allTags_; }
  QString title() const { return title_; }
  bool flat() const { return flat_; }
  FolderImport* folderImport() const { return folderImport_; }
  SteamImport* steamImport() const { return steamImport_; }
  BackupBridge* backup() const { return backup_; }
  ReaderBridge* reader() const { return reader_; }
  QString status() const { return status_; }
  bool fileBusy() const { return fileBusy_; }
  QString fileBusyText() const { return fileBusyText_; }
  bool canAdd() const { return viewType_ == rancha::ViewType::Folder; }
  QString folderName() const;
  int selectedCount() const { return static_cast<int>(selectedIds().size()); }
  QStringList selectedIds() const;
  int hiddenCount() const { return static_cast<int>(hiddenEntries_.size()); }
  QStringList runningItemIds() const;

  Q_INVOKABLE void open(const QString& id);       // enter a folder ("" = top level)
  Q_INVOKABLE void openRow(int row);              // enter the folder in this row, or start the item (launch)
  Q_INVOKABLE void back();                        // the place before (like a browser; deleted folders are skipped)
  Q_INVOKABLE void forward();                     // undo a Back
  Q_INVOKABLE void up();                          // the folder above the open one
  Q_INVOKABLE void showAll();                     // "All items"
  Q_INVOKABLE void showFavorites();
  Q_INVOKABLE void showRecent();
  Q_INVOKABLE void toggleTag(const QString& tag);  // add or remove a tag from the filter (any case)
  Q_INVOKABLE void clearTags();
  Q_INVOKABLE void toggleFavorite(int row);       // saved in the library (only in memory for sample data)
  Q_INVOKABLE void loadLibrary();                 // the real library; falls back to the sample on error
  Q_INVOKABLE void loadSample();
  Q_INVOKABLE void loadStress(int count);         // a big invented library for speed tests
  // "Add a folder": scans `folder` for `content` (games | roms | videos | comics | music | all) and opens the preview.
  // Things are added into the open folder (Home on the All items / Favorites / Recent pages).
  Q_INVOKABLE void addFolder(const QUrl& folder, const QString& content);
  // A music folder is a playlist's source: it is scanned in the background and every song inside it is added
  // directly (no preview dialog, no tick boxes), then musicFoldersRescanned(add = true) says so.
  Q_INVOKABLE void addFolders(const QStringList& paths, const QString& content);  // a queue: one preview after another
  // Rescans music folders in the background, adds every new song and drops audio items whose files are gone.
  // `paths` empty is fine: the missing songs are checked without scanning a folder.
  Q_INVOKABLE void rescanMusicFolders(const QStringList& paths);
  Q_INVOKABLE void importMusicFolders(const QStringList& paths);
  // Startup check: removes missing audio items from the library (and returns their ids so the playlists can
  // forget them too). Items on a folder that is not there at all (for example an unplugged drive) are kept.
  Q_INVOKABLE QStringList removeMissingAudio();
  // "Add several files at once" and files dropped on the window: the kind comes from the extension, folders go to
  // the folder scan (foldersToScan).
  Q_INVOKABLE void addFiles(const QList<QUrl>& files);
  Q_INVOKABLE void clearStatus();
  Q_INVOKABLE void showStatus(const QString& text);

  // ---- selecting (Ctrl+click, Shift+click, Ctrl+A)
  Q_INVOKABLE void clickRow(int row, bool ctrl, bool shift);
  Q_INVOKABLE void selectAllShown();
  Q_INVOKABLE void clearSelection();
  Q_INVOKABLE void setSelection(const QStringList& ids);  // marquee selection (only items currently shown)
  // All games recognized by the connected stores: adds the missing ones inside Games, keeps existing items
  // (with their collections, tags and edits) and returns {gameKey: libraryItemId}.
  Q_INVOKABLE QVariantMap syncStoreGames(const QVariantList& games);
  Q_INVOKABLE void storeStateChanged();
  Q_INVOKABLE bool isSelectedRow(int row) const;
  Q_INVOKABLE int rowOf(const QString& id) const;  // -1 when it is not shown
  // {count, everyFavorite, everyDone, songs, deletable: [ids that are not main sections]}
  Q_INVOKABLE QVariantMap selectionInfo() const;

  // ---- one item
  Q_INVOKABLE QVariantMap itemAt(int row) const;
  Q_INVOKABLE QVariantMap cardAt(int row) const;  // the fields CoverCard needs, for grouped rows
  Q_INVOKABLE QVariantMap itemById(const QString& id) const;
  Q_INVOKABLE QVariantMap newItemDefaults(const QString& kind) const;
  // Games (apps and games outside the Applications section) can have a wallpaper for the game screen.
  Q_INVOKABLE bool hasWallpaper(const QString& kind, const QString& parentId) const;
  // All launchable games (store-imported and custom ones), as item maps for the automatic metadata check.
  Q_INVOKABLE QVariantList gameMetadataItems() const;
  // Creates (no "id") or updates an item from the editor's fields. Returns "" or the error text.
  Q_INVOKABLE QString saveItem(const QVariantMap& data);
  // The id of the item saved last by saveItem (a new item's id is only known after it is added).
  Q_INVOKABLE QString lastSavedId() const { return lastSavedId_; }
  Q_INVOKABLE QString kindLabel(const QString& kind) const;            // "App / Game"...
  Q_INVOKABLE QString markLabel(const QString& kind, bool done) const;  // "Mark as watched"...
  Q_INVOKABLE QVariantList emulatorProfiles() const;                    // [{id, name, retroarch}] from settings.json
  // Installed games from Heroic (Epic) and Lutris: [{store, name, target, prefix, duplicate}].
  Q_INVOKABLE QVariantList storeImportList() const;
  // Adds the chosen ones ([{name, target, prefix}]) as PC games; a Lutris/Heroic Wine prefix is remembered for them.
  Q_INVOKABLE QString importStoreGames(const QVariantList& games);
  // The installed RetroArch cores of a profile, the likely ones for this ROM first (ipc.ts emulatorCores):
  // {cores: [{core, label, likely}], likely: the core to fill in by itself, "" = none (never for .iso, .chd...)}.
  Q_INVOKABLE QVariantMap emulatorCores(const QString& profileId, const QString& romPath) const;
  Q_INVOKABLE QVariantMap placeholder(int hue, const QString& name) const;  // {top, bottom, glow, initials}
  Q_INVOKABLE QString localPath(const QUrl& url) const;
  Q_INVOKABLE QString suggestName(const QString& path, bool folder, bool rom) const;
  // Filters of the system file picker: "Video files (*.mp4 *.mkv …)", …, "All files (*)".
  // kind "" = every supported kind (adding several files); rom = console games.
  Q_INVOKABLE QStringList fileFilters(const QString& kind, bool rom) const;
  Q_INVOKABLE QStringList pictureFilters() const;  // the cover / wallpaper picker
  Q_INVOKABLE void showInFolder(const QString& id);         // a flat list: open the item's folder and select it
  Q_INVOKABLE void revealInFileManager(const QString& id);  // the folder that holds the file
  Q_INVOKABLE QString openLabel(const QString& kind) const; // Open, Launch, Play, Read (the context menu)
  // Starts an item that is not a collection (core openLibraryItem + planLaunch). The outcome is in `status`; the
  // result is "" when it started, otherwise the text the game screen shows. Comics and PDFs open in the built-in
  // reader (R6), console games with their emulator profile (R9). Not yet: the music player.
  Q_INVOKABLE QString launch(const QString& id);
  // Running games (started by GameRunner and watched until they close).
  Q_INVOKABLE bool isRunning(const QString& id) const;
  Q_INVOKABLE QString stop(const QString& id);  // "" or the error text
  // Answer for the "Rancha player or your own player?" dialog opened by launch() (Settings > Video player).
  Q_INVOKABLE void answerVideoChoice(bool builtin);
  Q_INVOKABLE void cancelVideoChoice();
  // ---- the game screen and missing files
  Q_INVOKABLE bool opensGameScreen(const QString& id) const;    // a game (not an app in the Applications section)
  Q_INVOKABLE QString lastPlayedText(const QString& id) const;  // "Not played yet", "Played 3 days ago"...
  Q_INVOKABLE QString playtimeText(const QString& id) const;       // "2 h 15 min", "—" when never played
  Q_INVOKABLE void checkMissing();                              // looks again which files are gone (window focus)
  // "Locate file…" / "Locate folder…": points the item at its new place. Returns "" or the error text.
  Q_INVOKABLE QString relocate(const QString& id, const QUrl& url);

  // ---- organizing (one or many ids)
  Q_INVOKABLE QVariantList moveTargets(const QStringList& ids) const;  // disk-backed destinations only
  Q_INVOKABLE QVariantList shortcutTargets(const QStringList& ids) const;  // collections a pin can be added to
  Q_INVOKABLE QVariantMap addShortcuts(const QStringList& ids, const QString& collectionId);
  Q_INVOKABLE QString moveItems(const QStringList& ids, const QString& parentId);
  Q_INVOKABLE QString copyItems(const QStringList& ids, const QString& parentId);
  // Background file operations (never block the GUI thread on a slow drive). Return "" when started, or an error.
  Q_INVOKABLE QString deleteFilesAsync(const QStringList& ids, const QString& token);
  Q_INVOKABLE QString previewDeleteAsync(const QStringList& ids, const QString& token);
  Q_INVOKABLE QString restoreTrashAsync(const QString& entryId, const QString& token);
  Q_INVOKABLE QString emptyTrashAsync(const QString& token);
  Q_INVOKABLE void purgeTrashAsync(const QString& token);
  Q_INVOKABLE QString renameFileAsync(const QString& id, const QString& newName, const QString& token);
  Q_INVOKABLE QString moveCopyAsync(const QStringList& ids, const QString& targetCollection, const QString& folder,
                                    bool copy, const QString& token);
  Q_INVOKABLE QString undoFileOperationAsync(const QString& token);
  // Hide games/apps from the library (and keep store rescans from adding them again); the hidden list can show
  // them again. `hideItems` takes item ids and returns "" or the error text; `unhideItems` takes hidden keys.
  Q_INVOKABLE QString hideItems(const QStringList& ids);
  Q_INVOKABLE QString unhideItems(const QStringList& keys);
  Q_INVOKABLE QVariantList hiddenItems() const;  // [{key, name, target, store, cover, itemId}]
  Q_INVOKABLE QStringList deletable(const QStringList& ids) const;  // without the main sections
  Q_INVOKABLE int countHidden(const QStringList& ids) const;        // items below them that are not chosen themselves
  Q_INVOKABLE QString deleteItems(const QStringList& ids);  // library entry only (alias of removeItems)
  // ---- real file management: Remove (library entry only), DELETE (move to 30-day Trash), Trash, undo
  Q_INVOKABLE QString removeItems(const QStringList& ids);
  Q_INVOKABLE QString deleteFiles(const QStringList& ids);
  Q_INVOKABLE QVariantMap previewDelete(const QStringList& ids) const;
  Q_INVOKABLE QString restoreTrash(const QString& entryId);
  Q_INVOKABLE QString emptyTrash();
  Q_INVOKABLE void purgeTrash();  // removes entries older than 30 days
  Q_INVOKABLE QString renameFile(const QString& id, const QString& newName);
  Q_INVOKABLE QString moveFileTo(const QString& id, const QString& destinationFolder);
  Q_INVOKABLE QString undoFileOperation();
  Q_INVOKABLE QString setSourceIgnorePatterns(const QString& root, const QStringList& patterns);
  Q_INVOKABLE QVariantList trashEntries() const;
  Q_INVOKABLE int trashCount() const;
  Q_INVOKABLE QString trashSizeText() const;
  Q_INVOKABLE QString trashRoot() const;
  Q_INVOKABLE QString managedRootPath() const;
  Q_INVOKABLE QVariantList syncSourceList() const;
  Q_INVOKABLE QString syncSummary() const;
  Q_INVOKABLE bool syncRunning() const { return syncRunning_; }
  Q_INVOKABLE QVariantList activityLogList() const { return activityLog_; }
  Q_INVOKABLE bool canUndoFileOperation() const { return !undoStack_.isEmpty(); }
  Q_INVOKABLE QString undoLabel() const;
  // ---- sidebar collections (only custom top-level collections; the five main sections are protected)
  Q_INVOKABLE QString createSection(const QString& name);
  Q_INVOKABLE QString renameSection(const QString& id, const QString& name);
  Q_INVOKABLE QString deleteSection(const QString& id);
  // Moves a top-level sidebar collection one place earlier (delta < 0) or later (delta > 0).
  Q_INVOKABLE QString moveSection(const QString& id, int delta);
  Q_INVOKABLE bool canReorder() const;  // custom order, inside a folder
  Q_INVOKABLE void reorder(const QString& id, bool later);
  // Drag-to-reorder: the ids that travel (the selection when the pressed item is part of it, in display order),
  // and dropping them before or after the item shown in `row` (the Electron bulk action "place").
  Q_INVOKABLE QStringList dragGroup(const QString& pressedId) const;
  Q_INVOKABLE void placeItems(const QStringList& ids, int row, bool after);
  Q_INVOKABLE void setDone(const QStringList& ids, bool value);
  Q_INVOKABLE void setFavorites(const QStringList& ids, bool value);
  Q_INVOKABLE QString changeTag(const QStringList& ids, const QString& tag, bool add);
  Q_INVOKABLE QVariantList tagsOf(const QStringList& ids) const;
  // ---- folder tags (Video / Reading) and game group tags (single tag per item, ordered per folder)
  Q_INVOKABLE QVariantList folderTagList(const QString& folderId) const;  // [{tag, count, builtin, canDelete}]
  Q_INVOKABLE QString addFolderTag(const QString& folderId, const QString& tag);
  Q_INVOKABLE QString removeFolderTag(const QString& folderId, const QString& tag);
  Q_INVOKABLE QString moveFolderTag(const QString& folderId, const QString& tag, int delta);
  Q_INVOKABLE QString assignGroupTag(const QStringList& ids, const QString& tag);  // "" clears the tag
  Q_INVOKABLE QString groupTagFolderFor(const QString& itemId) const;  // "" = this item has no folder tags
  Q_INVOKABLE QString assignedGroupTag(const QString& itemId) const;  // the tag it has now, "" when none
  // Video collections (directly holding video files) that still have no cover: automatic cover lookup queue.
  Q_INVOKABLE QVariantList videoFolderItems() const;
  Q_INVOKABLE void rescanAddedFolders();  // check every imported folder now (window shown again / manual refresh)

  // ---- Big Picture (R7): the full-screen cross menu. QML asks for the category strip and for
  // the items of one category (or of a folder opened inside it); every map carries the same
  // fields as itemById plus the labels the screen shows.
  Q_INVOKABLE QVariantList bigPictureCategories() const;  // [{id, kind, label, sectionId}]
  Q_INVOKABLE QVariantList bigPictureList(const QString& categoryId, const QString& folderId) const;
  // The Spotlight Home page: sections, continue items, recently added items and media counts.
  Q_INVOKABLE QVariantMap homeFeed() const;
  Q_INVOKABLE void activateItem(const QString& id);  // a game screen, a book, a video/app...
  Q_INVOKABLE void toggleFavoriteById(const QString& id);
  // Song tags or covers changed (SongListModel): repaint the audio rows in whichever library view is open.
  Q_INVOKABLE void refreshAudioMetadata();

  // ---- pictures (covers and wallpapers): {ok, url, width, height} or {ok: false, error}
  Q_INVOKABLE QVariantMap openPicture(const QUrl& url);
  Q_INVOKABLE QVariantMap pastePicture();
  Q_INVOKABLE bool clipboardHasPicture() const;
  // The cropper's arithmetic (core crop_math): op = fill | fit | zoom (a = zoom factor) | wheel (a = factor) |
  // pan (a, b = drag). Returns {scale, offsetX, offsetY, zoom, minZoom, maxZoom, frameWidth, frameHeight}.
  Q_INVOKABLE QVariantMap cropStep(const QString& shape, double imageWidth, double imageHeight, const QVariantMap& view,
                                   const QString& op, double a = 0, double b = 0) const;
  // Crops, shrinks and stores the picture in the covers folder: {ok, file, url} or {ok: false, error}.
  Q_INVOKABLE QVariantMap saveCrop(const QUrl& source, const QString& shape, const QVariantMap& view);
  Q_INVOKABLE QString coverUrl(const QString& file) const;

 signals:
  void locationChanged();
  void sortModeChanged();
  void gameFilterChanged();
  void groupsChanged();
  void dataReset();
  // A folder import finished (after dataReset) / files were added: the music page puts these songs
  // in the open playlist (also songs that were in the library already).
  void folderImported(const QString& folder);
  void filesImported(const QStringList& paths);
  // Imported folders changed on disk and the library was brought up to date (new/removed files or folders).
  void foldersSynced(const QStringList& roots);
  void folderTagsChanged();
  // A background music folder scan finished. Result: {ok, error, add, folders, added, removedIds, removed}.
  void musicFoldersRescanned(const QVariantMap& result);
  void queryChanged();
  void viewChanged();
  void statusChanged();
  void selectionChanged();
  void hiddenChanged();   // the hidden list changed (hide, unhide, or the list was loaded)
  void trashChanged();
  void syncStatusChanged();
  void activityLogChanged();
  void fileUndoChanged();
  void fileBusyChanged();
  void fileOperationStarted(const QString& token, const QString& operation, const QString& label);
  void fileOperationProgress(const QString& token, const QString& text, double fraction);
  void fileOperationFinished(const QString& token, const QString& operation, bool ok, const QString& error,
                             const QVariantMap& result);
  void runningChanged();  // a game started or closed
  void bigPictureChanged();  // a favorite or another field Big Picture shows changed
  void foldersToScan(const QStringList& paths);  // dropped or picked folders: ask what they hold first
  void revealRow(int row);                       // scroll this row into view
  void gameScreenRequested(const QString& id);   // a game was opened: show its game screen
  void videoChoiceRequested(const QString& name, const QString& path, bool hasCustomPlayer);

 private:
  // A place in the history: a page, and for the Folder page the open folder ("" = Home).
  struct Place {
    rancha::ViewType type = rancha::ViewType::Folder;
    std::string folderId;
    bool operator==(const Place&) const = default;
  };
  Place here() const { return {viewType_, currentId_}; }
  std::optional<std::string> tabRootId() const;  // top-level section folder containing the open place
  bool exists(const Place& place) const;  // a deleted folder cannot be returned to
  // A new place: the search and the tag filter start empty. `record` = remember the place left (not for Back / Forward).
  void go(rancha::ViewType type, std::string folderId, bool record = true);
  rancha::NavHistory<Place> history_;
  void rebuild();
  void reindex();  // ids, counts of the items inside every folder, the tag list, done ids
  void closeLibrary();
  void refresh();  // reads the library again and keeps the place, the search and the history
  void refreshKeepingView();  // background field updates: refresh without resetting the view/scroll position
  void setStatus(const QString& text);
  void showItems(std::vector<rancha::Item> items);
  bool loadHidden();                       // reads hidden-games.json; false on a broken/unreadable file
  bool saveHidden(QString* error);         // writes hidden-games.json atomically
  std::vector<rancha::Item> withoutHidden(std::vector<rancha::Item> items);
  void setItemRunning(const QString& id, bool running);
  void recordGameSession(const QString& id);  // the game closed: its running time goes into game-stats.json
  void selectionUpdated();
  struct StoreUiState {
    bool known = false;
    bool notInstalled = false;
    QString cover;
    QString store;
    QString storeId;
  };
  StoreUiState storeStateFor(const rancha::Item& item) const;
  QHash<QString, StoreUiState> storeStates_;
  QString diskCollectionFolder(const std::string& collectionId) const;  // watched/manifest folder of a collection
  bool updateMissing();                        // recomputes missingIds_ (real library only); true when it changed
  void missingChanged(const std::string& id);  // repaints the row of this item
  std::vector<std::string> shownIds() const;
  const rancha::Item* find(const std::string& id) const;
  const rancha::Item* shortcutSource(const rancha::Item& item) const;  // follows shortcut_of; null when broken
  void openShortcut(const rancha::Item& shortcut);  // go to the original's folder, select it, then open it
  rancha::Item displayItem(const rancha::Item& item) const;  // a shortcut shows the original's fields
  QVariantMap itemMap(const rancha::Item& item) const;
  void finishFileOperation(const QString& token, const QString& operation, bool ok, const QString& error,
                           const QVariantMap& result = {});
  void setFileBusy(bool busy, const QString& text = {});
  QVariantMap bigPictureItemMap(const rancha::Item& item) const;
  void reloadVideoPositions() const;
  double videoProgressFor(const rancha::Item& item) const;
  mutable rancha::VideoPositions videoPositions_;
  QString nameOrHome(const std::optional<std::string>& id) const;
  QString notOpen() const;  // the error text when there is no real library
  bool launchVideoBuiltin(const rancha::Item& item, const QString& path, const QString& name);
  QString launchVideoExternal(const QString& path, const QString& name, const std::string& player,
                              const std::string& argsTemplate);
  void recordVideoOpened(const rancha::Item& item, const QString& name, const QString& statusText);
  void startMusicFolders(const QStringList& paths, bool add);
  void finishMusicFolders(int generation, bool add, const QStringList& requested, const QStringList& scanned,
                          const std::shared_ptr<std::vector<rancha::ImportNode>>& nodes, const QString& problem);
  QThreadPool musicScanPool_;
  int musicScanGeneration_ = 0;

  // ---- imported folder sync (folder-sync.json): watch every folder added with "Add a folder" and keep the
  // library in step with what is on disk (new files/folders join, removed ones leave).
  struct SyncSource {
    QString root;  // the folder that was added
    QString rootId;  // stable filesystem identity (device:inode on Unix), so a renamed folder is found again
    QString content;
    QString parentId;  // where it was added ("" = Home)
    QString collectionId;  // the collection holding it (the wrap folder when there is one)
    bool subfolders = true;
    bool allPrograms = false;
    bool gameFolders = false;
    QString layout = QStringLiteral("tree");
    bool wrap = false;
    QString wrapName;
    QString emulator;
    QString volumeId;
    QStringList ignorePatterns;
    // true = an internal source made for files Rancha itself organized into ~/Rancha (manual items);
    // false = a folder the user imported with "Add a folder" (its items offer DELETE only, not Remove).
    bool managed = false;
  };
  struct SyncScanResult {
    SyncSource source;
    std::optional<rancha::FolderScan> scan;
    rancha::files::SourceManifest manifest;
    std::vector<rancha::files::ScanEntry> scanEntries;
    rancha::files::ManifestMatch match;
    QString problem;
    bool missing = false;
    bool unplugged = false;
    int epoch = 0;
  };
  void rememberImportedFolder(const FolderImport::ImportSource& source, const std::optional<std::string>& parentId,
                              const std::unordered_set<std::string>& beforeChildren);
  void loadSyncSources();
  bool saveSyncSources(QString* error = nullptr);
  void refreshFolderWatch();
  void queueSyncRoots(const QStringList& roots);
  void runPendingSync();
  QString findRelocatedRoot(const SyncSource& source) const;
  bool relocateSyncSource(int sourceIndex, const QString& newRoot);
  void finishFolderSync(const std::shared_ptr<std::vector<SyncScanResult>>& results);
  bool applyFolderSync(const SyncSource& source, const rancha::FolderScan& scan,
                       const std::vector<rancha::files::ScanEntry>& scanEntries,
                       rancha::files::SourceManifest& manifest, const rancha::files::ManifestMatch& match);
  void ensureManagedSource(const QString& root, const QString& parentId);
  // ---- imported folders: sync sources the user imported plus the folder roots of music playlists
  QStringList playlistFolderRoots() const;
  QStringList importedFolderRoots() const;
  void importedFolderState(const rancha::Item& item, bool* inside, bool* root) const;
  bool itemIsFileBacked(const rancha::Item& item, bool inside, bool root) const;
  bool detachImportedSourceForItem(const rancha::Item& item);
  void refreshTrashState();
  QString snapshotFor(const std::string& itemId) const;
  QString restoreSnapshot(const QString& snapshot, QString* error);
  void pushUndo(const QJsonObject& operation);
  void loadUndoStack();
  void saveUndoStack() const;
  void loadActivityLog();
  void saveActivityLog() const;
  void addActivity(const QString& kind, const QString& text);
  void rewriteManifestsForPath(const QString& oldPath, const QString& newPath, const QString& newName = {});
  void markManifestItemDeleted(const std::string& itemId);
  void restoreManifestItem(const std::string& itemId, const QString& targetPath);
  std::unique_ptr<rancha::files::TrashStore> trash_;
  QList<SyncSource> syncSources_;
  QFileSystemWatcher* syncWatcher_ = nullptr;
  QTimer* syncTimer_ = nullptr;
  QTimer* syncPeriodicTimer_ = nullptr;
  QHash<QString, QStringList> syncDirRoots_;
  QSet<QString> syncPendingRoots_;
  QThreadPool syncPool_;
  bool syncRunning_ = false;
  int syncEpoch_ = 0;
  QThreadPool fileOpPool_;
  QThreadPool filePreviewPool_;
  bool fileBusy_ = false;
  QString fileBusyText_;
  QString fileBusyToken_;
  QVariantList activityLog_;
  QJsonArray undoStack_;
  QString lastSyncText_;

  // ---- folder tags and game group tags (folder-tags.json)
  void loadFolderTags();
  bool saveFolderTags(QString* error = nullptr);
  QStringList orderedGameTags() const;
  QString canonicalFolderTag(const QString& folderId, const QString& tag) const;
  QString folderTagFolderFor(const rancha::Item& item) const;
  QString gameGroupTagFor(const rancha::Item& item) const;
  QString gameGroupLabelFor(const rancha::Item& item) const;
  QHash<QString, QStringList> folderTagDefs_;    // folder item id -> tags in display order ("games" = game tags)
  QHash<QString, QString> groupTagAssignments_;  // item id -> one tag
  QStringList gameTagOrder_;                     // display order of game group labels

  std::vector<rancha::Item> items_;
  rancha::ItemIndex byId_;
  std::vector<std::size_t> view_;  // indexes into items_ for what is on screen, already sorted
  std::unordered_map<std::string, int> counts_;
  std::unordered_set<std::string> doneIds_;
  QVariantList allTags_;
  rancha::ViewType viewType_ = rancha::ViewType::Folder;
  std::string currentId_;
  QString query_;
  bool searchHere_ = false;  // like the Electron app: a new place searches everywhere
  std::vector<std::string> tags_;
  QString title_;
  bool flat_ = false;
  rancha::SortMode sort_ = rancha::SortMode::Custom;
  QString gameFilter_ = QStringLiteral("all");
  QVariantList groups_;
  bool grouped_ = false;
  std::vector<QString> rowGroupKeys_;  // aligned with view_ while grouped
  rancha::Selection selection_;
  std::unique_ptr<rancha::db::Database> db_;  // open while the real library is shown
  std::unique_ptr<rancha::ItemRepository> repo_;
  std::unique_ptr<rancha::CoverStore> covers_;
  QString libraryError_;
  FolderImport* folderImport_ = nullptr;
  SteamImport* steamImport_ = nullptr;
  BackupBridge* backup_ = nullptr;
  ReaderBridge* reader_ = nullptr;
  QString status_;
  QStringList tempPictures_;  // pasted pictures, deleted when the app closes
  std::unordered_set<std::string> missingIds_;  // items whose file was not found when they were opened
  QSet<QString> hiddenKeys_;            // pathKey(target) of hidden launchable items
  QVariantList hiddenEntries_;          // [{key, name, target, store, cover, itemId}] shown by HiddenGamesDialog
  QSet<QString> runningIds_;            // item ids of games GameRunner is watching
  std::unique_ptr<rancha::GameStatsStore> gameStats_;  // playtime per item (game-stats.json)
  QHash<QString, qint64> gameStartedMs_;  // when each running game started (ms since 1970)
  QString lastSavedId_;  // saveItem's last item (lastSavedId)
  QString pendingVideoChoiceId_;  // waiting for answerVideoChoice()
  QString pendingVideoChoicePath_;
  bool pendingVideoChoiceHasPlayer_ = false;
  bool forceExternalVideoChoice_ = false;  // system-open fallback after answering "my own player" with no program set
};
