#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>

class MusicPlayer;

// Media keys and the desktop's media controls on Linux (R11): MPRIS 2 on the session bus, written from the
// freedesktop.org MPRIS 2 specification. Mpris is the object at /org/mpris/MediaPlayer2; the two adaptors below
// are its two interfaces. Only built when Qt DBus is found (RANCHA_MPRIS).
class Mpris : public QObject {
  Q_OBJECT
 public:
  explicit Mpris(MusicPlayer* player, QObject* parent = nullptr);
  bool registered() const { return registered_; }
  MusicPlayer* player() const { return player_; }

  QVariantMap metadata() const;
  QString playbackStatus() const;
  QString loopStatus() const;

 private:
  void notify(const QString& iface, const QVariantMap& changed);

  QPointer<MusicPlayer> player_;
  bool registered_ = false;
  double lastDuration_ = -1;
};

// org.mpris.MediaPlayer2: who the player is.
class MprisRoot : public QDBusAbstractAdaptor {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
  Q_PROPERTY(bool CanQuit READ canQuit)
  Q_PROPERTY(bool CanRaise READ canRaise)
  Q_PROPERTY(bool HasTrackList READ hasTrackList)
  Q_PROPERTY(QString Identity READ identity)
  Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes)
  Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes)
 public:
  explicit MprisRoot(Mpris* parent) : QDBusAbstractAdaptor(parent) {}
  bool canQuit() const { return false; }
  bool canRaise() const { return true; }
  bool hasTrackList() const { return false; }
  QString identity() const { return QStringLiteral("Rancha"); }
  QStringList supportedUriSchemes() const { return {}; }
  QStringList supportedMimeTypes() const { return {}; }
 public slots:
  void Raise();
  void Quit() {}
};

// org.mpris.MediaPlayer2.Player: the song and the transport.
class MprisPlayer : public QDBusAbstractAdaptor {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
  Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
  Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
  Q_PROPERTY(double Rate READ rate WRITE setRate)
  Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
  Q_PROPERTY(QVariantMap Metadata READ metadata)
  Q_PROPERTY(double Volume READ volume WRITE setVolume)
  Q_PROPERTY(qlonglong Position READ position)
  Q_PROPERTY(double MinimumRate READ rate)
  Q_PROPERTY(double MaximumRate READ rate)
  Q_PROPERTY(bool CanGoNext READ canGo)
  Q_PROPERTY(bool CanGoPrevious READ canGo)
  Q_PROPERTY(bool CanPlay READ canPlay)
  Q_PROPERTY(bool CanPause READ canPlay)
  Q_PROPERTY(bool CanSeek READ canSeek)
  Q_PROPERTY(bool CanControl READ canControl)
 public:
  explicit MprisPlayer(Mpris* parent) : QDBusAbstractAdaptor(parent), m_(parent) {}
  QString playbackStatus() const { return m_->playbackStatus(); }
  QString loopStatus() const { return m_->loopStatus(); }
  void setLoopStatus(const QString& value);
  double rate() const { return 1.0; }
  void setRate(double) {}
  bool shuffle() const;
  void setShuffle(bool value);
  QVariantMap metadata() const { return m_->metadata(); }
  double volume() const;
  void setVolume(double value);
  qlonglong position() const;
  bool canGo() const;
  bool canPlay() const;
  bool canSeek() const;
  bool canControl() const { return true; }
 public slots:
  void Next();
  void Previous();
  void Pause();
  void PlayPause();
  void Stop();
  void Play();
  void Seek(qlonglong Offset);
  void SetPosition(const QDBusObjectPath& TrackId, qlonglong Position);
  void OpenUri(const QString&) {}
 signals:
  void Seeked(qlonglong Position);

 private:
  Mpris* m_;
};
