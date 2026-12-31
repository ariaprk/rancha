#pragma once
// SONG LIST (R11): the middle pane of the Music page, as a list for QML.
//
// Every song (Audio item) of the library, with its tags from song-info.json (rancha::SongInfoCache, shared with the
// Electron app), its play count / last played / rating from song-stats.json (Qt app only) and whether a .lrc file
// lies next to it. The sorting, column texts and search are rancha/music_list.h; this class only adds Qt.
//
// Columns: the visible ones and their order are settings.json "musicColumns" (right-click on a header turns one on
// or off), the widths "musicColumnWidths", the sort "musicSort". A playlist (PlaylistModel) can narrow the list to
// its own songs, in its own order; "" shows the whole library.
#include <QAbstractListModel>
#include <QHash>
#include <QStringList>
#include <QVariant>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "rancha/music_list.h"
#include "rancha/song_info.h"

class QFileSystemWatcher;
class QTimer;

class SongListModel : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(int count READ count NOTIFY viewChanged)               // songs shown
  Q_PROPERTY(int totalCount READ totalCount NOTIFY viewChanged)     // songs in the library
  Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY viewChanged)  // the instant search
  Q_PROPERTY(QString sortColumn READ sortColumn NOTIFY sortChanged)
  Q_PROPERTY(bool sortDesc READ sortDesc NOTIFY sortChanged)
  // Shown columns, in order ("cover" may be one of them). Changing them saves settings.json.
  Q_PROPERTY(QStringList columns READ columns NOTIFY columnsChanged)
  Q_PROPERTY(QVariantList allColumns READ allColumns CONSTANT)  // [{id, name}] in the fixed order
  Q_PROPERTY(QVariantMap columnWidths READ columnWidths NOTIFY columnsChanged)  // id -> px, every shown column
  // The playlist shown: "" = the whole library. Its song order is the playlist's own unless a header was clicked.
  Q_PROPERTY(QString playlistId READ playlistId NOTIFY viewChanged)
  Q_PROPERTY(QString error READ error NOTIFY viewChanged)  // why the library could not be read

 public:
  enum Role {
    ItemIdRole = Qt::UserRole + 1,
    PathRole,
    TitleRole,
    ArtistRole,
    AlbumRole,
    DurationRole,  // seconds
    CellsRole,     // QStringList: the text of every shown column, same order as `columns`
    HasLyricsRole,
    SyncedLyricsRole,
    RatingRole,
    PlayCountRole,
    MissingRole,
    HasCoverRole,
  };

  explicit SongListModel(QObject* parent = nullptr);
  ~SongListModel() override;

  // The one instance (QML's singleton), for MusicPlayer and PlaylistModel. nullptr before QML made it.
  static SongListModel* instance();

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  int count() const { return static_cast<int>(view_.size()); }
  int totalCount() const { return static_cast<int>(rows_.size()); }
  QString query() const { return query_; }
  QString sortColumn() const { return QString::fromStdString(sortColumn_); }
  bool sortDesc() const { return sortDesc_; }
  QStringList columns() const;
  QVariantList allColumns() const;
  QVariantMap columnWidths() const;
  QString playlistId() const { return playlistId_; }
  QString error() const { return error_; }
  void setQuery(const QString& value);

  // Reads the library again (after songs were added or removed). Keeps the search and the sort.
  Q_INVOKABLE void reload();
  // A click on a header: sort by it, or turn the direction around when it already sorts. "" = the playlist's order.
  Q_INVOKABLE void sortBy(const QString& column);
  Q_INVOKABLE void toggleColumn(const QString& column);  // right-click menu of the headers
  Q_INVOKABLE bool columnShown(const QString& column) const;
  Q_INVOKABLE QString columnName(const QString& column) const;
  Q_INVOKABLE void setColumnWidth(const QString& column, int width);  // saved when the drag ends
  Q_INVOKABLE bool columnWidthSaved(const QString& column) const;  // the user dragged it (or it was fitted)
  Q_INVOKABLE void clearColumnWidths();  // forget the saved widths: the natural ones again (Edit layout)
  Q_INVOKABLE void moveColumn(const QString& column, int toIndex);   // drag a header to another place
  // Show only these songs (a playlist), in this order; an empty id = the whole library.
  Q_INVOKABLE void showPlaylist(const QString& id, const QStringList& itemIds);

  // For the player and the menus: {path, itemId, title, artist, album, duration, rating, hasLyrics, hasCover}.
  Q_INVOKABLE QVariantMap songAt(int row) const;
  Q_INVOKABLE QVariantMap songById(const QString& itemId) const;
  Q_INVOKABLE QVariantList songsAt(const QVariantList& rows) const;  // the selection
  Q_INVOKABLE QVariantList allShown() const;                         // "Play all" / double-click: the whole view
  Q_INVOKABLE QVariantList allSongs() const;                         // every song of the library (title order)
  // The songs of the current view whose title, artist, album, genre, file name or tags match the text
  // (the same matching as the playlist search). Used by the player's search page; does not touch the view.
  Q_INVOKABLE QVariantList searchSongs(const QString& text) const;
  // The whole library searched the same way (the song library shown while the player is hidden).
  Q_INVOKABLE QVariantList searchAllSongs(const QString& text) const;
  Q_INVOKABLE int rowOfItem(const QString& itemId) const;            // -1 when not shown

  Q_INVOKABLE void setRating(const QString& itemId, int stars);  // 0..5, saved in song-stats.json
  Q_INVOKABLE void recordPlay(const QString& itemId);            // MusicPlayer: the song was heard long enough
  // The tags or the lyrics of one song changed (tag editor, lyric editor, a download): read it again.
  Q_INVOKABLE void refreshSong(const QString& itemId);
  // "Rescan tags" in a playlist's menu: read the tags (lyrics too) of these songs again;
  // an empty list means every song. Returns how many songs were read.
  Q_INVOKABLE int rescanTags(const QStringList& itemIds);
  // "Rescan folder": the folders these songs live in (an empty list means every song), without repeats.
  Q_INVOKABLE QStringList songFolders(const QStringList& itemIds) const;
  // Automatic refresh (the window or the music page shown again): songs whose file changed on disk
  // (another tag editor, a new file in place of the old one) or went missing are read again.
  // Only a stat per song; the tags are read only for changed files. Returns how many changed.
  Q_INVOKABLE int refreshChanged();
  // The songs at these paths or inside these folders (Add folder / Add songs into a playlist).
  Q_INVOKABLE QStringList songsUnder(const QStringList& paths) const;
  // Settings > Music > watch folders: these folders (and the folders inside) are watched; new
  // songs in them come back as newSongsFound. An empty list stops watching.
  Q_INVOKABLE void watchFolders(const QStringList& roots);

 signals:
  void viewChanged();
  void sortChanged();
  void columnsChanged();
  void newSongsFound(const QStringList& roots, const QVariantList& files);  // roots as given to watchFolders
  void songsMissing();  // songs in a watched folder were removed from disk (LibraryModel drops them)

 private:
  void scanWatched();
  QFileSystemWatcher* watcher_ = nullptr;
  QTimer* watchTimer_ = nullptr;
  QStringList watchRoots_;
  QStringList dirtyDirs_;
  QHash<QString, QString> watchRootOf_;  // watched folder -> its root
  void rebuildView();  // rows_ -> view_ (playlist, search, sort)
  QVariantList searchOrdered(const std::vector<std::size_t>& order, const QString& text) const;
  void refreshLyricFlags(rancha::SongRow& row) const;
  void saveColumns();
  void emitRowChanged(const std::string& itemId);
  int widthOf(const std::string& column) const;

  std::vector<rancha::SongRow> rows_;
  std::unordered_map<std::string, std::size_t> rowById_;  // item id -> index in rows_
  std::vector<std::size_t> view_;  // indexes into rows_, in the order shown
  mutable std::vector<std::string> searchText_;  // songSearchText() of every row of rows_, built on the first search
  mutable bool searchTextDirty_ = true;          // the library changed since searchText_ was built
  std::unique_ptr<rancha::SongInfoCache> infoCache_;
  std::unique_ptr<rancha::SongStatsStore> stats_;

  QString query_;
  std::string sortColumn_ = "title";  // "" = the playlist's own order
  bool sortDesc_ = false;
  std::vector<std::string> columns_;
  std::map<std::string, int> widths_;
  QString playlistId_;
  std::vector<std::string> playlistItems_;
  QString error_;
};
