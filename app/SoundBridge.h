#pragma once
#include <atomic>

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#ifdef RANCHA_HAVE_MULTIMEDIA
#include <QAudioDevice>
#endif

class QAudioSink;
class QMediaDevices;
class QThread;
class QTimer;

// The app's sounds (R11 sounds). Plays the sounds of the chosen sound pack: the one Rancha ships
// ("marimba", in the app's resources) or one the user put in their sound packs folder
// (<data>/rancha/sounds/<id>/pack.json, see rancha/sound_packs.h). A sound a pack leaves out comes
// from the pack Rancha ships. Main.qml ties `enabled` and `pack` to Settings.
// Built without Qt Multimedia, `available` is false and play() does nothing.
class SoundBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
  /// The pack Settings asks for. When it is not there (or broken), activePack is the default one.
  Q_PROPERTY(QString pack READ pack WRITE setPack NOTIFY packChanged)
  Q_PROPERTY(QString activePack READ activePack NOTIFY packChanged)
  /// [{id, name, author, description, builtIn, count, error}]: every pack found, the broken ones too
  /// (with `error` saying why; they cannot be picked). count = how many of the sounds it has.
  Q_PROPERTY(QVariantList packs READ packs NOTIFY packsChanged)
  Q_PROPERTY(QString packsFolder READ packsFolder CONSTANT)
  Q_PROPERTY(int soundCount READ soundCount CONSTANT)

 public:
  explicit SoundBridge(QObject* parent = nullptr);
  ~SoundBridge() override;
  static SoundBridge* instance() { return s_instance; }

  bool available() const;
  bool enabled() const { return enabled_; }
  void setEnabled(bool value);
  QString pack() const { return pack_; }
  void setPack(const QString& value);
  QString activePack() const { return active_; }
  QVariantList packs() const { return packs_; }
  QString packsFolder() const;
  int soundCount() const;

  /// Plays one sound ("tap", "bp_move", … see rancha/sound_packs.h) when sounds are on.
  /// The same sound again within a few milliseconds is skipped, so fast scrolling is not a buzz.
  Q_INVOKABLE void play(const QString& id);
  /// Plays a few sounds of the active pack, even when sounds are off (the Settings "Try" button).
  Q_INVOKABLE void preview();
  /// Plays a single .wav file, even when sounds are off (the Store's "Play sample" button). A path may be a local file
  /// or a Qt resource (:/sounds/...).
  Q_INVOKABLE void playFile(const QString& path);
  /// Looks at the sound packs folder again (after the user added or changed a pack).
  Q_INVOKABLE void rescan();
  /// Opens the sound packs folder (made when it is not there yet).
  Q_INVOKABLE void openPacksFolder() const;
  /// Starts looking up the default sound output on its own thread (takes seconds the first time on Windows). Call it
  /// early, when sounds are on; the sound thread then uses that same result.
  static void prefetchOutput();

 signals:
  void enabledChanged();
  void packChanged();
  void packsChanged();

 private:
  // Main thread: load() hands the pack to the audio thread, playNow() asks it to play one sound.
  void load();
  void addPack(const QString& folder, const QString& id, bool builtIn);
  void playNow(const QString& id);
  void ensureThread();  // starts the audio thread (once)
  // Audio thread only: reading the .wav files, opening the sound device, the sinks.
  void loadSounds(const QHash<QString, QString>& own, const QHash<QString, QString>& base);
  void warmUp();  // opens the sound device once with a silent sound, so the first real sound does not wait for it
  void playOnWorker(const QString& id);
#ifdef RANCHA_HAVE_MULTIMEDIA
  // Audio thread: the default output, looked up ONCE (the lookup took 2.4 s the first time on Windows) and kept until
  // the list of outputs changes.
  QAudioDevice outputDevice();
#endif

  bool enabled_ = false;
  QString pack_;
  QString active_;
  QVariantList packs_;
  QHash<QString, QHash<QString, QString>> packFiles_;  // pack id -> sound id -> file path, for the packs that can be used
  // One sound, read from its .wav (rancha::parseWav). Rancha plays it itself with a QAudioSink:
  // QSoundEffect played nothing at all on Linux with PipeWire (Qt 6.12).
  struct Sound {
    int sampleRate = 0;
    int channels = 0;
    int format = 0;  // rancha::WavSound::Format
    QByteArray samples;
  };
  bool readSound(const QString& path, Sound& out) const;
  void playSoundOnWorker(const Sound& sound);
  // These four belong to the audio thread (worker_ lives on thread_); the main thread never touches them.
  QHash<QString, Sound> sounds_;
  QList<QAudioSink*> playing_;  // at most a few at once
#ifdef Q_OS_WIN
  // Windows plays with waveOut (winmm), not Qt Multimedia: its first sound came 2+ s late (Qt probes every format of
  // every output device before opening one).
  struct WinVoice;
  void playWin(const Sound& sound);
  void reapWin(bool all);
  QList<WinVoice*> winPlaying_;
  QTimer* winTimer_ = nullptr;
#endif
  QMediaDevices* devices_ = nullptr;
#ifdef RANCHA_HAVE_MULTIMEDIA
  QAudioDevice output_;
#endif
  bool outputValid_ = false;
  bool firstOutputTaken_ = false;  // the result of the lookup started at launch has been taken
  QHash<QString, QElapsedTimer> lastPlayed_;
  QThread* thread_ = nullptr;
  QObject* worker_ = nullptr;  // lives on thread_; the target of the work sent there
  bool loaded_ = false;
  bool warmed_ = false;  // the sound device has been opened once (asked for once)
  std::atomic<bool> deviceReady_{false};  // the audio thread has opened the device: until then play() drops sounds
  quint64 waitTicket_ = 0;  // a waiting "tap"/"pop"/"close" plays only if this is unchanged
  QElapsedTimer lastAny_;   // when the last sound (any) started
  static inline SoundBridge* s_instance = nullptr;
};
