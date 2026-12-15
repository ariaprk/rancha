#include "SoundBridge.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <string>

#include "rancha/sound_packs.h"

#ifdef RANCHA_HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QBuffer>
#include <QMediaDevices>
#endif

namespace {

constexpr qint64 kPackJsonLimit = 64 * 1024;
constexpr int kWaitMs = 80;  // sounds this close together belong to one user action: only one of them plays
constexpr qint64 kRepeatMs = 35;  // the same sound again sooner than this is skipped
constexpr int kAtOnce = 8;        // sounds playing at the same time; more are skipped
constexpr float kVolume = 0.8f;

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

SoundBridge::SoundBridge(QObject* parent) : QObject(parent), pack_(defaultPack()), active_(defaultPack()) {
  rescan();
}

SoundBridge::~SoundBridge() = default;  // the sinks and buffers are children

bool SoundBridge::available() const {
#ifdef RANCHA_HAVE_MULTIMEDIA
  return true;
#else
  return false;
#endif
}

int SoundBridge::soundCount() const { return int(rancha::soundIds().size()); }

QString SoundBridge::packsFolder() const {
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/rancha/sounds");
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

void SoundBridge::load() {
  loaded_ = true;
  sounds_.clear();
  lastPlayed_.clear();
#ifdef RANCHA_HAVE_MULTIMEDIA
  if (!devices_) devices_ = new QMediaDevices(this);  // so the default output is followed when it changes
  const QHash<QString, QString> own = packFiles_.value(active_);
  const QHash<QString, QString> base = packFiles_.value(defaultPack());
  for (const std::string& sound : rancha::soundIds()) {
    const QString id = QString::fromStdString(sound);
    // The pack's own file, or (when it has none or it cannot be played) Rancha's.
    for (const QString& path : {own.value(id), base.value(id)}) {
      if (path.isEmpty()) continue;
      QFile file(path);
      if (file.size() > qint64(rancha::kSoundFileLimit) || !file.open(QIODevice::ReadOnly)) continue;
      std::string why;
      const auto wav = rancha::parseWav(file.readAll().toStdString(), &why);
      if (!wav) {
        qWarning("Rancha: the sound %s cannot be played: %s", qPrintable(path), why.c_str());
        continue;
      }
      QByteArray samples(wav->samples.data(), qsizetype(wav->samples.size()));
      int channels = wav->channels;
      // A mono sound is sent to the speakers as stereo (each sample twice): PipeWire plays a one-channel stream
      // only in the left ear of headphones.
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
      sounds_.insert(id, Sound{wav->sampleRate, channels, int(wav->format), std::move(samples)});
      break;
    }
  }
#endif
}

void SoundBridge::playNow(const QString& id) {
#ifdef RANCHA_HAVE_MULTIMEDIA
  if (!loaded_) load();
  const auto found = sounds_.constFind(id);
  if (found == sounds_.constEnd() || playing_.size() >= kAtOnce) return;
  QElapsedTimer& last = lastPlayed_[id];
  if (last.isValid() && last.elapsed() < kRepeatMs) return;
  last.start();
  lastAny_.start();

  QAudioFormat format;
  format.setSampleRate(found->sampleRate);
  format.setChannelCount(found->channels);
  switch (rancha::WavSound::Format(found->format)) {
    case rancha::WavSound::Format::UInt8: format.setSampleFormat(QAudioFormat::UInt8); break;
    case rancha::WavSound::Format::Int16: format.setSampleFormat(QAudioFormat::Int16); break;
    case rancha::WavSound::Format::Int32: format.setSampleFormat(QAudioFormat::Int32); break;
    case rancha::WavSound::Format::Float: format.setSampleFormat(QAudioFormat::Float); break;
  }
  auto* buffer = new QBuffer(this);
  buffer->setData(found->samples);
  buffer->open(QIODevice::ReadOnly);
  auto* sink = new QAudioSink(QMediaDevices::defaultAudioOutput(), format, this);
  sink->setVolume(kVolume);
  playing_.append(sink);
  // Done (or failed): the sink and its buffer go.
  auto finish = [this, sink, buffer]() {
    if (!playing_.removeOne(sink)) return;
    sink->stop();
    sink->deleteLater();
    buffer->deleteLater();
  };
  connect(sink, &QAudioSink::stateChanged, this, [sink, finish](QAudio::State state) {
    if (state == QAudio::IdleState || (state == QAudio::StoppedState && sink->error() != QAudio::NoError)) finish();
  });
  sink->start(buffer);
  if (sink->state() == QAudio::StoppedState) finish();
#else
  Q_UNUSED(id);
#endif
}

void SoundBridge::play(const QString& id) {
  if (!enabled_) return;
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
