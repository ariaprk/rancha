#include "LyricsBridge.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <fstream>

#include "MusicPlayer.h"
#include "SettingsAccess.h"
#include "SongListModel.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/music_list.h"
#include "rancha/music_tags.h"
#include "rancha/settings.h"

namespace {

constexpr qint64 kMaxLyricBytes = 2 * 1024 * 1024;  // a reply or a file bigger than this is not lyrics

QString q(const std::string& s) { return QString::fromStdString(s); }

std::string readText(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  std::string text;
  text.resize(static_cast<std::size_t>(kMaxLyricBytes));
  in.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<std::size_t>(in.gcount()));
  // A UTF-8 byte order mark would end up in the first line.
  if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
  return text;
}

bool writeText(const std::filesystem::path& file, const std::string& text) {
  std::error_code ec;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
  const auto tmp = std::filesystem::path(file).concat(".tmp");
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out) return false;
  }
  std::filesystem::rename(tmp, file, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    return false;
  }
  return true;
}

bool blank(const std::string& s) { return s.find_first_not_of(" \t\r\n") == std::string::npos; }

// [mm:ss], [mm:ss.x], [mm:ss.xx], [mm:ss.xxx] (also ':' before the fraction) and the same in <...>.
const QRegularExpression& timeTag() {
  static const QRegularExpression re(QStringLiteral(R"(([\[<])(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?([\]>]))"));
  return re;
}
const QRegularExpression& leadingLineTags() {
  static const QRegularExpression re(QStringLiteral(R"(^\s*(?:\[\d{1,3}:\d{1,2}(?:[.:]\d{1,3})?\]\s*)+)"));
  return re;
}
const QRegularExpression& wordTag() {
  static const QRegularExpression re(QStringLiteral(R"(<\d{1,3}:\d{1,2}(?:[.:]\d{1,3})?>)"));
  return re;
}

qint64 tagMs(const QRegularExpressionMatch& m) {
  const qint64 min = m.captured(2).toLongLong();
  const qint64 sec = m.captured(3).toLongLong();
  QString frac = m.captured(4);
  qint64 ms = 0;
  if (!frac.isEmpty()) {
    while (frac.size() < 3) frac += QLatin1Char('0');
    ms = frac.left(3).toLongLong();
  }
  return (min * 60 + sec) * 1000 + ms;
}

QString timeText(qint64 ms) { return q(rancha::formatLyricTime(std::max<qint64>(0, ms))); }

QVariantList linesOf(const rancha::Lyrics& lyrics) {
  QVariantList out;
  for (const auto& line : lyrics.lines) {
    QVariantList words;
    for (const auto& w : line.words)
      words << QVariantMap{{"start", static_cast<double>(w.startMs)}, {"text", q(w.text)}};
    out << QVariantMap{{"start", static_cast<double>(line.startMs)},
                       {"end", static_cast<double>(line.endMs)},
                       {"text", q(line.text)},
                       {"words", words}};
  }
  return out;
}

bool safeId(const std::string& id) {
  return !id.empty() && id.size() <= 64 &&
         std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-'; });
}

}  // namespace

LyricsBridge::LyricsBridge(QObject* parent) : QObject(parent), net_(new QNetworkAccessManager(this)) {}

std::filesystem::path LyricsBridge::cacheFileFor(const std::string& itemId) {
  if (!safeId(itemId)) return {};
  try {
    return rancha::dataPaths().lyrics() / (itemId + ".lrc");
  } catch (const std::exception&) {
    return {};
  }
}

QString LyricsBridge::sourceName() const {
  if (source_ == QLatin1String("file")) return tr("Lyric file");
  if (source_ == QLatin1String("tags")) return tr("Song tags");
  if (source_ == QLatin1String("cache")) return tr("Downloaded");
  if (source_.isEmpty()) return {};
  return q(rancha::lyricSourceName(source_.toStdString()));
}

// ---- loading ---------------------------------------------------------------------------------------------------

void LyricsBridge::loadCurrent() {
  if (offsetMs_ != 0) { offsetMs_ = 0; emit offsetChanged(); }  // per song only
  MusicPlayer* player = MusicPlayer::instance();
  if (!player || !player->loaded()) {
    ++generation_;
    path_.clear();
    itemId_.clear();
    clear(QStringLiteral("none"));
    return;
  }
  QVariantMap song{{"path", player->currentPath()},     {"itemId", player->currentItemId()},
                   {"title", player->title()},          {"artist", player->artist()},
                   {"album", player->album()},          {"duration", player->duration()}};
  // The song list knows the tags better than mpv's guess from the file name.
  if (auto* list = SongListModel::instance()) {
    const QVariantMap known = list->songById(player->currentItemId());
    for (const char* key : {"title", "artist", "album", "duration"})
      if (!known.value(key).toString().isEmpty() && known.value(key).toString() != QLatin1String("0"))
        song.insert(key, known.value(key));
  }
  if (song.value("path").toString() == path_ && status_ != QLatin1String("none")) return;  // same song
  load(song);
}

void LyricsBridge::load(const QVariantMap& song) {
  if (offsetMs_ != 0) { offsetMs_ = 0; emit offsetChanged(); }  // per song only
  rancha::LyricQuery query;
  query.artist = song.value("artist").toString().trimmed().toStdString();
  query.title = song.value("title").toString().trimmed().toStdString();
  query.album = song.value("album").toString().trimmed().toStdString();
  query.durationSec = static_cast<int>(std::lround(std::max(0.0, song.value("duration").toDouble())));
  startLoad(song.value("path").toString(), song.value("itemId").toString(), query);
}

void LyricsBridge::startLoad(const QString& path, const QString& itemId, const rancha::LyricQuery& query) {
  ++generation_;
  path_ = path;
  itemId_ = itemId;
  query_ = query;
  if (path.isEmpty()) {
    clear(QStringLiteral("none"));
    return;
  }
  if (loadLocal()) return;
  bool autoFetch = false;
  if (auto* store = sharedSettingsStoreOrNull()) autoFetch = store->get().musicLyricsAutoFetch;
  if (autoFetch) {
    search();
  } else {
    clear(QStringLiteral("notFound"));
  }
}

bool LyricsBridge::loadLocal() {
  const std::string path = path_.toStdString();
  std::error_code ec;
  const auto lrc = rancha::pathFromUtf8(rancha::lyricFileFor(path));
  if (std::filesystem::is_regular_file(lrc, ec)) {
    const std::string text = readText(lrc);
    if (!blank(text)) {
      show(text, QStringLiteral("file"));
      return true;
    }
  }
  const rancha::MusicInfo info = rancha::readMusicInfo(path);
  if (info.ok && !blank(info.tags.lyrics)) {
    show(info.tags.lyrics, QStringLiteral("tags"));
    return true;
  }
  const auto cached = cacheFileFor(itemId_.toStdString());
  if (!cached.empty() && std::filesystem::is_regular_file(cached, ec)) {
    const std::string text = readText(cached);
    if (!blank(text)) {
      show(text, QStringLiteral("cache"));
      return true;
    }
  }
  return false;
}

void LyricsBridge::search(const QString& sourceId) {
  if (path_.isEmpty()) return;
  ++generation_;
  order_.clear();
  next_ = 0;
  sawInstrumental_ = false;
  plainFound_.clear();
  plainSource_.clear();
  if (!sourceId.isEmpty()) {
    order_.push_back(sourceId.toStdString());
  } else {
    std::vector<std::string> ids = rancha::defaultLyricSourceOrder();
    if (auto* store = sharedSettingsStoreOrNull()) ids = store->get().musicLyricSources;
    for (const auto& id : rancha::cleanLyricSourceOrder(ids))
      if (id != "local") order_.push_back(id);
  }
  if (query_.artist.empty() || query_.title.empty() || order_.empty()) {
    clear(QStringLiteral("notFound"));
    return;
  }
  // Drop the previous song's lines at once: while a search runs the pane says it is looking, instead of
  // showing stale lyrics until the reply arrives.
  clear(QStringLiteral("loading"));
  tryNextSource();
}

void LyricsBridge::tryNextSource() {
  while (next_ < order_.size()) {
    const std::string id = order_[next_++];
    // plain words already in hand: only sources that can give synced lyrics are still worth asking
    if (!plainFound_.empty() && !rancha::lyricSourceGivesSynced(id)) continue;
    const std::string url = rancha::lyricRequestUrl(id, query_);
    if (url.empty()) continue;
    QNetworkRequest request(QUrl::fromEncoded(QByteArray::fromStdString(url)));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply* reply = net_->get(request);
    const int gen = generation_;
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, id] {
      reply->deleteLater();
      if (gen != generation_) return;  // another song (or another search) since
      const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      if (reply->error() == QNetworkReply::NoError && code == 200 && reply->bytesAvailable() <= kMaxLyricBytes) {
        const rancha::LyricResult result = rancha::parseLyricReply(id, reply->readAll().toStdString());
        if (result.found && !blank(result.lrc)) {
          // plain words while synced sources remain: hold them and keep looking, like Tauon
          if (!rancha::parseLyrics(result.lrc).synced && next_ < order_.size()) {
            if (plainFound_.empty()) { plainFound_ = result.lrc; plainSource_ = id; }
            tryNextSource();
            return;
          }
          keepFound(result.lrc, id);
          return;
        }
        if (result.instrumental) sawInstrumental_ = true;
      }
      tryNextSource();
    });
    return;
  }
  if (!plainFound_.empty()) {  // no synced lyrics anywhere: the plain words found earlier
    keepFound(plainFound_, plainSource_);
    return;
  }
  clear(sawInstrumental_ ? QStringLiteral("instrumental") : QStringLiteral("notFound"));
}

void LyricsBridge::keepFound(const std::string& lrc, const std::string& id) {
  // Keep what was found at once (R11 fix): into the song's tags, so it travels with the file and is there
  // the next time the song plays; the data folder copy is the fallback for files TagLib cannot write.
  std::string body = lrc;
  if (!body.empty() && body.back() != '\n') body += '\n';
  bool kept = false;
  rancha::MusicInfo info = rancha::readMusicInfo(path_.toStdString());
  // found online: replaces whatever the tag had before (the user asked for the search)
  if (info.ok) {
    info.tags.lyrics = body;
    kept = rancha::writeMusicTags(path_.toStdString(), info.tags);
  }
  const auto cache = cacheFileFor(itemId_.toStdString());
  if (!cache.empty()) kept = writeText(cache, body) || kept;
  if (!kept) qWarning("Rancha: lyrics found but could not be kept for %s", qPrintable(path_));
  show(lrc, q(id));
  if (auto* list = SongListModel::instance()) list->refreshSong(itemId_);
}

void LyricsBridge::show(const std::string& lrc, const QString& source) {
  lyrics_ = rancha::parseLyrics(lrc);
  text_ = q(lrc);
  lines_ = linesOf(lyrics_);
  source_ = source;
  status_ = lyrics_.lines.empty() ? QStringLiteral("notFound") : QStringLiteral("found");
  currentLine_ = currentWord_ = -1;
  emit lyricsChanged();
  emit positionChanged();
}

void LyricsBridge::clear(const QString& status) {
  lyrics_ = {};
  lines_.clear();
  text_.clear();
  source_.clear();
  status_ = status;
  currentLine_ = currentWord_ = -1;
  emit lyricsChanged();
  emit positionChanged();
}

void LyricsBridge::setOffsetMs(int ms) {
  ms = std::clamp(ms, -30000, 30000);
  if (ms == offsetMs_) return;
  offsetMs_ = ms;
  emit offsetChanged();
  setPosition(lastSeconds_);  // move the highlight now, not at the next tick
}

void LyricsBridge::setPosition(double seconds) {
  lastSeconds_ = seconds;
  if (!lyrics_.synced) return;
  const auto ms = static_cast<std::int64_t>(std::llround(seconds * 1000.0)) + offsetMs_;
  const int line = rancha::lyricLineAt(lyrics_, ms);
  const int word = line >= 0 ? rancha::lyricWordAt(lyrics_, line, ms) : -1;
  if (line == currentLine_ && word == currentWord_) return;
  currentLine_ = line;
  currentWord_ = word;
  emit positionChanged();
}

// ---- saving ----------------------------------------------------------------------------------------------------

QString LyricsBridge::save(const QString& text, bool intoTags) {
  if (path_.isEmpty()) return tr("No song is open.");
  const std::string path = path_.toStdString();
  std::string body = text.toStdString();
  if (!body.empty() && body.back() != '\n') body += '\n';
  QString error;
  if (intoTags) {
    rancha::MusicInfo info = rancha::readMusicInfo(path);
    if (!info.ok) return tr("The song's tags could not be read.");
    info.tags.lyrics = blank(body) ? std::string() : body;
    if (!rancha::writeMusicTags(path, info.tags)) return tr("The lyrics could not be written into the song.");
  } else {
    const auto file = rancha::pathFromUtf8(rancha::lyricFileFor(path));
    std::error_code ec;
    if (blank(body)) {
      std::filesystem::remove(file, ec);  // an empty editor removes the lyric file
    } else if (!writeText(file, body)) {
      // A read-only music folder: keep them in the data folder instead.
      const auto cache = cacheFileFor(itemId_.toStdString());
      if (cache.empty() || !writeText(cache, body)) return tr("The lyric file could not be written.");
      error = tr("The song's folder cannot be written; the lyrics were kept in Rancha's data folder.");
    }
  }
  ++generation_;
  if (!loadLocal()) clear(QStringLiteral("notFound"));
  if (auto* list = SongListModel::instance()) list->refreshSong(itemId_);
  emit saved(itemId_);
  return error;
}

// ---- editor helpers --------------------------------------------------------------------------------------------

QVariantMap LyricsBridge::parse(const QString& text) const {
  const rancha::Lyrics lyrics = rancha::parseLyrics(text.toStdString());
  return {{"synced", lyrics.synced}, {"wordSynced", lyrics.wordSynced}, {"lines", linesOf(lyrics)}};
}

QString LyricsBridge::formatTime(double seconds) const {
  return timeText(static_cast<qint64>(std::llround(std::max(0.0, seconds) * 1000.0)));
}

QString LyricsBridge::stampLine(const QString& text, int line, double seconds) const {
  QStringList lines = text.split(QLatin1Char('\n'));
  if (line < 0 || line >= lines.size()) return text;
  QString body = lines[line];
  body.remove(leadingLineTags());
  lines[line] = QLatin1Char('[') + formatTime(seconds) + QLatin1Char(']') + body;
  return lines.join(QLatin1Char('\n'));
}

QString LyricsBridge::clearLineTimes(const QString& text, int line) const {
  QStringList lines = text.split(QLatin1Char('\n'));
  if (line < 0 || line >= lines.size()) return text;
  lines[line].remove(leadingLineTags());
  lines[line].remove(wordTag());
  return lines.join(QLatin1Char('\n'));
}

QString LyricsBridge::stampWord(const QString& text, int line, int word, double seconds) const {
  QStringList lines = text.split(QLatin1Char('\n'));
  if (line < 0 || line >= lines.size() || word < 0) return text;
  const QString& whole = lines[line];
  const auto head = leadingLineTags().match(whole);
  const QString prefix = head.hasMatch() ? head.captured(0) : QString();
  const QString body = whole.mid(prefix.size());

  // The words without their <time> tags, and the time each one had.
  QString clean;
  std::vector<std::pair<int, qint64>> tags;  // (offset in clean, ms)
  int last = 0;
  auto it = wordTag().globalMatch(body);
  while (it.hasNext()) {
    const auto m = it.next();
    clean += body.mid(last, m.capturedStart() - last);
    const auto t = timeTag().match(m.captured(0));
    tags.emplace_back(static_cast<int>(clean.size()), t.hasMatch() ? tagMs(t) : 0);
    last = m.capturedEnd();
  }
  clean += body.mid(last);

  std::vector<int> starts;  // where each word starts in `clean`
  for (int i = 0; i < clean.size(); ++i)
    if (!clean[i].isSpace() && (i == 0 || clean[i - 1].isSpace())) starts.push_back(i);
  if (word >= static_cast<int>(starts.size())) return text;

  std::vector<qint64> times(starts.size(), -1);
  for (const auto& [offset, ms] : tags) {
    // A tag belongs to the word that starts at or right after it.
    const auto w = std::lower_bound(starts.begin(), starts.end(), offset) - starts.begin();
    if (w < static_cast<std::ptrdiff_t>(starts.size())) times[static_cast<std::size_t>(w)] = ms;
  }
  times[static_cast<std::size_t>(word)] = static_cast<qint64>(std::llround(std::max(0.0, seconds) * 1000.0));

  QString rebuilt = clean.left(starts.front());
  for (std::size_t w = 0; w < starts.size(); ++w) {
    const int end = w + 1 < starts.size() ? starts[w + 1] : static_cast<int>(clean.size());
    if (times[w] >= 0) rebuilt += QLatin1Char('<') + timeText(times[w]) + QLatin1Char('>');
    rebuilt += clean.mid(starts[w], end - starts[w]);
  }
  // A word-synced line needs a line time too: the first word's, when it has none.
  QString linePrefix = prefix;
  if (linePrefix.isEmpty() && times.front() >= 0)
    linePrefix = QLatin1Char('[') + timeText(times.front()) + QLatin1Char(']');
  lines[line] = linePrefix + rebuilt;
  return lines.join(QLatin1Char('\n'));
}

QString LyricsBridge::shiftAll(const QString& text, int deltaMs) const {
  QString out;
  int last = 0;
  auto it = timeTag().globalMatch(text);
  while (it.hasNext()) {
    const auto m = it.next();
    out += text.mid(last, m.capturedStart() - last);
    // Brackets must pair up: "[...]" or "<...>".
    const bool square = m.captured(1) == QLatin1String("[");
    if (square != (m.captured(5) == QLatin1String("]"))) {
      out += m.captured(0);
    } else {
      out += m.captured(1) + timeText(tagMs(m) + deltaMs) + m.captured(5);
    }
    last = m.capturedEnd();
  }
  out += text.mid(last);
  return out;
}

QString LyricsBridge::stripTimes(const QString& text) const {
  static const QRegularExpression meta(QStringLiteral(R"(^\s*\[[A-Za-z]+:[^\]]*\]\s*$)"));
  QStringList out;
  for (QString line : text.split(QLatin1Char('\n'))) {
    if (meta.match(line).hasMatch()) continue;  // [ar:...], [offset:...]
    line.remove(leadingLineTags());
    line.remove(wordTag());
    out << line;
  }
  return out.join(QLatin1Char('\n'));
}
