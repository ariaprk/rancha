#include "SoundBridge.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <future>
#include <memory>
#include <string>

#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/sound_packs.h"

#ifdef RANCHA_HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QBuffer>
#include <QMediaDevices>
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#endif

namespace {

constexpr qint64 kPackJsonLimit = 64 * 1024;
constexpr int kWaitMs = 80;  // sounds this close together belong to one user action: only one of them plays
constexpr qint64 kRepeatMs = 35;  // the same sound again sooner than this is skipped
constexpr int kAtOnce = 8;        // sounds playing at the same time; more are skipped
constexpr float kVolume = 0.8f;

#ifdef Q_OS_WIN
// waveOut has no volume of its own for one sound: the samples are scaled by `gain` instead.
QByteArray scaledSamples(const QByteArray& in, int sampleFormat, float gain) {
  QByteArray out = in;
  out.detach();
  switch (rancha::WavSound::Format(sampleFormat)) {
    case rancha::WavSound::Format::UInt8: {
      auto* p = reinterpret_cast<quint8*>(out.data());
      for (qsizetype i = 0; i < out.size(); ++i) p[i] = quint8(qBound(0, int((float(p[i]) - 128.0f) * gain + 128.5f), 255));
      break;
    }
    case rancha::WavSound::Format::Int16: {
      auto* p = reinterpret_cast<qint16*>(out.data());
      for (qsizetype i = 0; i < out.size() / 2; ++i) p[i] = qint16(float(p[i]) * gain);
      break;
    }
    case rancha::WavSound::Format::Int32: {
      auto* p = reinterpret_cast<qint32*>(out.data());
      for (qsizetype i = 0; i < out.size() / 4; ++i) p[i] = qint32(double(p[i]) * double(gain));
      break;
    }
    case rancha::WavSound::Format::Float: {
      auto* p = reinterpret_cast<float*>(out.data());
      for (qsizetype i = 0; i < out.size() / 4; ++i) p[i] *= gain;
      break;
    }
  }
  return out;
}
#endif

#ifdef RANCHA_HAVE_MULTIMEDIA
QAudioFormat audioFormat(int sampleRate, int channels, int sampleFormat) {
  QAudioFormat format;
  format.setSampleRate(sampleRate);
  format.setChannelCount(channels);
  switch (rancha::WavSound::Format(sampleFormat)) {
    case rancha::WavSound::Format::UInt8: format.setSampleFormat(QAudioFormat::UInt8); break;
    case rancha::WavSound::Format::Int16: format.setSampleFormat(QAudioFormat::Int16); break;
    case rancha::WavSound::Format::Int32: format.setSampleFormat(QAudioFormat::Int32); break;
    case rancha::WavSound::Format::Float: format.setSampleFormat(QAudioFormat::Float); break;
  }
  return format;
}
#endif

#ifdef RANCHA_HAVE_MULTIMEDIA
// Looking up the default sound output the first time takes seconds on Windows. It runs ONCE, on its own thread, started
// as early as possible (SoundBridge::prefetchOutput); the audio thread waits for that same result instead of looking
// again at the same time (two lookups together made each other slower).
struct OutputLookup {
  std::shared_future<QAudioDevice> device;
};
OutputLookup& outputLookup() {
  static OutputLookup lookup = [] {
    OutputLookup l;
    l.device = std::async(std::launch::async, [] { return QMediaDevices::defaultAudioOutput(); }).share();
    return l;
  }();
  return lookup;
}
#endif

QString defaultPack() { return QString::fromLatin1(rancha::kDefaultSoundPack); }
QString builtInFolder() { return QStringLiteral(":/sounds/") + defaultPack(); }

const char* kHowTo =
    "Rancha sound packs\n"
    "==================\n"
    "\n"
    "Each pack is a folder here. Its name can only have a-z, 0-9, - and _ (for example my-pack).\n"
    "In it: the sound files (.wav) and a pack.json like this:\n"
    "\n"
    "{\n"
    "  \"format\": 1,\n"
    "  \"name\": \"My pack\",\n"
    "  \"author\": \"Me\",\n"
    "  \"description\": \"What it sounds like\",\n"
    "  \"sounds\": {\n"
    "    \"tap\": \"tap.wav\",\n"
    "    \"bp_move\": \"move.wav\"\n"
    "  }\n"
    "}\n"
    "\n"
    "A pack does not need every sound; the ones it leaves out come from Rancha's own pack.\n"
    "The files: plain (PCM) .wav, 8, 16, 24 or 32 bit or 32-bit float, mono or stereo.\n"
    "Keep them short and small (at most 4 MB each). The sounds:\n"
    "\n";

const char* kWhen[][2] = {
    {"tap", "a click on a button, a tab or a menu item"},
    {"toggle_on", "a switch turned on, a box ticked"},
    {"toggle_off", "a switch turned off, a tick taken away"},
    {"open", "a menu, a dialog or a panel opens"},
    {"close", "a menu, a dialog or a panel closes"},
    {"pop", "added to favorites, small actions on a card"},
    {"lift", "a card picked up to move it"},
    {"drop", "a card put down in its new place"},
    {"whoosh", "going to another page or section"},
    {"delete", "an item removed"},
    {"success", "a download or an import finished"},
    {"notify", "something to look at (a message, an update)"},
    {"error", "something went wrong"},
    {"queue_add", "a song added to the queue"},
    {"queue_move", "a song moved up or down in the queue"},
    {"page", "the reader turns a page"},
    {"bp_move", "Big Picture: the selection moves to the next card"},
    {"bp_row", "Big Picture: the selection moves to another row"},
    {"bp_edge", "Big Picture: the end of a list (it cannot go further)"},
    {"bp_select", "Big Picture: A / confirm, an item opens"},
    {"bp_back", "Big Picture: B / back"},
    {"bp_launch", "Big Picture: a game starts"},
    {"bp_enter", "Big Picture opens"},
    {"bp_exit", "Big Picture closes"},
};

}  // namespace

#ifdef Q_OS_WIN
// One sound that is playing through waveOut.
struct SoundBridge::WinVoice {
  HWAVEOUT handle = nullptr;
  WAVEHDR header{};
  QByteArray data;
};
#endif

SoundBridge::SoundBridge(QObject* parent) : QObject(parent), pack_(defaultPack()), active_(defaultPack()) {
  s_instance = this;
  rescan();
}

SoundBridge::~SoundBridge() {
#ifdef RANCHA_HAVE_MULTIMEDIA
  if (thread_) {
    // The sinks and the device list belong to the audio thread: they go there.
    QMetaObject::invokeMethod(
        worker_,
        [this] {
          for (QAudioSink* sink : std::as_const(playing_)) {
            sink->stop();
            delete sink;
          }
          playing_.clear();
#ifdef Q_OS_WIN
          reapWin(true);
#endif
          delete devices_;
          devices_ = nullptr;
        },
        Qt::BlockingQueuedConnection);
    thread_->quit();
    thread_->wait();
  }
#endif
}

void SoundBridge::prefetchOutput() {
#if defined(RANCHA_HAVE_MULTIMEDIA) && !defined(Q_OS_WIN)
  outputLookup();  // (Windows plays with waveOut: there is no output lookup to start)
#endif
}

bool SoundBridge::available() const {
#ifdef RANCHA_HAVE_MULTIMEDIA
  return true;
#else
  return false;
#endif
}

int SoundBridge::soundCount() const { return int(rancha::soundIds().size()); }

QString SoundBridge::packsFolder() const {
  return QString::fromStdString(rancha::utf8Of(rancha::dataPaths().sounds()));
}

void SoundBridge::setEnabled(bool value) {
  if (enabled_ == value) return;
  enabled_ = value;
  // Nothing is read (and no sound device opened) until sounds are on.
  if (enabled_ && !loaded_) load();
  emit enabledChanged();
}

void SoundBridge::setPack(const QString& value) {
  if (pack_ == value) return;
  pack_ = value;
  const QString was = active_;
  active_ = packFiles_.contains(pack_) ? pack_ : defaultPack();
  if (active_ != was && loaded_) load();
  emit packChanged();
}

void SoundBridge::addPack(const QString& folder, const QString& id, bool builtIn) {
  QVariantMap entry{{"id", id}, {"name", id}, {"author", QString()}, {"description", QString()},
                    {"builtIn", builtIn}, {"count", 0}, {"error", QString()}};
  QString error;
  QHash<QString, QString> files;
  QFile json(folder + QStringLiteral("/pack.json"));
  if (!rancha::validSoundPackId(id.toStdString())) {
    error = tr("The folder name can only have a-z, 0-9, - and _.");
  } else if (!json.exists()) {
    error = tr("There is no pack.json in the folder.");
  } else if (json.size() > kPackJsonLimit || !json.open(QIODevice::ReadOnly)) {
    error = tr("pack.json cannot be read.");
  } else {
    std::string why;
    const auto pack = rancha::parseSoundPack(id.toStdString(), json.readAll().toStdString(), &why);
    if (!pack) {
      error = QString::fromStdString(why);
    } else {
      entry["name"] = QString::fromStdString(pack->name);
      entry["author"] = QString::fromStdString(pack->author);
      entry["description"] = QString::fromStdString(pack->description);
      for (const auto& [sound, name] : pack->files) {
        const QString path = folder + QLatin1Char('/') + QString::fromStdString(name);
        const QFileInfo info(path);
        // 44 bytes is a WAV header with no sound in it.
        if (!info.isFile() || info.size() <= 44 || info.size() > qint64(rancha::kSoundFileLimit)) continue;
        files.insert(QString::fromStdString(sound), path);
      }
      if (files.isEmpty()) error = tr("None of the sound files it names are there.");
    }
  }
  entry["count"] = int(files.size());
  entry["error"] = error;
  if (error.isEmpty()) packFiles_.insert(id, files);
  packs_.append(entry);
}

void SoundBridge::rescan() {
  packs_.clear();
  packFiles_.clear();
  addPack(builtInFolder(), defaultPack(), true);
  const QDir dir(packsFolder());
  for (const QFileInfo& folder : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    const QString id = folder.fileName();
    if (id == defaultPack()) {
      packs_.append(QVariantMap{{"id", id}, {"name", id}, {"author", QString()}, {"description", QString()},
                                {"builtIn", false}, {"count", 0},
                                {"error", tr("Rancha's own pack has this name; rename the folder.")}});
      continue;
    }
    addPack(folder.absoluteFilePath(), id, false);
  }
  // Rancha's pack first, then by name; the broken ones last.
  std::stable_sort(packs_.begin() + 1, packs_.end(), [](const QVariant& a, const QVariant& b) {
    const QVariantMap x = a.toMap(), y = b.toMap();
    const bool xBad = !x["error"].toString().isEmpty(), yBad = !y["error"].toString().isEmpty();
    if (xBad != yBad) return yBad;
    return x["name"].toString().compare(y["name"].toString(), Qt::CaseInsensitive) < 0;
  });

  const QString was = active_;
  active_ = packFiles_.contains(pack_) ? pack_ : defaultPack();
  if (loaded_) load();  // the files may have changed even when the pack did not
  emit packsChanged();
  if (active_ != was) emit packChanged();
}

void SoundBridge::ensureThread() {
#ifdef RANCHA_HAVE_MULTIMEDIA
  if (thread_) return;
  // All the sound work (reading the files, opening the sound device, the sinks) runs on this one thread: opening the
  // device the first time takes a second or so on Windows, and on the window's own thread that froze the whole app.
  thread_ = new QThread(this);
  thread_->setObjectName(QStringLiteral("rancha-audio"));
  worker_ = new QObject;
  worker_->moveToThread(thread_);
  connect(thread_, &QThread::finished, worker_, &QObject::deleteLater);
  thread_->start();
#endif
}

// Main thread: hands the pack's files to the audio thread, which reads them and opens the sound device (once).
void SoundBridge::load() {
  loaded_ = true;
#ifdef RANCHA_HAVE_MULTIMEDIA
  ensureThread();
  const QHash<QString, QString> own = packFiles_.value(active_);
  const QHash<QString, QString> base = packFiles_.value(defaultPack());
  const bool warm = !warmed_;
  warmed_ = true;
  QMetaObject::invokeMethod(
      worker_,
      [this, own, base, warm] {
        loadSounds(own, base);
        if (warm) warmUp();
      },
      Qt::QueuedConnection);
#endif
}

// Audio thread.
void SoundBridge::loadSounds(const QHash<QString, QString>& own, const QHash<QString, QString>& base) {
#ifdef RANCHA_HAVE_MULTIMEDIA
  sounds_.clear();
  lastPlayed_.clear();
#ifndef Q_OS_WIN  // waveOut follows the default output by itself, and QMediaDevices would list (probe) every device
  if (!devices_) {
    devices_ = new QMediaDevices;  // so the default output is followed when it changes
    connect(devices_, &QMediaDevices::audioOutputsChanged, worker_, [this] { outputValid_ = false; });
  }
#endif
  for (const std::string& sound : rancha::soundIds()) {
    const QString id = QString::fromStdString(sound);
    // The pack's own file, or (when it has none or it cannot be played) Rancha's.
    for (const QString& path : {own.value(id), base.value(id)}) {
      if (path.isEmpty()) continue;
      Sound loaded;
      if (readSound(path, loaded)) {
        sounds_.insert(id, std::move(loaded));
        break;
      }
    }
  }
#else
  Q_UNUSED(own);
  Q_UNUSED(base);
#endif
}

// Reads one sound file for the audio thread. A mono sound is sent to the speakers as stereo (each sample twice):
// PipeWire plays a one-channel stream only in the left ear of headphones.
bool SoundBridge::readSound(const QString& path, Sound& out) const {
#ifdef RANCHA_HAVE_MULTIMEDIA
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return false;
  if (file.size() > qint64(rancha::kSoundFileLimit) || file.size() <= 44) return false;
  std::string why;
  const auto wav = rancha::parseWav(file.readAll().toStdString(), &why);
  if (!wav) {
    qWarning("Rancha: the sound %s cannot be played: %s", qPrintable(path), why.c_str());
    return false;
  }
  QByteArray samples(wav->samples.data(), qsizetype(wav->samples.size()));
  int channels = wav->channels;
  if (channels == 1) {
    using F = rancha::WavSound::Format;
    const qsizetype width = wav->format == F::UInt8 ? 1 : wav->format == F::Int16 ? 2 : 4;
    QByteArray stereo;
    stereo.reserve(samples.size() * 2);
    for (qsizetype i = 0; i + width <= samples.size(); i += width) {
      stereo.append(samples.constData() + i, width);
      stereo.append(samples.constData() + i, width);
    }
    samples = std::move(stereo);
    channels = 2;
  }
  out = Sound{wav->sampleRate, channels, int(wav->format), std::move(samples)};
  return true;
#else
  Q_UNUSED(path);
  Q_UNUSED(out);
  return false;
#endif
}

#ifdef RANCHA_HAVE_MULTIMEDIA
// Audio thread.
QAudioDevice SoundBridge::outputDevice() {
  if (!outputValid_) {
    if (!firstOutputTaken_) {
      output_ = outputLookup().device.get();  // the one started at launch (waits if it is still running)
      firstOutputTaken_ = true;
    } else {
      output_ = QMediaDevices::defaultAudioOutput();  // the outputs changed
    }
    outputValid_ = true;
  }
  return output_;
}
#endif

// Audio thread: opens the sound device once with a silent sound, so the first real sound does not wait for it.
void SoundBridge::warmUp() {
#ifdef RANCHA_HAVE_MULTIMEDIA
#ifdef Q_OS_WIN
  // waveOut opens the device in a few ms when a sound plays: nothing to open ahead of time.
  deviceReady_ = true;
  return;
#endif
  if (sounds_.isEmpty()) return;
  const Sound sound = sounds_.constBegin().value();
  const QAudioFormat format = audioFormat(sound.sampleRate, sound.channels, sound.format);
  auto* buffer = new QBuffer;
  buffer->setData(QByteArray(qsizetype(format.bytesPerFrame()) * (format.sampleRate() / 20), '\0'));  // 50 ms of silence
  buffer->open(QIODevice::ReadOnly);
  auto* sink = new QAudioSink(outputDevice(), format);
  sink->setVolume(0.0f);
  sink->start(buffer);
  deviceReady_ = true;
  QTimer::singleShot(200, worker_, [sink, buffer] {
    sink->stop();
    delete sink;
    delete buffer;
  });
#endif
}

#ifdef Q_OS_WIN
// Audio thread: plays one sound with waveOut (winmm). Qt Multimedia needs 2+ s on Windows before its first sound (it
// probes every format of every output device); waveOut opens the default output in a few ms.
void SoundBridge::playWin(const Sound& sound) {
  using F = rancha::WavSound::Format;
  const F format = F(sound.format);
  const WORD bits = format == F::UInt8 ? 8 : format == F::Int16 ? 16 : 32;
  WAVEFORMATEX wf{};
  wf.wFormatTag = format == F::Float ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
  wf.nChannels = WORD(sound.channels);
  wf.nSamplesPerSec = DWORD(sound.sampleRate);
  wf.wBitsPerSample = bits;
  wf.nBlockAlign = WORD(wf.nChannels * bits / 8);
  wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;

  auto voice = std::make_unique<WinVoice>();
  voice->data = scaledSamples(sound.samples, sound.format, kVolume);
  if (waveOutOpen(&voice->handle, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return;
  voice->header.lpData = voice->data.data();
  voice->header.dwBufferLength = DWORD(voice->data.size());
  if (waveOutPrepareHeader(voice->handle, &voice->header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
    waveOutClose(voice->handle);
    return;
  }
  if (waveOutWrite(voice->handle, &voice->header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
    waveOutUnprepareHeader(voice->handle, &voice->header, sizeof(WAVEHDR));
    waveOutClose(voice->handle);
    return;
  }
  winPlaying_.append(voice.release());
  if (!winTimer_) {
    winTimer_ = new QTimer(worker_);  // checks now and then which sounds are done
    winTimer_->setInterval(50);
    connect(winTimer_, &QTimer::timeout, worker_, [this] { reapWin(false); });
  }
  if (!winTimer_->isActive()) winTimer_->start();
}

// Audio thread: closes the sounds that are done (all of them, stopped, when `all`).
void SoundBridge::reapWin(bool all) {
  for (qsizetype i = winPlaying_.size() - 1; i >= 0; --i) {
    WinVoice* voice = winPlaying_[i];
    if (!all && !(voice->header.dwFlags & WHDR_DONE)) continue;
    if (all) waveOutReset(voice->handle);
    waveOutUnprepareHeader(voice->handle, &voice->header, sizeof(WAVEHDR));
    waveOutClose(voice->handle);
    delete voice;
    winPlaying_.removeAt(i);
  }
  if (winPlaying_.isEmpty() && winTimer_) winTimer_->stop();
}
#endif

// Main thread: a sound is wanted now.
void SoundBridge::playNow(const QString& id) {
#ifdef RANCHA_HAVE_MULTIMEDIA
  if (!loaded_) load();
  lastAny_.start();
  QMetaObject::invokeMethod(worker_, [this, id] { playOnWorker(id); }, Qt::QueuedConnection);
#else
  Q_UNUSED(id);
#endif
}

// Audio thread: plays one already-read sound.
void SoundBridge::playSoundOnWorker(const Sound& sound) {
#ifdef RANCHA_HAVE_MULTIMEDIA
#ifdef Q_OS_WIN
  if (winPlaying_.size() >= kAtOnce) return;
  playWin(sound);
#else
  if (playing_.size() >= kAtOnce) return;
  const QAudioFormat format = audioFormat(sound.sampleRate, sound.channels, sound.format);
  auto* buffer = new QBuffer;
  buffer->setData(sound.samples);
  buffer->open(QIODevice::ReadOnly);
  auto* sink = new QAudioSink(outputDevice(), format);
  sink->setVolume(kVolume);
  playing_.append(sink);
  // Done (or failed): the sink and its buffer go.
  auto finish = [this, sink, buffer]() {
    if (!playing_.removeOne(sink)) return;
    sink->stop();
    sink->deleteLater();
    buffer->deleteLater();
  };
  connect(sink, &QAudioSink::stateChanged, worker_, [sink, finish](QAudio::State state) {
    if (state == QAudio::IdleState || (state == QAudio::StoppedState && sink->error() != QAudio::NoError)) finish();
  });
  sink->start(buffer);
  if (sink->state() == QAudio::StoppedState) finish();
#endif  // !Q_OS_WIN
#else
  Q_UNUSED(sound);
#endif
}

// Audio thread.
void SoundBridge::playOnWorker(const QString& id) {
#ifdef RANCHA_HAVE_MULTIMEDIA
  const auto found = sounds_.constFind(id);
  if (found == sounds_.constEnd()) return;
  QElapsedTimer& last = lastPlayed_[id];
  if (last.isValid() && last.elapsed() < kRepeatMs) return;
  last.start();
  playSoundOnWorker(*found);
#else
  Q_UNUSED(id);
#endif
}

void SoundBridge::play(const QString& id) {
  if (!enabled_) return;
#ifdef RANCHA_HAVE_MULTIMEDIA
  // The sound device is still being opened: a click sound that came 2 s late is worse than none.
  if (!deviceReady_) return;
#endif
  // One user action makes ONE sound. A click often plays a light sound and then opens something that plays its own
  // (a console tile "tap" + its window "open", a menu "close" + the dialog its item opens, a sidebar "tap" + the
  // section change): the light sounds ("tap", "pop", "close") wait a moment and are dropped when another sound comes,
  // and any sound right after one that just started belongs to the same action and is dropped too.
  if (lastAny_.isValid() && lastAny_.elapsed() < kWaitMs) return;
  const quint64 ticket = ++waitTicket_;
  if (id == QLatin1String("tap") || id == QLatin1String("pop") || id == QLatin1String("close")) {
    QTimer::singleShot(kWaitMs, this, [this, ticket, id] {
      if (ticket == waitTicket_ && enabled_) playNow(id);
    });
    return;
  }
  playNow(id);
}

void SoundBridge::playFile(const QString& path) {
#ifdef RANCHA_HAVE_MULTIMEDIA
  Sound sound;
  if (!readSound(path, sound)) return;
  ensureThread();
  QMetaObject::invokeMethod(worker_, [this, sound = std::move(sound)] { playSoundOnWorker(sound); }, Qt::QueuedConnection);
#else
  Q_UNUSED(path);
#endif
}

void SoundBridge::preview() {
  playNow(QStringLiteral("tap"));
  QTimer::singleShot(280, this, [this]() { playNow(QStringLiteral("toggle_on")); });
  QTimer::singleShot(700, this, [this]() { playNow(QStringLiteral("success")); });
}

void SoundBridge::openPacksFolder() const {
  const QString folder = packsFolder();
  QDir().mkpath(folder);
  // How to make a pack, for whoever opens the folder.
  QFile howTo(folder + QStringLiteral("/HOW-TO.txt"));
  if (!howTo.exists() && howTo.open(QIODevice::WriteOnly | QIODevice::Text)) {
    QByteArray text(kHowTo);
    for (const auto& line : kWhen) text += QByteArray("  ") + line[0] + "  " + line[1] + "\n";
    howTo.write(text);
  }
  QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}
