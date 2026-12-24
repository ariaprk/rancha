#pragma once
// PLAYLISTS (R11): the playlist tabs at the top of the Music page (an idea from Tauon's playlist bar; no code taken).
// The data and the edits are rancha/playlists.h, kept in the data folder as playlists.json. Choosing a tab narrows
// SongListModel to that playlist ("" = the whole library). Songs dropped on a tab or the list are added to it.
#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <filesystem>
#include <vector>

#include "rancha/playlists.h"

class PlaylistModel : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QString currentId READ currentId NOTIFY currentChanged)  // "" = the whole library
  Q_PROPERTY(QString currentName READ currentName NOTIFY currentChanged)
  Q_PROPERTY(int count READ count NOTIFY countChanged)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)
  // Goes up whenever the songs of any playlist change: menus bind their check marks to it.
  Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

 public:
  enum Role { IdRole = Qt::UserRole + 1, NameRole, SongCountRole };

  explicit PlaylistModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  QString currentId() const { return currentId_; }
  QString currentName() const;
  int count() const { return static_cast<int>(lists_.size()); }
  QString error() const { return error_; }
  int revision() const { return revision_; }

  Q_INVOKABLE void select(const QString& id);  // "" = the library
  // A new playlist (with these songs, may be empty); returns its id. An empty name becomes "Playlist", "Playlist 2"...
  Q_INVOKABLE QString create(const QString& name, const QStringList& itemIds = {});
  Q_INVOKABLE void rename(const QString& id, const QString& name);
  Q_INVOKABLE void remove(const QString& id);
  Q_INVOKABLE void moveTab(int from, int to);
  Q_INVOKABLE void addSongs(const QString& id, const QStringList& itemIds, int at = -1);  // songs already there skipped
  // Folder roots given to a playlist: Rescan folder and "watch folders" use the roots themselves, so even an
  // empty playlist still knows where its songs came from.
  Q_INVOKABLE QStringList foldersOf(const QString& id) const;
  Q_INVOKABLE void addFolders(const QString& id, const QStringList& folders);
  Q_INVOKABLE void forgetSongs(const QStringList& itemIds);  // removes these songs from every playlist
  Q_INVOKABLE bool containsSong(const QString& id, const QString& itemId) const;
  Q_INVOKABLE bool hasAll(const QString& id, const QStringList& itemIds) const;  // true when every song is in it
  // The "Add to playlist" menu: all songs there -> remove them; otherwise add the missing ones.
  Q_INVOKABLE void toggleSongs(const QString& id, const QStringList& itemIds);
  // Rows of the playlist's own order (the list shows the playlist unsorted when these are used).
  Q_INVOKABLE void removeSongsAt(const QString& id, const QVariantList& indexes);
  // Removes these songs (every time they occur) from a playlist: the song list's "Remove from playlist".
  Q_INVOKABLE void removeSongs(const QString& id, const QStringList& itemIds);
  Q_INVOKABLE void moveSong(const QString& id, int from, int to);
  Q_INVOKABLE QStringList songsOf(const QString& id) const;
  Q_INVOKABLE QVariantList all() const;  // [{id, name, count}], for the "Add to playlist" menu

 signals:
  void currentChanged();
  void countChanged();
  void errorChanged();
  void revisionChanged();

 private:
  void save();
  void showCurrent();
  void bumpRevision();
  int indexOf(const QString& id) const;

  std::filesystem::path file_;
  std::vector<rancha::Playlist> lists_;
  QString currentId_;
  QString error_;
  int revision_ = 0;
};
