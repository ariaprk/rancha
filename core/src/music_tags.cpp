// Music tags with TagLib 2 (R11), see rancha/music_tags.h. Written from scratch against TagLib's public API.
#include "rancha/music_tags.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <mutex>

#include <fileref.h>
#include <tdebuglistener.h>
#include <tfile.h>
#include <tpropertymap.h>
#include <tstring.h>
#include <tvariant.h>

namespace rancha {

namespace {

namespace fs = std::filesystem;

TagLib::String tl(const std::string& s) { return TagLib::String(s, TagLib::String::UTF8); }
std::string utf8(const TagLib::String& s) { return s.to8Bit(true); }

// TagLib prints a line to stderr for every obsolete ID3 frame it discards (for example TDAT in
// ID3v2.4 files). Those are harmless, and a music library easily has thousands of them, so the
// listener drops just those lines and keeps every other TagLib message.
class QuietTagLibListener final : public TagLib::DebugListener {
 public:
  void printMessage(const TagLib::String& message) override {
    const std::string text = utf8(message);
    if (text.find("no longer supports the frame type") != std::string::npos) return;
    std::fprintf(stderr, "%s\n", text.c_str());
  }
};

void quietTagLib() {
  static QuietTagLibListener listener;
  static std::once_flag once;
  std::call_once(once, [] { TagLib::setDebugListener(&listener); });
}

// Paths arrive as UTF-8 (from QString::toStdString). On Windows fs::path(std::string) and TagLib's const char* overloads
// read them with the ANSI code page, so a non-ASCII name (Persian, Arabic, ...) can't be opened. Build the path from
// UTF-8 explicitly and pass fs::path::c_str() to TagLib (wchar_t* on Windows, char* elsewhere).
std::filesystem::path pathOf(const std::string& utf8Path) {
  return std::filesystem::path(
      std::u8string(reinterpret_cast<const char8_t*>(utf8Path.data()), utf8Path.size()));
}

bool allDigits(const std::string& s) {
  return !s.empty() && s.size() < 9 &&
         std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

std::string trim(const std::string& s) {
  std::size_t a = 0;
  std::size_t b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) --b;
  return s.substr(a, b - a);
}

// First value of a property, "" when missing.
std::string first(const TagLib::PropertyMap& map, const char* key) {
  const auto it = map.find(key);
  if (it == map.end() || it->second.isEmpty()) return {};
  return utf8(it->second.front());
}

// All values of a property joined with "; " (several artists or genres).
std::string joined(const TagLib::PropertyMap& map, const char* key) {
  const auto it = map.find(key);
  if (it == map.end()) return {};
  std::string out;
  for (const auto& v : it->second) {
    if (!out.empty()) out += "; ";
    out += utf8(v);
  }
  return out;
}

int toInt(const std::string& s) {
  const std::string t = trim(s);
  return allDigits(t) ? std::stoi(t) : 0;
}

// The year from "2019", "2019-05-02" or "2019-05-02T10:00".
int yearOf(const std::string& date) {
  const std::string t = trim(date);
  if (t.size() >= 4 && allDigits(t.substr(0, 4))) return std::stoi(t.substr(0, 4));
  return 0;
}

std::string lowerExt(const std::string& path) {
  std::string e = pathOf(path).extension().string();
  if (!e.empty() && e[0] == '.') e.erase(0, 1);
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

void setOrErase(TagLib::PropertyMap& map, const char* key, const std::string& value) {
  if (trim(value).empty()) {
    map.erase(key);
    return;
  }
  // "; " separated values become several values again, so a multi-artist tag round-trips.
  TagLib::StringList list;
  std::size_t pos = 0;
  while (pos <= value.size()) {
    std::size_t sep = value.find("; ", pos);
    if (sep == std::string::npos) sep = value.size();
    const std::string part = trim(value.substr(pos, sep - pos));
    if (!part.empty()) list.append(tl(part));
    pos = sep + 2;
  }
  map.replace(key, list);
}

std::string pairText(int n, int total) {
  if (n <= 0) return {};
  return total > 0 ? std::to_string(n) + "/" + std::to_string(total) : std::to_string(n);
}

// Index of the front cover in a PICTURE list, else 0.
unsigned int frontIndex(const TagLib::List<TagLib::VariantMap>& pics) {
  for (unsigned int i = 0; i < pics.size(); ++i) {
    const auto it = pics[i].find("pictureType");
    if (it != pics[i].end() && it->second.value<TagLib::String>() == "Front Cover") return i;
  }
  return 0;
}


// Lyrics under another key: an ID3 USLT frame with a description ("LYRICS:<desc>"), or
// UNSYNCEDLYRICS / SYNCEDLYRICS in Vorbis comments and APE tags. Timed text beats plain text,
// then the longer text wins.
std::string otherLyrics(const TagLib::PropertyMap& map) {
  std::string best;
  bool bestTimed = false;
  for (auto it = map.begin(); it != map.end(); ++it) {
    const std::string key = utf8(it->first.upper());
    const bool lyricKey = key.rfind("LYRICS", 0) == 0 || key.rfind("UNSYNCEDLYRICS", 0) == 0 ||
                          key.rfind("SYNCEDLYRICS", 0) == 0;
    if (!lyricKey) continue;
    for (const auto& v : it->second) {
      std::string text = utf8(v);
      if (text.find_first_not_of(" \t\r\n") == std::string::npos) continue;
      const bool timed = text.find("[0") != std::string::npos || text.find("[1") != std::string::npos;
      if ((timed && !bestTimed) || (timed == bestTimed && text.size() > best.size())) {
        best = std::move(text);
        bestTimed = timed;
      }
    }
  }
  return best;
}

}  // namespace

std::pair<int, int> parseNumberPair(const std::string& s) {
  const std::string t = trim(s);
  const std::size_t slash = t.find('/');
  if (slash == std::string::npos) return allDigits(t) ? std::pair<int, int>{std::stoi(t), 0} : std::pair<int, int>{0, 0};
  const std::string a = trim(t.substr(0, slash));
  const std::string b = trim(t.substr(slash + 1));
  if (!allDigits(a)) return {0, 0};
  return {std::stoi(a), allDigits(b) ? std::stoi(b) : 0};
}

std::string imageMimeType(const std::vector<unsigned char>& d) {
  if (d.size() >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return "image/jpeg";
  if (d.size() >= 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') return "image/png";
  if (d.size() >= 12 && d[0] == 'R' && d[1] == 'I' && d[2] == 'F' && d[3] == 'F' && d[8] == 'W' && d[9] == 'E' &&
      d[10] == 'B' && d[11] == 'P')
    return "image/webp";
  return {};
}

MusicInfo readMusicInfo(const std::string& path) {
  quietTagLib();
  MusicInfo info;
  std::error_code ec;
  const fs::path native = pathOf(path);
  if (!fs::is_regular_file(native, ec)) return info;
  TagLib::FileRef f(native.c_str(), true, TagLib::AudioProperties::Average);
  if (f.isNull() || f.file() == nullptr || !f.file()->isValid()) return info;
  // TagLib accepts some files that are not audio at all (an MPEG reader that finds no frame): no sample rate = not audio.
  const TagLib::AudioProperties* props = f.audioProperties();
  if (props == nullptr || props->sampleRate() <= 0) return info;
  info.ok = true;
  info.format = lowerExt(path);

  const TagLib::PropertyMap p = f.file()->properties();
  MusicTags& t = info.tags;
  t.title = first(p, "TITLE");
  t.artist = joined(p, "ARTIST");
  t.album = first(p, "ALBUM");
  t.albumArtist = joined(p, "ALBUMARTIST");
  t.genre = joined(p, "GENRE");
  t.comment = first(p, "COMMENT");
  t.lyrics = first(p, "LYRICS");
  if (t.lyrics.find_first_not_of(" \t\r\n") == std::string::npos) t.lyrics = otherLyrics(p);
  t.year = yearOf(first(p, "DATE"));
  if (t.year == 0) t.year = yearOf(first(p, "ORIGINALDATE"));
  auto [track, trackTotal] = parseNumberPair(first(p, "TRACKNUMBER"));
  auto [disc, discTotal] = parseNumberPair(first(p, "DISCNUMBER"));
  if (trackTotal == 0) trackTotal = toInt(first(p, "TRACKTOTAL"));
  if (trackTotal == 0) trackTotal = toInt(first(p, "TOTALTRACKS"));
  if (discTotal == 0) discTotal = toInt(first(p, "DISCTOTAL"));
  if (discTotal == 0) discTotal = toInt(first(p, "TOTALDISCS"));
  t.track = track;
  t.trackTotal = trackTotal;
  t.disc = disc;
  t.discTotal = discTotal;

  if (const TagLib::AudioProperties* a = f.audioProperties()) {
    info.durationMs = a->lengthInMilliseconds();
    info.bitrateKbps = a->bitrate();
    info.sampleRate = a->sampleRate();
    info.channels = a->channels();
  }
  info.hasCover = !f.file()->complexProperties("PICTURE").isEmpty();
  return info;
}

MusicCover readMusicCover(const std::string& path) {
  quietTagLib();
  MusicCover cover;
  std::error_code ec;
  const fs::path native = pathOf(path);
  if (!fs::is_regular_file(native, ec)) return cover;
  TagLib::FileRef f(native.c_str(), false);
  if (f.isNull() || f.file() == nullptr || !f.file()->isValid()) return cover;
  const auto pics = f.file()->complexProperties("PICTURE");
  if (pics.isEmpty()) return cover;
  const TagLib::VariantMap& pic = pics[frontIndex(pics)];
  const auto data = pic.find("data");
  if (data == pic.end()) return cover;
  const TagLib::ByteVector bytes = data->second.value<TagLib::ByteVector>();
  cover.data.assign(bytes.begin(), bytes.end());
  const auto mime = pic.find("mimeType");
  if (mime != pic.end()) cover.mimeType = utf8(mime->second.value<TagLib::String>());
  if (cover.mimeType.empty() || cover.mimeType.find('/') == std::string::npos) cover.mimeType = imageMimeType(cover.data);
  return cover;
}

bool writeMusicTags(const std::string& path, const MusicTags& t) {
  quietTagLib();
  std::error_code ec;
  const fs::path native = pathOf(path);
  if (!fs::is_regular_file(native, ec)) return false;
  TagLib::FileRef f(native.c_str(), false);
  if (f.isNull() || f.file() == nullptr || !f.file()->isValid() || f.file()->readOnly()) return false;

  TagLib::PropertyMap p = f.file()->properties();
  setOrErase(p, "TITLE", t.title);
  setOrErase(p, "ARTIST", t.artist);
  setOrErase(p, "ALBUM", t.album);
  setOrErase(p, "ALBUMARTIST", t.albumArtist);
  setOrErase(p, "GENRE", t.genre);
  setOrErase(p, "DATE", t.year > 0 ? std::to_string(t.year) : std::string());
  // Comment and lyrics are one value each: a "; " inside them is text, not a separator.
  if (trim(t.comment).empty()) p.erase("COMMENT"); else p.replace("COMMENT", TagLib::StringList(tl(t.comment)));
  if (trim(t.lyrics).empty()) p.erase("LYRICS"); else p.replace("LYRICS", TagLib::StringList(tl(t.lyrics)));
  setOrErase(p, "TRACKNUMBER", pairText(t.track, t.trackTotal));
  setOrErase(p, "DISCNUMBER", pairText(t.disc, t.discTotal));
  // Formats that keep the totals apart (Vorbis comments) would otherwise keep an old total.
  for (const char* k : {"TRACKTOTAL", "TOTALTRACKS", "DISCTOTAL", "TOTALDISCS"}) p.erase(k);

  f.file()->setProperties(p);
  return f.file()->save();
}

bool writeMusicCover(const std::string& path, const MusicCover& cover) {
  quietTagLib();
  std::error_code ec;
  const fs::path native = pathOf(path);
  if (!fs::is_regular_file(native, ec)) return false;
  TagLib::FileRef f(native.c_str(), false);
  if (f.isNull() || f.file() == nullptr || !f.file()->isValid() || f.file()->readOnly()) return false;

  TagLib::List<TagLib::VariantMap> pics;
  if (!cover.data.empty()) {
    std::string mime = cover.mimeType.empty() ? imageMimeType(cover.data) : cover.mimeType;
    if (mime.empty()) return false;  // not an image we know
    TagLib::VariantMap pic;
    pic.insert("data", TagLib::ByteVector(reinterpret_cast<const char*>(cover.data.data()),
                                          static_cast<unsigned int>(cover.data.size())));
    pic.insert("mimeType", tl(mime));
    pic.insert("pictureType", TagLib::String("Front Cover"));
    pic.insert("description", TagLib::String(""));
    pics.append(pic);
  }
  if (!f.file()->setComplexProperties("PICTURE", pics) && !pics.isEmpty()) return false;
  return f.file()->save();
}

}  // namespace rancha
