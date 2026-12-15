#pragma once
// LYRICS (R11): the lyrics of the song in the now-playing pane, and the helpers of the lyric editor.
//
// Where lyrics come from, in this order:
//   1. a .lrc file next to the song ("Lyric file"),
//   2. lyrics inside the song's tags ("Song tags"),
//   3. lyrics downloaded earlier, kept in the data folder's "lyrics" folder as <item id>.lrc ("Downloaded"),
//   4. the online sources switched on in Settings > Music, in the user's order (only when "Find lyrics online"
//      is on, or when the user presses "Search online"). Requests send only artist, title, album and duration,
//      with the User-Agent "Rancha"; nothing about the user.
// Downloaded lyrics are kept in the data folder, never written into the user's music folders on their own.
//
// The editor works on the LRC text: stampLine / stampWord set a line's or a word's time (tap-along syncing),
// shiftAll moves every time, stripTimes makes plain lyrics; save() writes a .lrc next to the song or into its tags.
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <filesystem>
#include <string>
#include <vector>

#include "rancha/lyric_sources.h"
#include "rancha/lyrics.h"

class QNetworkAccessManager;

class LyricsBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QString status READ status NOTIFY lyricsChanged)  // none | loading | found | instrumental | notFound
  Q_PROPERTY(QString source READ source NOTIFY lyricsChanged)  // file | tags | cache | lrclib | lrcmux | lyricsovh
  Q_PROPERTY(QString sourceName READ sourceName NOTIFY lyricsChanged)
  Q_PROPERTY(bool synced READ synced NOTIFY lyricsChanged)
  Q_PROPERTY(bool wordSynced READ wordSynced NOTIFY lyricsChanged)
  Q_PROPERTY(QVariantList lines READ lines NOTIFY lyricsChanged)  // [{start, end, text, words: [{start, text}]}], ms
  Q_PROPERTY(QString text READ text NOTIFY lyricsChanged)         // the LRC text, for the editor
  Q_PROPERTY(QString itemId READ itemId NOTIFY lyricsChanged)
  Q_PROPERTY(QString path READ path NOTIFY lyricsChanged)
  Q_PROPERTY(int currentLine READ currentLine NOTIFY positionChanged)  // -1 = before the first line, or plain
  Q_PROPERTY(int currentWord READ currentWord NOTIFY positionChanged)  // -1 = the line has no word times

 public:
  explicit LyricsBridge(QObject* parent = nullptr);

  QString status() const { return status_; }
  QString source() const { return source_; }
  QString sourceName() const;
  bool synced() const { return lyrics_.synced; }
  bool wordSynced() const { return lyrics_.wordSynced; }
  QVariantList lines() const { return lines_; }
  QString text() const { return text_; }
  QString itemId() const { return itemId_; }
  QString path() const { return path_; }
  int currentLine() const { return currentLine_; }
  int currentWord() const { return currentWord_; }

  // The file of downloaded lyrics for one song ("" path when the data folder or the id cannot be used).
  static std::filesystem::path cacheFileFor(const std::string& itemId);

  // Hand nudge of the sync for the song playing now, in ms (+ = lyrics sooner). Not saved:
  // back to 0 whenever another song is loaded.
  Q_PROPERTY(int offsetMs READ offsetMs WRITE setOffsetMs NOTIFY offsetChanged)
  int offsetMs() const { return offsetMs_; }
  void setOffsetMs(int ms);
  Q_INVOKABLE void nudge(int deltaMs) { setOffsetMs(offsetMs_ + deltaMs); }
  Q_INVOKABLE void loadCurrent();  // the song MusicPlayer plays now
  // {path, itemId, title, artist, album, duration}: a song from the song list (the editor can open any song).
  Q_INVOKABLE void load(const QVariantMap& song);
  Q_INVOKABLE void setPosition(double seconds);
  // Look online now, even when "Find lyrics online" is off. "" = every switched-on source in order.
  Q_INVOKABLE void search(const QString& sourceId = QString());
  // The editor's "Save": a .lrc next to the song (or into its tags). Falls back to the data folder when the
  // song's folder cannot be written. Returns "" or the error text.
  Q_INVOKABLE QString save(const QString& text, bool intoTags);

  // Editor helpers (pure text work; the editor keeps its own copy until Save).
  Q_INVOKABLE QVariantMap parse(const QString& text) const;  // {synced, wordSynced, lines} like the properties
  Q_INVOKABLE QString stampLine(const QString& text, int line, double seconds) const;  // line = text line
  Q_INVOKABLE QString stampWord(const QString& text, int line, int word, double seconds) const;
  Q_INVOKABLE QString clearLineTimes(const QString& text, int line) const;
  Q_INVOKABLE QString shiftAll(const QString& text, int deltaMs) const;
  Q_INVOKABLE QString stripTimes(const QString& text) const;
  Q_INVOKABLE QString formatTime(double seconds) const;  // "mm:ss.xx"

 signals:
  void offsetChanged();
  void lyricsChanged();
  void positionChanged();
  void saved(const QString& itemId);

 private:
  void startLoad(const QString& path, const QString& itemId, const rancha::LyricQuery& query);
  bool loadLocal();
  void show(const std::string& lrc, const QString& source);
  void clear(const QString& status);
  void tryNextSource();

  QNetworkAccessManager* net_ = nullptr;
  int generation_ = 0;  // a newer song drops the replies for the older one
  std::vector<std::string> order_;
  std::size_t next_ = 0;
  bool sawInstrumental_ = false;
  int offsetMs_ = 0;
  double lastSeconds_ = 0;
  // Tauon-like order: plain words found early wait here while the remaining synced sources are
  // asked; they are shown and saved only when none of those has synced lyrics.
  std::string plainFound_;
  std::string plainSource_;
  void keepFound(const std::string& lrc, const std::string& id);  // into the tag + cache, then show
  rancha::LyricQuery query_;

  QString path_, itemId_;
  QString status_ = QStringLiteral("none");
  QString source_;
  rancha::Lyrics lyrics_;
  QVariantList lines_;
  QString text_;
  int currentLine_ = -1;
  int currentWord_ = -1;
};
