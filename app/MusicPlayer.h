#pragma once
// MUSIC PLAYER (R11): plays the play queue with libmpv, audio only.
//
// Two mpv "decks" (two mpv handles). Normally only one plays: the next song is put in that deck's own mpv playlist
// ahead of time, so mpv goes from one song to the next without a gap (gapless). With crossfade on, the next song
// starts on the other deck a few seconds before the end and the two are faded with equal-power gains
// (rancha/playback.h). ReplayGain, gapless, crossfade, volume, shuffle and repeat come from settings.json.
//
// libmpv is LGPL when mpv is built without its GPL-only parts (Arch's mpv package is built that way); we link it
// dynamically and copy no mpv code. Without libmpv (RANCHA_HAVE_MPV unset) the class still builds and reports
// `available: false`.
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

#include <nlohmann/json.hpp>

#include "rancha/play_queue.h"
#include "rancha/playback.h"

struct mpv_handle;

class MusicPlayer : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)  // false when libmpv could not start
  Q_PROPERTY(bool playing READ playing NOTIFY stateChanged)  // a song is loaded and not paused
  Q_PROPERTY(bool loaded READ loaded NOTIFY stateChanged)    // a song is loaded (playing or paused)
  Q_PROPERTY(double position READ position NOTIFY positionChanged)  // seconds
  Q_PROPERTY(double duration READ duration NOTIFY positionChanged)  // seconds, 0 = unknown
  Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)  // 0..100
  Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
  Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY modeChanged)
  // "Stop after this song" (queue right-click): the current song ends and nothing follows; off again after
  Q_PROPERTY(bool stopAfterCurrent READ stopAfterCurrent WRITE setStopAfterCurrent NOTIFY modeChanged)
  Q_PROPERTY(QString repeat READ repeat WRITE setRepeat NOTIFY modeChanged)  // off | all | one

  // The song now playing (all "" when none).
  Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentChanged)
  Q_PROPERTY(QString currentItemId READ currentItemId NOTIFY currentChanged)
  Q_PROPERTY(QString title READ title NOTIFY currentChanged)
  Q_PROPERTY(QString artist READ artist NOTIFY currentChanged)
  Q_PROPERTY(QString album READ album NOTIFY currentChanged)
  Q_PROPERTY(bool hasCover READ hasCover NOTIFY currentChanged)
  Q_PROPERTY(int coverVersion READ coverVersion NOTIFY currentChanged)  // goes up when a cover may have changed

  // The user queue, only what the user added: [{id, path, itemId, title, artist, current}] (ids are strings: QML numbers cannot hold every
  // 64-bit id).
  Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
  // True right after "Clear the queue": the cleared songs can be put back with undoClearQueue().
  Q_PROPERTY(bool canUndoClearQueue READ canUndoClearQueue NOTIFY queueChanged)
  Q_PROPERTY(int currentIndex READ currentIndex NOTIFY queueChanged)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)

 public:
  explicit MusicPlayer(QObject* parent = nullptr);
  ~MusicPlayer() override;

  // The one instance (QML's singleton), for C++ code such as MPRIS. nullptr before QML made it.
  static MusicPlayer* instance();

  bool available() const { return decks_[0].handle != nullptr; }
  bool playing() const { return loaded_ && !paused_; }
  bool loaded() const { return loaded_; }
  double position() const { return position_; }
  double duration() const { return duration_; }
  int volume() const { return volume_; }
  bool muted() const { return muted_; }
  bool shuffle() const { return queue_.shuffle(); }
  bool stopAfterCurrent() const { return stopAfter_; }
  void setStopAfterCurrent(bool value);
  QString repeat() const { return QString::fromLatin1(rancha::repeatToText(repeat_)); }
  QString currentPath() const;
  QString currentItemId() const;
  QString title() const { return title_; }
  QString artist() const { return artist_; }
  QString album() const { return album_; }
  bool hasCover() const { return hasCover_; }
  int coverVersion() const { return coverVersion_; }
  QVariantList queue() const;
  int currentIndex() const { return -1; }  // the playing song is never in the user queue
  QString error() const { return error_; }

  void setVolume(int value);
  void setMuted(bool value);
  void setShuffle(bool value);
  void setRepeat(const QString& value);

  // `songs`: paths (strings) or {path, itemId, title, artist} objects; title/artist only label the queue.
  Q_INVOKABLE void playList(const QVariantList& songs, int start);  // plays a list; the user queue stays
  Q_INVOKABLE void enqueue(const QVariantList& songs);              // at the end (middle-click)
  Q_INVOKABLE void enqueueNext(const QVariantList& songs);          // after the current ("Play next")
  Q_INVOKABLE void playAt(int index);  // a double-click in the queue
  Q_INVOKABLE void removeAt(int index);
  Q_INVOKABLE void moveEntry(int from, int to);
  Q_INVOKABLE void clearQueue();
  Q_INVOKABLE void undoClearQueue();  // puts the songs cleared last back at the front of the queue
  bool canUndoClearQueue() const { return hasCleared_ && !cleared_.empty(); }
  // mpv's audio outputs: [{name, label}] (the label is the description mpv shows). Empty without libmpv.
  Q_INVOKABLE QVariantList audioDevices() const;

  Q_INVOKABLE void togglePause();
  Q_INVOKABLE void play();
  Q_INVOKABLE void pause();
  Q_INVOKABLE void stop();
  Q_INVOKABLE void next();
  Q_INVOKABLE void previous();
  Q_INVOKABLE void seek(double seconds);
  Q_INVOKABLE QString formatTime(double seconds) const;
  // The song that will play next (first user-queue entry, or the next list song with shuffle/repeat applied):
  // {path, itemId, title, artist}; empty when nothing follows (end of list, stop after this song, repeat one).
  Q_INVOKABLE QVariantMap nextUp() const;

  // Re-reads ReplayGain, gapless and crossfade from settings.json (QML calls it when SettingsBridge changes).
  Q_INVOKABLE void reloadSettings();
  // The tags of the current song were edited: read its title, artist and cover again.
  Q_INVOKABLE void refreshCurrentInfo();

 signals:
  void stateChanged();
  void positionChanged();
  void volumeChanged();
  void modeChanged();
  void currentChanged();
  void queueChanged();
  // A song (or several) was added to the user queue: title is the song's name when count is 1;
  // next = true for "Play next" (front of the queue), false for "Add to queue" (end).
  void queued(const QString& title, int count, bool next);
  void errorChanged();
  void seeked(double seconds);  // MPRIS wants to know about jumps

 private:
  struct Deck {
    mpv_handle* handle = nullptr;
    std::uint64_t entryId = 0;      // the queue entry this deck plays (0 = none)
    std::uint64_t preloadedId = 0;  // the queue entry waiting in its mpv playlist (gapless), 0 = none
    double gain = 1.0;              // crossfade gain (amplitude, 0..1)
    bool loading = false;           // a "loadfile replace" was sent and the file is not loaded yet
    bool clearOnLoad = false;       // gapless step happened: drop the finished song from mpv's playlist
  };

  mpv_handle* createHandle();
  void drain(int deck);
  void handleProperty(int deck, const char* name, int format, void* data);
  void command(int deck, std::initializer_list<const char*> args);
  void setPaused(int deck, bool on);
  void applyVolume(int deck);
  void applyPlaybackOptions(int deck);
  void loadCurrent(bool startPaused = false);  // plays the queue's current entry on the active deck
  void refreshPreload();  // makes the active deck's preloaded next song match the queue
  void onSongEnded(int deck);
  void onTransition(int deck);  // gapless: mpv moved to the preloaded song
  void tick();                  // crossfade start and fade steps
  void finishFade();
  void stopDeck(int deck);
  void readCurrentInfo();
  void setError(const QString& text);
  void saveSetting(const char* key, const nlohmann::json& value);
  void saveQueue();                                // the user queue, and the song it plays from it, into settings.json
  void restoreQueue(const nlohmann::json& saved);  // the queue saved last time (at start, nothing is played)
  std::vector<rancha::QueueEntry> makeEntries(const QVariantList& songs);
  QString entryTitle(const rancha::QueueEntry& entry) const;  // label for the queue / popup, file name as fallback
  void startPositionTimer();
  void stopPositionTimer();
  void advancePosition();
  void resetPlayTracking();
  void recordPlayIfHeard();
  bool crossfadeOn() const { return crossfade_ > 0; }
  // What plays next: the user queue first, then the list the song was started from (queue_, in list or
  // shuffle order). The list never shows in the Queue pane.
  const rancha::QueueEntry* cur() const { return hasCur_ ? &cur_ : nullptr; }
  bool queueOn() const;  // the queue switch (musicUseQueue)
  bool stopAfter_ = false;
  std::optional<rancha::QueueEntry> peekNextEntry() const;
  bool takeEntry(std::uint64_t id);  // makes that upcoming entry the current one
  bool advanceEntry();               // a song ended: takes peekNextEntry()
  void setCurFromContext();
  void applyRepeat(rancha::RepeatMode mode);

  std::array<Deck, 2> decks_;
  int active_ = 0;
  int fading_ = -1;  // the deck fading out, -1 when no crossfade is running
  qint64 fadeStartMs_ = 0;
  double fadeLength_ = 0;
  QTimer ticker_;
  QTimer positionTimer_;  // glides position between mpv's time-pos updates (~60 fps)
  qint64 lastPositionTickMs_ = 0;
  bool pendingSeek_ = false;  // ignore stale time-pos replies while mpv jumps to the new place
  double pendingSeekTarget_ = 0;
  qint64 pendingSeekUntilMs_ = 0;
  QTimer volumeSave_;  // the volume slider saves once it stops moving
  int errorRun_ = 0;   // songs in a row that failed to play (stops endless skipping)

  rancha::PlayQueue queue_;                 // the list playback goes on with when the user queue is empty
  std::vector<rancha::QueueEntry> upNext_;  // the user queue
  std::vector<rancha::QueueEntry> cleared_;  // the songs "Clear the queue" removed, for undo
  bool hasCleared_ = false;
  std::uint64_t nextUserId_ = std::uint64_t{1} << 62;  // user queue ids, apart from queue_'s
  rancha::QueueEntry cur_;
  bool hasCur_ = false;
  bool fromUser_ = false;  // cur_ came from the user queue
  rancha::RepeatMode repeat_ = rancha::RepeatMode::Off;
  bool loaded_ = false;
  bool paused_ = false;
  double position_ = 0;
  double duration_ = 0;
  double heardSeconds_ = 0.0;  // time actually played of the current song (for the play count)
  bool playCounted_ = false;   // this song's play was already recorded
  int volume_ = 70;
  bool muted_ = false;
  rancha::playback::ReplayGain replayGain_ = rancha::playback::ReplayGain::Track;
  bool gapless_ = true;
  int crossfade_ = 0;
  std::string audioDevice_;      // mpv audio-device; "" = automatic
  bool audioExclusive_ = false;
  std::string equalizer_ = "off";

  QString title_, artist_, album_;
  bool hasCover_ = false;
  int coverVersion_ = 0;
  QString error_;
  QHash<QString, QStringList> labels_;  // path -> {title, artist} for the queue pane
};
