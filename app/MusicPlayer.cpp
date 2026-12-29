#include "MusicPlayer.h"

#include <QDateTime>
#include <QFileInfo>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

#include "SettingsAccess.h"
#include "SongListModel.h"
#include "rancha/data_paths.h"
#include "rancha/music_tags.h"
#include "rancha/song_info.h"

#if RANCHA_HAVE_MPV
#include <mpv/client.h>
#endif

namespace pb = rancha::playback;

namespace {

MusicPlayer* g_instance = nullptr;

QString fromStd(const std::string& s) { return QString::fromStdString(s); }

QString fileTitle(const QString& path) { return QFileInfo(path).completeBaseName(); }

}  // namespace

MusicPlayer* MusicPlayer::instance() { return g_instance; }

MusicPlayer::MusicPlayer(QObject* parent) : QObject(parent) {
  g_instance = this;
  if (auto* store = sharedSettingsStoreOrNull()) {
    const rancha::Settings& s = store->get();
    volume_ = static_cast<int>(pb::clampVolume(s.musicVolume));
    queue_.setShuffle(s.musicShuffle);
    applyRepeat(rancha::parseRepeat(s.musicRepeat));
    replayGain_ = pb::parseReplayGain(s.musicReplayGain);
    gapless_ = s.musicGapless;
    crossfade_ = pb::clampCrossfadeSeconds(s.musicCrossfade);
    audioDevice_ = s.musicAudioDevice;
    audioExclusive_ = s.musicAudioExclusive;
    equalizer_ = s.musicEqualizer;
    restoreQueue(s.musicQueue);
  }

  decks_[0].handle = createHandle();
  decks_[1].handle = decks_[0].handle ? createHandle() : nullptr;
#if RANCHA_HAVE_MPV
  if (decks_[0].handle && !decks_[1].handle) {
    mpv_set_wakeup_callback(decks_[0].handle, nullptr, nullptr);
    mpv_terminate_destroy(decks_[0].handle);
    decks_[0].handle = nullptr;
  }
#endif
  if (!available()) {
    error_ = tr("The music player could not start (libmpv is missing or failed).");
  } else {
    for (int i = 0; i < 2; ++i) {
      applyPlaybackOptions(i);
      applyVolume(i);
    }
  }

  ticker_.setInterval(50);
  connect(&ticker_, &QTimer::timeout, this, &MusicPlayer::tick);
  if (crossfadeOn()) ticker_.start();

  positionTimer_.setInterval(16);
  positionTimer_.setTimerType(Qt::PreciseTimer);
  connect(&positionTimer_, &QTimer::timeout, this, &MusicPlayer::advancePosition);

  volumeSave_.setSingleShot(true);
  volumeSave_.setInterval(400);
  connect(&volumeSave_, &QTimer::timeout, this, [this] { saveSetting("musicVolume", volume_); });
}

MusicPlayer::~MusicPlayer() {
  if (volumeSave_.isActive()) saveSetting("musicVolume", volume_);
#if RANCHA_HAVE_MPV
  for (Deck& d : decks_) {
    if (!d.handle) continue;
    mpv_set_wakeup_callback(d.handle, nullptr, nullptr);
    mpv_terminate_destroy(d.handle);
    d.handle = nullptr;
  }
#endif
  if (g_instance == this) g_instance = nullptr;
}

// ---- libmpv ---------------------------------------------------------------------------------------------------

mpv_handle* MusicPlayer::createHandle() {
#if RANCHA_HAVE_MPV
  std::setlocale(LC_NUMERIC, "C");  // libmpv refuses to start under a locale with a decimal comma
  mpv_handle* h = mpv_create();
  if (!h) return nullptr;
  static constexpr std::pair<const char*, const char*> kOptions[] = {
      {"vid", "no"},           {"audio-display", "no"}, {"sid", "no"},
      {"terminal", "no"},      {"config", "no"},        {"load-scripts", "no"},
      {"ytdl", "no"},          {"idle", "yes"},         {"keep-open", "no"},
      {"prefetch-playlist", "yes"},                     {"volume-max", "100"},
      {"input-default-bindings", "no"},                 {"audio-client-name", "Rancha"},
  };
  for (const auto& [key, value] : kOptions) mpv_set_option_string(h, key, value);
  if (mpv_initialize(h) < 0) {
    mpv_terminate_destroy(h);
    return nullptr;
  }
  mpv_observe_property(h, 0, "time-pos", MPV_FORMAT_DOUBLE);
  mpv_observe_property(h, 0, "duration", MPV_FORMAT_DOUBLE);
  mpv_observe_property(h, 0, "pause", MPV_FORMAT_FLAG);
  // Called on an mpv thread: only queue a call into the GUI thread.
  mpv_set_wakeup_callback(
      h,
      [](void* ctx) {
        auto* self = static_cast<MusicPlayer*>(ctx);
        QMetaObject::invokeMethod(
            self,
            [self] {
              self->drain(0);
              self->drain(1);
            },
            Qt::QueuedConnection);
      },
      this);
  return h;
#else
  return nullptr;
#endif
}

void MusicPlayer::drain(int deck) {
#if RANCHA_HAVE_MPV
  for (;;) {
    mpv_handle* h = decks_[deck].handle;
    if (!h) return;
    mpv_event* ev = mpv_wait_event(h, 0);
    if (!ev || ev->event_id == MPV_EVENT_NONE) return;
    switch (ev->event_id) {
      case MPV_EVENT_PROPERTY_CHANGE: {
        auto* p = static_cast<mpv_event_property*>(ev->data);
        handleProperty(deck, p->name, p->format, p->data);
        break;
      }
      case MPV_EVENT_FILE_LOADED: {
        Deck& d = decks_[deck];
        d.loading = false;
        errorRun_ = 0;
        if (deck == active_) startPositionTimer();
        if (d.clearOnLoad) {
          d.clearOnLoad = false;
          command(deck, {"playlist-clear"});  // keeps only the song now playing
          if (deck == active_) refreshPreload();
        }
        break;
      }
      case MPV_EVENT_END_FILE: {
        auto* e = static_cast<mpv_event_end_file*>(ev->data);
        Deck& d = decks_[deck];
        if (e->reason == MPV_END_FILE_REASON_ERROR) {
          const rancha::QueueEntry* bad = cur();
          setError(tr("Could not play %1").arg(bad ? fileTitle(fromStd(bad->path)) : QString()));
          d.loading = false;
          if (++errorRun_ > std::max(1, queue_.size() + static_cast<int>(upNext_.size()))) {
            stop();
            break;
          }
          onSongEnded(deck);
        } else if (e->reason == MPV_END_FILE_REASON_EOF && !d.loading) {
          if (deck == active_ && d.entryId) {
            // A song that reached its end counts even if a slow tick left heardSeconds_ a little short.
            heardSeconds_ = std::max(heardSeconds_, position_);
            recordPlayIfHeard();
          }
          onSongEnded(deck);
        }
        // STOP / QUIT / REDIRECT, or the old song of a "loadfile replace": nothing to do.
        break;
      }
      default:
        break;
    }
  }
#else
  (void)deck;
#endif
}

void MusicPlayer::handleProperty(int deck, const char* name, int format, void* data) {
#if RANCHA_HAVE_MPV
  if (deck != active_) return;
  const std::string_view n(name);
  if (n == "time-pos") {
    const double v = (format == MPV_FORMAT_DOUBLE && data) ? *static_cast<double*>(data) : 0.0;
    if (!loaded_ || decks_[deck].loading) return;  // the new song has not started yet
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (pendingSeek_) {
      if (now > pendingSeekUntilMs_ || std::abs(v - pendingSeekTarget_) <= 0.5)
        pendingSeek_ = false;
      else
        return;  // a time-pos event from before the seek
    }
    if (paused_) {
      if (std::abs(v - position_) < 0.001) return;
      position_ = std::max(0.0, v);
      lastPositionTickMs_ = now;
      emit positionChanged();
    } else if (std::abs(v - position_) > 0.5) {
      // mpv is the authority, but small differences are left alone: the position timer moves the bar
      // steadily between these updates instead of snapping to every observed value.
      position_ = std::max(0.0, v);
      lastPositionTickMs_ = now;
      emit positionChanged();
    }
  } else if (n == "duration") {
    const double v = (format == MPV_FORMAT_DOUBLE && data) ? *static_cast<double*>(data) : 0.0;
    if (v <= 0.0 && decks_[deck].loading) return;  // keep the tag's duration while loading
    duration_ = std::max(0.0, v);
    emit positionChanged();
  } else if (n == "pause") {
    const bool p = format == MPV_FORMAT_FLAG && data && *static_cast<int*>(data) != 0;
    if (p == paused_ || !loaded_) return;
    paused_ = p;
    if (paused_)
      stopPositionTimer();
    else
      startPositionTimer();
    emit stateChanged();
  }
#else
  (void)deck;
  (void)name;
  (void)format;
  (void)data;
#endif
}

void MusicPlayer::command(int deck, std::initializer_list<const char*> args) {
#if RANCHA_HAVE_MPV
  mpv_handle* h = decks_[deck].handle;
  if (!h) return;
  std::vector<const char*> argv(args);
  argv.push_back(nullptr);
  mpv_command(h, argv.data());
#else
  (void)deck;
  (void)args;
#endif
}

void MusicPlayer::setPaused(int deck, bool on) {
#if RANCHA_HAVE_MPV
  if (mpv_handle* h = decks_[deck].handle) mpv_set_property_string(h, "pause", on ? "yes" : "no");
#else
  (void)deck;
  (void)on;
#endif
}

void MusicPlayer::applyVolume(int deck) {
#if RANCHA_HAVE_MPV
  mpv_handle* h = decks_[deck].handle;
  if (!h) return;
  // mpv's volume is cubic (amplitude = (v/100)^3), the crossfade gain is an amplitude.
  double v = volume_ * std::cbrt(std::clamp(decks_[deck].gain, 0.0, 1.0));
  mpv_set_property(h, "volume", MPV_FORMAT_DOUBLE, &v);
  int m = muted_ ? 1 : 0;
  mpv_set_property(h, "mute", MPV_FORMAT_FLAG, &m);
#else
  (void)deck;
#endif
}

void MusicPlayer::applyPlaybackOptions(int deck) {
#if RANCHA_HAVE_MPV
  mpv_handle* h = decks_[deck].handle;
  if (!h) return;
  mpv_set_property_string(h, "replaygain", pb::replayGainToMpv(replayGain_));
  mpv_set_property_string(h, "gapless-audio", gapless_ ? "yes" : "no");
  // Output device ("auto" lets mpv pick the system default), exclusive mode and the equalizer preset.
  mpv_set_property_string(h, "audio-device", audioDevice_.empty() ? "auto" : audioDevice_.c_str());
  mpv_set_property_string(h, "audio-exclusive", audioExclusive_ ? "yes" : "no");
  const std::string eq = pb::equalizerFilter(equalizer_);
  const std::string af = eq.empty() ? std::string() : "lavfi=[" + eq + "]";
  mpv_set_property_string(h, "af", af.c_str());
#else
  (void)deck;
#endif
}

// ---- playing --------------------------------------------------------------------------------------------------

void MusicPlayer::loadCurrent(bool startPaused) {
  if (fading_ >= 0) {
    const int old = fading_;
    fading_ = -1;
    stopDeck(old);
  }
  const rancha::QueueEntry* entry = cur();
  if (!entry || !available()) {
    stop();
    readCurrentInfo();
    emit currentChanged();
    emit queueChanged();
    return;
  }
  resetPlayTracking();
  Deck& d = decks_[active_];
  d.entryId = entry->id;
  d.preloadedId = 0;
  d.gain = 1.0;
  d.clearOnLoad = false;
  d.loading = true;
  applyVolume(active_);
  setPaused(active_, startPaused);
  const std::string path = entry->path;
  command(active_, {"loadfile", path.c_str(), "replace"});

  loaded_ = true;
  paused_ = startPaused;
  position_ = 0;
  duration_ = 0;
  pendingSeek_ = false;
  readCurrentInfo();
  refreshPreload();
  if (startPaused)
    stopPositionTimer();
  else
    startPositionTimer();
  emit stateChanged();
  emit positionChanged();
  emit currentChanged();
  emit queueChanged();
}

void MusicPlayer::refreshPreload() {
  Deck& d = decks_[active_];
  if (!d.entryId || d.clearOnLoad) return;
  std::uint64_t want = 0;
  std::string path;
  const rancha::QueueEntry* now = cur();
  if (gapless_ && !crossfadeOn() && now && now->id == d.entryId) {
    if (const auto n = peekNextEntry()) {
      want = n->id;
      path = n->path;
    }
  }
  if (want == d.preloadedId) return;
  command(active_, {"playlist-clear"});
  d.preloadedId = 0;
  if (want) {
    command(active_, {"loadfile", path.c_str(), "append"});
    d.preloadedId = want;
  }
}

void MusicPlayer::onSongEnded(int deck) {
  if (deck == fading_) {
    finishFade();
    return;
  }
  Deck& d = decks_[deck];
  if (deck != active_ || !d.entryId) return;
  if (d.preloadedId) {
    onTransition(deck);
    return;
  }
  if (!advanceEntry()) {  // nothing left to play (or "Stop after this song")
    if (stopAfter_) {
      stopAfter_ = false;
      emit modeChanged();
    }
    if (fromUser_) {
      // The queued song has played: it must not come back as the queue's first song at the next launch.
      fromUser_ = false;
      saveQueue();
    }
    stopDeck(deck);
    loaded_ = false;
    paused_ = false;
    position_ = 0;
    pendingSeek_ = false;
    stopPositionTimer();
    emit stateChanged();
    emit positionChanged();
    emit queueChanged();
    return;
  }
  loadCurrent();
}

void MusicPlayer::onTransition(int deck) {
  Deck& d = decks_[deck];
  const std::uint64_t id = d.preloadedId;
  d.entryId = id;
  d.preloadedId = 0;
  d.clearOnLoad = true;
  if (!takeEntry(id)) {
    stop();
    return;
  }
  resetPlayTracking();
  position_ = 0;
  duration_ = 0;
  pendingSeek_ = false;
  readCurrentInfo();
  startPositionTimer();
  emit positionChanged();
  emit currentChanged();
  emit queueChanged();
}

void MusicPlayer::tick() {
  if (fading_ >= 0) {
    const double elapsed = (QDateTime::currentMSecsSinceEpoch() - fadeStartMs_) / 1000.0;
    const double progress = fadeLength_ > 0 ? elapsed / fadeLength_ : 1.0;
    if (progress >= 1.0) {
      finishFade();
      return;
    }
    const pb::CrossfadeGains g = pb::crossfadeGains(progress);
    decks_[fading_].gain = g.out;
    decks_[active_].gain = g.in;
    applyVolume(fading_);
    applyVolume(active_);
    return;
  }
  if (!crossfadeOn() || !loaded_ || paused_ || decks_[active_].loading) return;
  if (!pb::shouldStartCrossfade(position_, duration_, crossfade_)) return;
  if (!peekNextEntry()) return;  // the last song just ends

  const double length = pb::effectiveCrossfade(duration_, crossfade_);
  recordPlayIfHeard();
  if (!advanceEntry()) return;
  const rancha::QueueEntry* entry = cur();
  if (!entry) return;
  resetPlayTracking();
  const int old = active_;
  const int fresh = 1 - old;
  Deck& d = decks_[fresh];
  d.entryId = entry->id;
  d.preloadedId = 0;
  d.clearOnLoad = false;
  d.loading = true;
  d.gain = 0.0;
  applyVolume(fresh);
  setPaused(fresh, false);
  const std::string path = entry->path;
  command(fresh, {"loadfile", path.c_str(), "replace"});

  fading_ = old;
  active_ = fresh;
  fadeLength_ = length;
  fadeStartMs_ = QDateTime::currentMSecsSinceEpoch();
  position_ = 0;
  duration_ = 0;
  pendingSeek_ = false;
  readCurrentInfo();
  startPositionTimer();
  emit positionChanged();
  emit currentChanged();
  emit queueChanged();
}

void MusicPlayer::finishFade() {
  if (fading_ < 0) return;
  const int old = fading_;
  fading_ = -1;
  stopDeck(old);
  decks_[active_].gain = 1.0;
  applyVolume(active_);
  if (!crossfadeOn()) ticker_.stop();
}

void MusicPlayer::stopDeck(int deck) {
  Deck& d = decks_[deck];
  command(deck, {"stop"});
  d.entryId = 0;
  d.preloadedId = 0;
  d.clearOnLoad = false;
  d.loading = false;
  d.gain = 1.0;
  applyVolume(deck);
}

void MusicPlayer::startPositionTimer() {
  if (!loaded_ || paused_) return;
  lastPositionTickMs_ = QDateTime::currentMSecsSinceEpoch();
  if (!positionTimer_.isActive()) positionTimer_.start();
}

void MusicPlayer::stopPositionTimer() { positionTimer_.stop(); }

void MusicPlayer::advancePosition() {
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!loaded_ || paused_) {
    stopPositionTimer();
    return;
  }
  const qint64 elapsedMs = now - lastPositionTickMs_;
  lastPositionTickMs_ = now;
  if (elapsedMs <= 0 || decks_[active_].loading) return;
  // Normally ~16 ms; after a stall do not leap across the bar, mpv's time-pos catches up instead.
  const double step = std::min<double>(static_cast<double>(elapsedMs), 250.0) / 1000.0;
  double next = position_ + step;
  if (duration_ > 0) next = std::min(next, duration_);
  if (next <= position_) return;
  position_ = next;
  heardSeconds_ += step;
  recordPlayIfHeard();
  emit positionChanged();
}

void MusicPlayer::resetPlayTracking() {
  heardSeconds_ = 0.0;
  playCounted_ = false;
}

void MusicPlayer::recordPlayIfHeard() {
  if (playCounted_) return;
  const rancha::QueueEntry* e = cur();
  if (!e || e->itemId.empty()) return;
  if (!rancha::countsAsPlayed(heardSeconds_, duration_)) return;
  playCounted_ = true;
  const QString itemId = fromStd(e->itemId);
  if (SongListModel* list = SongListModel::instance()) {
    list->recordPlay(itemId);
    return;
  }
  // The song list was never made (playing without the Music page): write the count straight to the file.
  try {
    rancha::SongStatsStore store(rancha::dataPaths().songStats());
    store.recordPlay(e->itemId, QDateTime::currentMSecsSinceEpoch());
    store.save();
  } catch (const std::exception&) {
    // No data folder: the play count is skipped for this run.
  }
}

void MusicPlayer::readCurrentInfo() {
  const rancha::QueueEntry* e = cur();
  ++coverVersion_;
  if (!e) {
    title_.clear();
    artist_.clear();
    album_.clear();
    hasCover_ = false;
    return;
  }
  const QString path = fromStd(e->path);
  const rancha::MusicInfo info = rancha::readMusicInfo(e->path);
  title_ = info.tags.title.empty() ? fileTitle(path) : fromStd(info.tags.title);
  artist_ = fromStd(info.tags.artist);
  album_ = fromStd(info.tags.album);
  hasCover_ = info.hasCover;
  if (info.durationMs > 0 && duration_ <= 0) duration_ = info.durationMs / 1000.0;
  labels_.insert(path, {title_, artist_});
}

void MusicPlayer::setError(const QString& text) {
  if (text == error_) return;
  error_ = text;
  emit errorChanged();
}

void MusicPlayer::saveSetting(const char* key, const nlohmann::json& value) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{key, value}});
  } catch (const std::exception&) {
    // The settings file could not be written; the value still applies for this run.
  }
}

std::vector<rancha::QueueEntry> MusicPlayer::makeEntries(const QVariantList& songs) {
  std::vector<rancha::QueueEntry> out;
  out.reserve(static_cast<std::size_t>(songs.size()));
  for (const QVariant& v : songs) {
    QString path, itemId, title, artist;
    double duration = 0;
    if (v.typeId() == QMetaType::QString || v.typeId() == QMetaType::QUrl) {
      path = v.toString();
    } else {
      const QVariantMap m = v.toMap();
      path = m.value(QStringLiteral("path")).toString();
      itemId = m.value(QStringLiteral("itemId")).toString();
      title = m.value(QStringLiteral("title")).toString();
      artist = m.value(QStringLiteral("artist")).toString();
      duration = m.value(QStringLiteral("duration")).toDouble();
    }
    if (path.startsWith(QLatin1String("file:"))) path = QUrl(path).toLocalFile();
    if (path.isEmpty()) continue;
    if (!title.isEmpty()) labels_.insert(path, {title, artist});
    out.push_back(rancha::QueueEntry{0, path.toStdString(), itemId.toStdString(), duration});
  }
  return out;
}

// ---- QML ------------------------------------------------------------------------------------------------------

// The user queue as settings.json keeps it: the song that plays from the queue first (it was taken out of the queue
// when it started), then the songs still waiting. List songs are not saved.
void MusicPlayer::saveQueue() {
  nlohmann::json list = nlohmann::json::array();
  const auto add = [this, &list](const rancha::QueueEntry& e) {
    const QStringList label = labels_.value(fromStd(e.path));
    list.push_back(nlohmann::json{{"path", e.path},
                                  {"itemId", e.itemId},
                                  {"title", label.value(0).toStdString()},
                                  {"artist", label.value(1).toStdString()},
                                  {"duration", e.duration}});
  };
  if (hasCur_ && fromUser_) add(cur_);
  for (const rancha::QueueEntry& e : upNext_) add(e);
  saveSetting("musicQueue", list);
}

void MusicPlayer::restoreQueue(const nlohmann::json& saved) {
  if (!saved.is_array()) return;
  for (const nlohmann::json& item : saved) {
    if (!item.is_object()) continue;
    rancha::QueueEntry e;
    e.path = item.value("path", std::string());
    if (e.path.empty()) continue;
    e.id = nextUserId_++;
    e.itemId = item.value("itemId", std::string());
    e.duration = item.value("duration", 0.0);
    const std::string title = item.value("title", std::string());
    const std::string artist = item.value("artist", std::string());
    if (!title.empty()) labels_.insert(fromStd(e.path), {fromStd(title), fromStd(artist)});
    upNext_.push_back(std::move(e));
  }
}

QString MusicPlayer::currentPath() const {
  const rancha::QueueEntry* e = cur();
  return e ? fromStd(e->path) : QString();
}

QString MusicPlayer::currentItemId() const {
  const rancha::QueueEntry* e = cur();
  return e ? fromStd(e->itemId) : QString();
}

QVariantList MusicPlayer::queue() const {
  QVariantList out;
  out.reserve(static_cast<qsizetype>(upNext_.size()));
  for (const rancha::QueueEntry& e : upNext_) {
    const QString path = fromStd(e.path);
    const QStringList label = labels_.value(path);
    out.append(QVariantMap{
        {QStringLiteral("id"), QString::number(e.id)},
        {QStringLiteral("path"), path},
        {QStringLiteral("itemId"), fromStd(e.itemId)},
        {QStringLiteral("title"), label.value(0).isEmpty() ? fileTitle(path) : label.value(0)},
        {QStringLiteral("artist"), label.value(1)},
        {QStringLiteral("duration"), e.duration},
        {QStringLiteral("current"), false},
    });
  }
  return out;
}

void MusicPlayer::setVolume(int value) {
  const int v = static_cast<int>(pb::clampVolume(value));
  if (v == volume_) return;
  volume_ = v;
  for (int i = 0; i < 2; ++i) applyVolume(i);
  volumeSave_.start();
  emit volumeChanged();
}

void MusicPlayer::setMuted(bool value) {
  if (value == muted_) return;
  muted_ = value;
  for (int i = 0; i < 2; ++i) applyVolume(i);
  emit volumeChanged();
}

void MusicPlayer::setShuffle(bool value) {
  if (value == queue_.shuffle()) return;
  queue_.setShuffle(value);
  saveSetting("musicShuffle", value);
  refreshPreload();
  emit modeChanged();
  emit queueChanged();
}

void MusicPlayer::setRepeat(const QString& value) {
  const rancha::RepeatMode mode = rancha::parseRepeat(value.toStdString());
  if (mode == repeat_) return;
  applyRepeat(mode);
  saveSetting("musicRepeat", rancha::repeatToText(mode));
  refreshPreload();
  emit modeChanged();
}

void MusicPlayer::playList(const QVariantList& songs, int start) {
  std::vector<rancha::QueueEntry> entries = makeEntries(songs);
  if (entries.empty()) return;
  const int last = static_cast<int>(entries.size()) - 1;
  queue_.set(std::move(entries), std::clamp(start, 0, last));
  setCurFromContext();
  setError(QString());
  errorRun_ = 0;
  loadCurrent();
}

QString MusicPlayer::entryTitle(const rancha::QueueEntry& entry) const {
  const QString path = fromStd(entry.path);
  const QStringList label = labels_.value(path);
  return label.value(0).isEmpty() ? fileTitle(path) : label.value(0);
}

void MusicPlayer::enqueue(const QVariantList& songs) {
  std::vector<rancha::QueueEntry> entries = makeEntries(songs);
  if (entries.empty()) return;
  const QString title = entries.size() == 1 ? entryTitle(entries.front()) : QString();
  const int count = static_cast<int>(entries.size());
  for (auto& e : entries) {
    e.id = nextUserId_++;
    upNext_.push_back(std::move(e));
  }
  refreshPreload();
  saveQueue();
  emit queueChanged();
  emit queued(title, count, false);
}

void MusicPlayer::enqueueNext(const QVariantList& songs) {
  std::vector<rancha::QueueEntry> entries = makeEntries(songs);
  if (entries.empty()) return;
  const QString title = entries.size() == 1 ? entryTitle(entries.front()) : QString();
  const int count = static_cast<int>(entries.size());
  for (auto& e : entries) e.id = nextUserId_++;
  upNext_.insert(upNext_.begin(), entries.begin(), entries.end());
  refreshPreload();
  saveQueue();
  emit queueChanged();
  emit queued(title, count, true);
}

void MusicPlayer::playAt(int index) {
  if (index < 0 || index >= static_cast<int>(upNext_.size())) return;
  if (!takeEntry(upNext_[static_cast<std::size_t>(index)].id)) return;
  errorRun_ = 0;
  loadCurrent();
}

// ---- what plays next ------------------------------------------------------------------------------------

void MusicPlayer::applyRepeat(rancha::RepeatMode mode) {
  repeat_ = mode;
  queue_.setRepeat(mode);
}

void MusicPlayer::setCurFromContext() {
  const rancha::QueueEntry* e = queue_.currentEntry();
  hasCur_ = e != nullptr;
  fromUser_ = false;
  if (e) cur_ = *e;
  saveQueue();
}

// The queue switch (right-click in the queue pane, saved as musicUseQueue). On: queued songs come first, even over
// repeat-one. Off: the queue waits and only repeat and shuffle pick what comes next.
bool MusicPlayer::queueOn() const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  return store ? store->get().musicUseQueue : true;
}

void MusicPlayer::setStopAfterCurrent(bool value) {
  if (value == stopAfter_) return;
  stopAfter_ = value;
  refreshPreload();  // drop (or bring back) the gapless next song
  emit modeChanged();
}

std::optional<rancha::QueueEntry> MusicPlayer::peekNextEntry() const {
  if (stopAfter_) return std::nullopt;
  if (queueOn() && !upNext_.empty()) return upNext_.front();
  if (repeat_ == rancha::RepeatMode::One && hasCur_) return cur_;
  // The list's current song is the last one played from it, so after queued songs the list goes on from there.
  const int n = queue_.peekNext();
  if (n < 0) return std::nullopt;
  return queue_.entries()[static_cast<std::size_t>(n)];
}

QVariantMap MusicPlayer::nextUp() const {
  if (!loaded_ || !hasCur_) return {};
  if (stopAfter_) return {};
  const auto mapEntry = [this](const rancha::QueueEntry& e) {
    const QString path = fromStd(e.path);
    const QStringList label = labels_.value(path);
    return QVariantMap{{QStringLiteral("path"), path},
                       {QStringLiteral("itemId"), fromStd(e.itemId)},
                       {QStringLiteral("title"), label.value(0).isEmpty() ? fileTitle(path) : label.value(0)},
                       {QStringLiteral("artist"), label.value(1)},
                       {QStringLiteral("duration"), e.duration}};
  };
  // A queued song comes first, even over repeat-one (the same order the player follows).
  if (queueOn() && !upNext_.empty()) return mapEntry(upNext_.front());
  if (repeat_ == rancha::RepeatMode::One) return {};  // "Repeat this song": there is no next song to show
  const int n = queue_.peekNext();
  if (n < 0) return {};
  return mapEntry(queue_.entries()[static_cast<std::size_t>(n)]);
}

bool MusicPlayer::takeEntry(std::uint64_t id) {
  if (hasCur_ && cur_.id == id) return true;  // repeat one, or a one-song list that wraps
  const auto it = std::find_if(upNext_.begin(), upNext_.end(),
                               [id](const rancha::QueueEntry& e) { return e.id == id; });
  if (it != upNext_.end()) {
    cur_ = *it;
    upNext_.erase(it);
    hasCur_ = true;
    fromUser_ = true;
    saveQueue();
    return true;
  }
  const int index = queue_.indexOf(id);
  if (index < 0 || !queue_.setCurrent(index)) return false;
  setCurFromContext();
  return true;
}

bool MusicPlayer::advanceEntry() {
  const auto n = peekNextEntry();
  return n && takeEntry(n->id);
}

void MusicPlayer::removeAt(int index) {
  if (index < 0 || index >= static_cast<int>(upNext_.size())) return;
  upNext_.erase(upNext_.begin() + index);
  refreshPreload();
  saveQueue();
  emit queueChanged();
}

void MusicPlayer::moveEntry(int from, int to) {
  const int n = static_cast<int>(upNext_.size());
  if (from == to || from < 0 || to < 0 || from >= n || to >= n) return;
  rancha::QueueEntry e = std::move(upNext_[static_cast<std::size_t>(from)]);
  upNext_.erase(upNext_.begin() + from);
  upNext_.insert(upNext_.begin() + to, std::move(e));
  refreshPreload();
  saveQueue();
  emit queueChanged();
}

void MusicPlayer::clearQueue() {  // the playing song goes on
  if (upNext_.empty()) return;
  cleared_ = upNext_;  // kept for undoClearQueue() (the queue pane's Undo button)
  hasCleared_ = true;
  upNext_.clear();
  refreshPreload();
  saveQueue();
  emit queueChanged();
}

void MusicPlayer::undoClearQueue() {
  if (!hasCleared_ || cleared_.empty()) return;
  std::vector<rancha::QueueEntry> restored = std::move(cleared_);
  cleared_.clear();
  hasCleared_ = false;
  // Songs queued since the clear stay behind the restored ones; queued ids never repeat (nextUserId_ only grows).
  for (rancha::QueueEntry& e : upNext_) restored.push_back(std::move(e));
  upNext_ = std::move(restored);
  refreshPreload();
  saveQueue();
  emit queueChanged();
}

QVariantList MusicPlayer::audioDevices() const {
  QVariantList out;
#if RANCHA_HAVE_MPV
  mpv_handle* h = decks_[0].handle;
  if (!h) return out;
  mpv_node node;
  if (mpv_get_property(h, "audio-device-list", MPV_FORMAT_NODE, &node) < 0) return out;
  if (node.format == MPV_FORMAT_NODE_ARRAY && node.u.list) {
    for (int i = 0; i < node.u.list->num; ++i) {
      mpv_node& item = node.u.list->values[i];
      if (item.format != MPV_FORMAT_NODE_MAP || !item.u.list) continue;
      QString name;
      QString label;
      for (int j = 0; j < item.u.list->num; ++j) {
        if (!item.u.list->keys || !item.u.list->keys[j]) continue;
        const std::string key = item.u.list->keys[j];
        mpv_node& value = item.u.list->values[j];
        if (value.format != MPV_FORMAT_STRING || !value.u.string) continue;
        if (key == "name") name = fromStd(value.u.string);
        else if (key == "description") label = fromStd(value.u.string);
      }
      if (name.isEmpty() || name == QLatin1String("auto")) continue;  // Automatic is the first choice in QML
      out.append(QVariantMap{{QStringLiteral("name"), name},
                             {QStringLiteral("label"), label.isEmpty() ? name : label}});
    }
  }
  mpv_free_node_contents(&node);
#endif
  return out;
}

void MusicPlayer::togglePause() {
  if (playing()) pause();
  else play();
}

void MusicPlayer::play() {
  if (!loaded_) {
    if (!hasCur_) {
      if (!upNext_.empty()) {
        takeEntry(upNext_.front().id);
      } else if (queue_.size() > 0) {
        if (queue_.current() < 0) queue_.setCurrent(0);
        setCurFromContext();
      }
    }
    if (hasCur_) loadCurrent();
    return;
  }
  setPaused(active_, false);
  if (fading_ >= 0) setPaused(fading_, false);
  paused_ = false;
  startPositionTimer();
  emit stateChanged();
}

void MusicPlayer::pause() {
  if (!loaded_) return;
  finishFade();
  setPaused(active_, true);
  paused_ = true;
  stopPositionTimer();
  emit stateChanged();
}

void MusicPlayer::stop() {
  fading_ = -1;
  for (int i = 0; i < 2; ++i) stopDeck(i);
  loaded_ = false;
  paused_ = false;
  position_ = 0;
  duration_ = 0;
  resetPlayTracking();
  pendingSeek_ = false;
  stopPositionTimer();
  if (!crossfadeOn()) ticker_.stop();
  emit stateChanged();
  emit positionChanged();
}

void MusicPlayer::next() {
  errorRun_ = 0;
  if (stopAfter_) {  // a hand-picked next song ends the stop request
    stopAfter_ = false;
    emit modeChanged();
  }
  bool ok = false;
  if (queueOn() && !upNext_.empty()) {
    ok = takeEntry(upNext_.front().id);
  } else if (queue_.next() >= 0) {
    setCurFromContext();
    ok = true;
  }
  if (!ok) {
    stop();
    emit queueChanged();
    return;
  }
  loadCurrent();
}

void MusicPlayer::previous() {
  if (loaded_ && pb::previousRestartsTrack(position_)) {
    seek(0);
    return;
  }
  if (fromUser_ && queue_.currentEntry()) {
    setCurFromContext();  // back from a queued song to the list song before it
  } else if (queue_.previous() >= 0) {
    setCurFromContext();
  } else {
    if (loaded_) seek(0);
    return;
  }
  errorRun_ = 0;
  loadCurrent();
}

void MusicPlayer::seek(double seconds) {
  if (!loaded_) return;
  finishFade();
  const double to = std::max(0.0, seconds);
  const std::string s = QString::number(to, 'f', 3).toStdString();
  command(active_, {"seek", s.c_str(), "absolute+exact"});
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  position_ = to;
  pendingSeek_ = true;
  pendingSeekTarget_ = to;
  pendingSeekUntilMs_ = now + 1200;
  lastPositionTickMs_ = now;
  emit positionChanged();
  emit seeked(to);
}

QString MusicPlayer::formatTime(double seconds) const { return fromStd(pb::formatTime(seconds)); }

void MusicPlayer::reloadSettings() {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  const rancha::Settings& s = store->get();
  replayGain_ = pb::parseReplayGain(s.musicReplayGain);
  gapless_ = s.musicGapless;
  crossfade_ = pb::clampCrossfadeSeconds(s.musicCrossfade);
  audioDevice_ = s.musicAudioDevice;
  audioExclusive_ = s.musicAudioExclusive;
  equalizer_ = s.musicEqualizer;
  for (int i = 0; i < 2; ++i) applyPlaybackOptions(i);
  if (crossfadeOn()) {
    ticker_.start();
  } else {
    finishFade();
    ticker_.stop();
  }
  refreshPreload();
}

void MusicPlayer::refreshCurrentInfo() {
  if (const rancha::QueueEntry* e = cur()) labels_.remove(fromStd(e->path));
  readCurrentInfo();
  emit currentChanged();
  emit queueChanged();
}
