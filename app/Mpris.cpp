#include "Mpris.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QUrl>
#include <QWindow>

#include "MusicPlayer.h"

namespace {

const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");

// MPRIS wants an object path as the track id; item ids are numbers, but keep only the characters a path allows.
QDBusObjectPath trackPath(const QString& itemId) {
  QString clean;
  for (const QChar c : itemId)
    clean += (c.isLetterOrNumber() && c.unicode() < 128) ? c : QChar('_');
  if (clean.isEmpty()) return QDBusObjectPath(QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"));
  return QDBusObjectPath(QStringLiteral("/org/rancha/track/t") + clean);
}

}  // namespace

Mpris::Mpris(MusicPlayer* player, QObject* parent) : QObject(parent), player_(player) {
  if (!player_) return;
  new MprisRoot(this);
  auto* adaptor = new MprisPlayer(this);

  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) return;
  if (!bus.registerObject(kPath, this)) return;
  // One name per running app; a second Rancha adds its process id, as the specification suggests.
  if (!bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.rancha")) &&
      !bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.rancha.instance%1")
                               .arg(QCoreApplication::applicationPid())))
    return;
  registered_ = true;

  connect(player_, &MusicPlayer::stateChanged, this, [this] {
    notify(kPlayerIface, {{"PlaybackStatus", playbackStatus()},
                          {"CanPlay", player_->loaded() || !player_->queue().isEmpty()},
                          {"CanPause", player_->loaded() || !player_->queue().isEmpty()},
                          {"CanGoNext", player_->loaded()},
                          {"CanGoPrevious", player_->loaded()},
                          {"CanSeek", player_->loaded() && player_->duration() > 0}});
  });
  connect(player_, &MusicPlayer::currentChanged, this, [this] {
    lastDuration_ = player_->duration();
    notify(kPlayerIface, {{"Metadata", metadata()}});
  });
  // The length is often only known a moment after the song starts.
  connect(player_, &MusicPlayer::positionChanged, this, [this] {
    if (player_->duration() == lastDuration_) return;
    lastDuration_ = player_->duration();
    notify(kPlayerIface, {{"Metadata", metadata()}, {"CanSeek", player_->loaded() && lastDuration_ > 0}});
  });
  connect(player_, &MusicPlayer::volumeChanged, this, [this, adaptor] {
    notify(kPlayerIface, {{"Volume", adaptor->volume()}});
  });
  connect(player_, &MusicPlayer::modeChanged, this, [this] {
    notify(kPlayerIface, {{"LoopStatus", loopStatus()}, {"Shuffle", player_->shuffle()}});
  });
  connect(player_, &MusicPlayer::seeked, adaptor,
          [adaptor](double seconds) { emit adaptor->Seeked(qlonglong(seconds * 1e6)); });
}

QVariantMap Mpris::metadata() const {
  QVariantMap m;
  if (!player_ || !player_->loaded()) {
    m.insert("mpris:trackid", QVariant::fromValue(trackPath(QString())));
    return m;
  }
  m.insert("mpris:trackid", QVariant::fromValue(trackPath(player_->currentItemId())));
  if (player_->duration() > 0) m.insert("mpris:length", qlonglong(player_->duration() * 1e6));
  if (!player_->title().isEmpty()) m.insert("xesam:title", player_->title());
  if (!player_->artist().isEmpty()) m.insert("xesam:artist", QStringList{player_->artist()});
  if (!player_->album().isEmpty()) m.insert("xesam:album", player_->album());
  if (!player_->currentPath().isEmpty())
    m.insert("xesam:url", QUrl::fromLocalFile(player_->currentPath()).toString());
  return m;
}

QString Mpris::playbackStatus() const {
  if (!player_ || !player_->loaded()) return QStringLiteral("Stopped");
  return player_->playing() ? QStringLiteral("Playing") : QStringLiteral("Paused");
}

QString Mpris::loopStatus() const {
  const QString r = player_ ? player_->repeat() : QString();
  if (r == "one") return QStringLiteral("Track");
  if (r == "all") return QStringLiteral("Playlist");
  return QStringLiteral("None");
}

void Mpris::notify(const QString& iface, const QVariantMap& changed) {
  if (!registered_) return;
  QDBusMessage msg = QDBusMessage::createSignal(kPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                QStringLiteral("PropertiesChanged"));
  msg << iface << changed << QStringList();
  QDBusConnection::sessionBus().send(msg);
}

// --- org.mpris.MediaPlayer2 ---

void MprisRoot::Raise() {
  for (QWindow* w : QGuiApplication::topLevelWindows()) {
    if (w->isVisible() && !(w->flags() & Qt::Tool)) {
      w->raise();
      w->requestActivate();
      return;
    }
  }
}

// --- org.mpris.MediaPlayer2.Player ---

void MprisPlayer::setLoopStatus(const QString& value) {
  if (auto* p = m_->player())
    p->setRepeat(value == "Track" ? QStringLiteral("one") : value == "Playlist" ? QStringLiteral("all")
                                                                                : QStringLiteral("off"));
}
bool MprisPlayer::shuffle() const { return m_->player() && m_->player()->shuffle(); }
void MprisPlayer::setShuffle(bool value) {
  if (auto* p = m_->player()) p->setShuffle(value);
}
double MprisPlayer::volume() const {
  auto* p = m_->player();
  if (!p || p->muted()) return 0.0;
  return p->volume() / 100.0;
}
void MprisPlayer::setVolume(double value) {
  auto* p = m_->player();
  if (!p) return;
  const int v = qBound(0, int(value * 100 + 0.5), 100);
  p->setVolume(v);
  if (v > 0 && p->muted()) p->setMuted(false);
}
qlonglong MprisPlayer::position() const {
  return m_->player() ? qlonglong(m_->player()->position() * 1e6) : 0;
}
bool MprisPlayer::canGo() const { return m_->player() && m_->player()->loaded(); }
bool MprisPlayer::canPlay() const {
  auto* p = m_->player();
  return p && (p->loaded() || !p->queue().isEmpty());
}
bool MprisPlayer::canSeek() const {
  auto* p = m_->player();
  return p && p->loaded() && p->duration() > 0;
}

void MprisPlayer::Next() { if (auto* p = m_->player()) p->next(); }
void MprisPlayer::Previous() { if (auto* p = m_->player()) p->previous(); }
void MprisPlayer::Pause() { if (auto* p = m_->player()) p->pause(); }
void MprisPlayer::PlayPause() { if (auto* p = m_->player()) p->togglePause(); }
void MprisPlayer::Stop() { if (auto* p = m_->player()) p->stop(); }
void MprisPlayer::Play() { if (auto* p = m_->player()) p->play(); }

void MprisPlayer::Seek(qlonglong Offset) {
  auto* p = m_->player();
  if (!p || !canSeek()) return;
  const double to = p->position() + Offset / 1e6;
  if (to >= p->duration()) p->next();  // the specification: past the end = the next track
  else p->seek(qMax(0.0, to));
}

void MprisPlayer::SetPosition(const QDBusObjectPath& TrackId, qlonglong Position) {
  auto* p = m_->player();
  if (!p || !canSeek()) return;
  if (TrackId.path() != trackPath(p->currentItemId()).path()) return;  // a stale request
  const double to = Position / 1e6;
  if (to < 0 || to > p->duration()) return;
  p->seek(to);
}
