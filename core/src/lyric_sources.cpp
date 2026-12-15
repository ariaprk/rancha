// Online lyric sources (R11), see rancha/lyric_sources.h. Written from scratch from the public API descriptions.
#include "rancha/lyric_sources.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <optional>
#include <set>

#include <nlohmann/json.hpp>

#include "rancha/lyrics.h"

namespace rancha {

namespace {

using nlohmann::json;

const std::vector<std::string>& knownIds() {
  static const std::vector<std::string> ids = {"local", "lrclib", "lrcmux", "lyricsovh"};
  return ids;
}

std::string trimmed(const std::string& s) {
  std::size_t a = 0;
  std::size_t b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) --b;
  return s.substr(a, b - a);
}

std::string jsonString(const json& j, const char* key) {
  if (!j.is_object()) return {};
  const auto it = j.find(key);
  if (it == j.end() || !it->is_string()) return {};
  return it->get<std::string>();
}

std::optional<std::int64_t> jsonMs(const json& j, const char* key) {
  if (!j.is_object()) return std::nullopt;
  const auto it = j.find(key);
  if (it == j.end() || !it->is_number()) return std::nullopt;
  const double v = it->get<double>();
  if (v < 0) return std::nullopt;
  return static_cast<std::int64_t>(v);
}

struct TimedWord {
  std::optional<std::int64_t> start;
  std::string text;
};
struct TimedLine {
  std::optional<std::int64_t> start;
  std::string text;
  std::vector<TimedWord> words;
};

// Timed lines (from either source) to LRC: enhanced when a line has word times, line-synced otherwise.
// `wantWords` = false writes line times only. Returns "" when nothing has a time.
std::string timedToLrc(const std::vector<TimedLine>& lines, bool wantWords) {
  std::string out;
  bool any = false;
  for (const auto& l : lines) {
    std::optional<std::int64_t> start = l.start;
    bool hasWords = false;
    for (const auto& w : l.words) {
      if (w.start) {
        hasWords = true;
        if (!start) start = w.start;
        break;
      }
    }
    if (!start) continue;
    any = true;
    out += "[" + formatLyricTime(*start) + "]";
    if (wantWords && hasWords) {
      for (const auto& w : l.words) {
        if (w.start) out += "<" + formatLyricTime(*w.start) + ">";
        out += w.text;
      }
    } else {
      out += trimmed(l.text);
    }
    out += "\n";
  }
  return any ? out : std::string();
}

// One YAML scalar: 'single' (with '' for a quote), "double" (with \" \\ \n \t escapes) or plain; "null"/"~" = empty.
std::optional<std::string> yamlScalar(std::string v) {
  v = trimmed(v);
  if (v.empty() || v == "null" || v == "~") return std::nullopt;
  if (v.front() == '\'' && v.size() >= 2 && v.back() == '\'') {
    std::string out;
    for (std::size_t i = 1; i + 1 < v.size(); ++i) {
      out += v[i];
      if (v[i] == '\'' && i + 2 < v.size() && v[i + 1] == '\'') ++i;
    }
    return out;
  }
  if (v.front() == '"' && v.size() >= 2 && v.back() == '"') {
    std::string out;
    for (std::size_t i = 1; i + 1 < v.size(); ++i) {
      if (v[i] == '\\' && i + 2 < v.size()) {
        const char c = v[++i];
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
      } else {
        out += v[i];
      }
    }
    return out;
  }
  return v;
}

std::optional<std::int64_t> yamlMs(const std::string& v) {
  const auto s = yamlScalar(v);
  if (!s || s->empty()) return std::nullopt;
  std::string digits = *s;
  const std::size_t dot = digits.find('.');
  if (dot != std::string::npos) digits = digits.substr(0, dot);
  if (digits.empty() || digits.size() > 12 ||
      !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
    return std::nullopt;
  return std::stoll(digits);
}

}  // namespace

std::vector<std::string> defaultLyricSourceOrder() { return knownIds(); }

bool lyricSourceGivesSynced(const std::string& id) { return id == "lrclib" || id == "lrcmux"; }

std::string lyricSourceName(const std::string& id) {
  if (id == "local") return "Local file";
  if (id == "lrclib") return "LRCLIB";
  if (id == "lrcmux") return "lrcmux";
  if (id == "lyricsovh") return "lyrics.ovh";
  return {};
}

std::vector<std::string> cleanLyricSourceOrder(const std::vector<std::string>& ids) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const auto& id : ids) {
    if (std::find(knownIds().begin(), knownIds().end(), id) == knownIds().end()) continue;
    if (seen.insert(id).second) out.push_back(id);
  }
  return out;
}

std::string urlEncode(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    if (std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      char b[4];
      std::snprintf(b, sizeof b, "%%%02X", c);
      out += b;
    }
  }
  return out;
}

std::string lyricRequestUrl(const std::string& sourceId, const LyricQuery& q) {
  const std::string artist = trimmed(q.artist);
  const std::string title = trimmed(q.title);
  if (artist.empty() || title.empty()) return {};
  if (sourceId == "lrclib") {
    std::string url = "https://lrclib.net/api/get?artist_name=" + urlEncode(artist) + "&track_name=" + urlEncode(title);
    const std::string album = trimmed(q.album);
    if (!album.empty()) url += "&album_name=" + urlEncode(album);
    if (q.durationSec > 0) url += "&duration=" + std::to_string(q.durationSec);
    return url;
  }
  if (sourceId == "lrcmux")
    return "https://api.lrcmux.dev/get?artist=" + urlEncode(artist) + "&title=" + urlEncode(title) + "&format=json";
  if (sourceId == "lyricsovh") return "https://api.lyrics.ovh/v1/" + urlEncode(artist) + "/" + urlEncode(title);
  return {};
}

std::string lyricsfileToLrc(const std::string& yaml) {
  std::vector<TimedLine> lines;
  bool inLines = false;
  bool inWords = false;
  std::size_t pos = 0;
  while (pos < yaml.size()) {
    std::size_t nl = yaml.find('\n', pos);
    if (nl == std::string::npos) nl = yaml.size();
    std::string row = yaml.substr(pos, nl - pos);
    pos = nl + 1;
    if (!row.empty() && row.back() == '\r') row.pop_back();
    if (trimmed(row).empty() || trimmed(row)[0] == '#') continue;

    std::size_t indent = 0;
    while (indent < row.size() && row[indent] == ' ') ++indent;
    std::string body = row.substr(indent);

    if (indent == 0 && body.rfind("- ", 0) != 0) {  // a top-level key
      inLines = body.rfind("lines:", 0) == 0;
      inWords = false;
      continue;
    }
    if (!inLines) continue;

    bool item = false;
    if (body.rfind("- ", 0) == 0) {
      item = true;
      body = body.substr(2);
      indent += 2;
    }
    const std::size_t colon = body.find(':');
    if (colon == std::string::npos) continue;
    const std::string key = trimmed(body.substr(0, colon));
    const std::string value = body.substr(colon + 1);

    if (indent == 2) {  // a line's own keys
      if (item) {
        lines.emplace_back();
        inWords = false;
      }
      if (lines.empty()) continue;
      if (key == "words") {
        inWords = true;
      } else if (key == "text") {
        lines.back().text = yamlScalar(value).value_or("");
        inWords = false;
      } else if (key == "start_ms") {
        lines.back().start = yamlMs(value);
        inWords = false;
      } else {
        inWords = false;
      }
    } else if (indent == 4 && inWords && !lines.empty()) {  // a word's keys
      if (item) lines.back().words.emplace_back();
      if (lines.back().words.empty()) continue;
      if (key == "text") lines.back().words.back().text = yamlScalar(value).value_or("");
      if (key == "start_ms") lines.back().words.back().start = yamlMs(value);
    }
  }
  const bool anyWords = std::any_of(lines.begin(), lines.end(), [](const TimedLine& l) {
    return std::any_of(l.words.begin(), l.words.end(), [](const TimedWord& w) { return w.start.has_value(); });
  });
  return anyWords ? timedToLrc(lines, true) : std::string();
}

LyricResult parseLyricReply(const std::string& sourceId, const std::string& body) {
  LyricResult r;
  const json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return r;

  if (sourceId == "lrclib") {
    if (j.value("instrumental", false)) {
      r.found = true;
      r.instrumental = true;
      return r;
    }
    std::string text;
    const std::string lyricsfile = jsonString(j, "lyricsfile");
    if (!lyricsfile.empty()) text = lyricsfileToLrc(lyricsfile);
    if (text.empty()) text = jsonString(j, "syncedLyrics");
    if (trimmed(text).empty()) text = jsonString(j, "plainLyrics");
    if (trimmed(text).empty()) return r;
    r.found = true;
    r.lrc = text;
    return r;
  }

  if (sourceId == "lrcmux") {
    const json meta = j.contains("meta") && j["meta"].is_object() ? j["meta"] : json::object();
    const json rows = j.contains("lines") && j["lines"].is_array() ? j["lines"] : json::array();
    if (meta.value("instrumental", false)) {
      r.found = true;
      r.instrumental = true;
      return r;
    }
    if (rows.empty()) return r;
    std::vector<TimedLine> lines;
    std::string plain;
    for (const auto& row : rows) {
      TimedLine l;
      l.text = jsonString(row, "text");
      l.start = jsonMs(row, "start");
      if (row.is_object() && row.contains("words") && row["words"].is_array()) {
        for (const auto& w : row["words"]) l.words.push_back({jsonMs(w, "start"), jsonString(w, "text")});
      }
      plain += l.text + "\n";
      lines.push_back(std::move(l));
    }
    const std::string level = jsonString(meta, "level");
    std::string text;
    if (level == "word" || level == "line") text = timedToLrc(lines, level == "word");
    if (text.empty()) text = plain;
    if (trimmed(text).empty()) return r;
    r.found = true;
    r.lrc = text;
    return r;
  }

  if (sourceId == "lyricsovh") {
    std::string text = jsonString(j, "lyrics");
    // lyrics.ovh separates lines with \r\n and sometimes puts "Paroles de la chanson ..." as the first line.
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    if (text.rfind("Paroles de la chanson", 0) == 0) {
      const std::size_t nl = text.find('\n');
      text = nl == std::string::npos ? std::string() : text.substr(nl + 1);
    }
    if (trimmed(text).empty()) return r;
    r.found = true;
    r.lrc = text;
    return r;
  }
  return r;
}

}  // namespace rancha
