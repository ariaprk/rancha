#pragma once
// TAG EDITOR (R11): reads and writes the tags and the cover of the songs picked in the song list (right-click >
// "Edit tags"). The tag work is rancha/music_tags.h (TagLib); the cover search is rancha/cover_search.h
// (MusicBrainz + Cover Art Archive). This class only moves bytes with Qt.
//
// Several songs at once: writeSongs() changes only the fields in the map, so the editor sends just the fields the
// user changed (one song: every field). Lyrics inside the tags are kept; the lyric editor writes those.
//
// Network: the User-Agent is "Rancha", the search sends only artist, album and title, MusicBrainz gets at most one
// request per second, pictures come only from coverartarchive.org / archive.org (checked again after redirects)
// and stop at 15 MB. The pictures are shown as data: URLs, so QML never fetches anything itself.
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <vector>

class QNetworkAccessManager;

class TagEditorBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

 public:
  explicit TagEditorBridge(QObject* parent = nullptr);

  // {ok, format, title, artist, album, albumArtist, genre, comment, year, track, trackTotal, disc, discTotal,
  //  durationMs, bitrateKbps, sampleRate, channels, hasCover, hasLyrics}
  Q_INVOKABLE QVariantMap read(const QString& path) const;
  // Fields every song shares; a field that differs comes back in "mixed" (a list of keys) instead.
  Q_INVOKABLE QVariantMap readCommon(const QStringList& paths) const;
  // Writes the given fields into every song; returns the paths that could not be saved (empty = all saved).
  Q_INVOKABLE QStringList writeSongs(const QStringList& paths, const QVariantMap& fields);

  // Cover search: searchDone(ticket, [{releaseId, title, artist, date, country, thumbUrl, imageUrl, fullUrl}], error)
  Q_INVOKABLE int searchCovers(const QString& artist, const QString& album, const QString& title);
  // Downloads a picture: coverDownloaded(ticket, url, dataUrl, width, height, error). The bytes are kept for
  // applyCover() until clearDownloads().
  Q_INVOKABLE int downloadCover(const QString& url);
  // Writes a downloaded picture (by its URL), a picture file on disk (a local path or file:// URL), or nothing
  // (removes the covers) into every song. Returns the paths that could not be saved.
  Q_INVOKABLE QStringList applyCover(const QStringList& paths, const QString& downloadedUrl);
  Q_INVOKABLE QStringList applyCoverFile(const QStringList& paths, const QString& imageFile);
  Q_INVOKABLE QStringList removeCover(const QStringList& paths);
  // The picture inside a song as a data: URL ("" when it has none), for the editor's preview.
  Q_INVOKABLE QString coverDataUrl(const QString& path) const;
  Q_INVOKABLE void clearDownloads();

  // Online tag fix: asks MusicBrainz and iTunes about the song (title, artist and album only are sent) and answers
  // with tagsFound(ticket, [{source, title, artist, album, albumArtist, genre, year, track, trackTotal, disc,
  // discTotal}], error). iTunes matches come first; a source that fails does not hide the other one's matches.
  Q_INVOKABLE int searchTags(const QString& artist, const QString& album, const QString& title);

 signals:
  void searchDone(int ticket, const QVariantList& covers, const QString& error);
  void coverDownloaded(int ticket, const QString& url, const QString& dataUrl, int width, int height,
                       const QString& error);
  void tagsFound(int ticket, const QVariantList& matches, const QString& error);
  // After any write: the song list re-reads these songs, the player reloads the cover.
  void songsChanged(const QStringList& paths);

 private:
  using Done = std::function<void(const QByteArray& body, const QString& error)>;
  void get(const QString& url, bool picture, Done done);
  QStringList writeCover(const QStringList& paths, const std::vector<unsigned char>& data);

  QNetworkAccessManager* net_ = nullptr;
  int ticket_ = 0;
  qint64 lastSearchMs_ = 0;
  QHash<QString, QByteArray> downloads_;
};
