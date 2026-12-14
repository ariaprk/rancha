#pragma once
#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QAudioSink;
class QMediaDevices;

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
  /// Looks at the sound packs folder again (after the user added or changed a pack).
  Q_INVOKABLE void rescan();
  /// Opens the sound packs folder (made when it is not there yet).
  Q_INVOKABLE void openPacksFolder() const;

 signals:
  void enabledChanged();
  void packChanged();
  void packsChanged();

 private:
  void load();  // reads the sounds of the active pack into memory
  void addPack(const QString& folder, const QString& id, bool builtIn);
  void playNow(const QString& id);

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
  QHash<QString, Sound> sounds_;
  QList<QAudioSink*> playing_;  // at most a few at once
  QMediaDevices* devices_ = nullptr;
  bool loaded_ = false;
  quint64 waitTicket_ = 0;  // a waiting "tap"/"pop"/"close" plays only if this is unchanged
  QElapsedTimer lastAny_;   // when the last sound (any) started
  QHash<QString, QElapsedTimer> lastPlayed_;
};
