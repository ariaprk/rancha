// Lyrics parsing and writing (R11), see rancha/lyrics.h. Written from scratch.
#include "rancha/lyrics.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <optional>

namespace rancha {

namespace {

bool allDigits(const std::string& s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

std::string trim(const std::string& s) {
  std::size_t a = 0;
  std::size_t b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) --b;
  return s.substr(a, b - a);
}

// "mm:ss", "mm:ss.x", "mm:ss.xx", "mm:ss.xxx" and the "mm:ss:xx" some tools write.
std::optional<std::int64_t> parseTime(const std::string& s) {
  const std::size_t colon = s.find(':');
  if (colon == std::string::npos) return std::nullopt;
  const std::string mm = s.substr(0, colon);
  std::string rest = s.substr(colon + 1);
  std::string ss = rest;
  std::string frac;
  const std::size_t sep = rest.find_first_of(".:");
  if (sep != std::string::npos) {
    ss = rest.substr(0, sep);
    frac = rest.substr(sep + 1);
    if (!allDigits(frac) || frac.size() > 3) return std::nullopt;
  }
  if (!allDigits(mm) || mm.size() > 4 || !allDigits(ss) || ss.size() > 2) return std::nullopt;
  const std::int64_t sec = std::stoll(ss);
  if (sec > 59) return std::nullopt;
  std::int64_t ms = 0;
  if (!frac.empty()) {
    ms = std::stoll(frac);
    if (frac.size() == 1) ms *= 100;
    if (frac.size() == 2) ms *= 10;
  }
  return std::stoll(mm) * 60000 + sec * 1000 + ms;
}

// Splits "<t>Word <t>by <t>word" into words. Text before the first tag starts with the line.
std::vector<LyricWord> parseWords(const std::string& text, std::int64_t lineStart) {
  std::vector<LyricWord> words;
  bool anyTag = false;
  std::int64_t cur = lineStart;
  std::string buf;
  std::size_t i = 0;
  auto flush = [&]() {
    if (!buf.empty()) words.push_back({cur, buf});
    buf.clear();
  };
  while (i < text.size()) {
    if (text[i] == '<') {
      const std::size_t close = text.find('>', i + 1);
      if (close != std::string::npos) {
        if (auto t = parseTime(text.substr(i + 1, close - i - 1))) {
          flush();
          cur = *t;
          anyTag = true;
          i = close + 1;
          continue;
        }
      }
    }
    buf += text[i++];
  }
  flush();
  if (!anyTag) return {};
  return words;
}

std::string pad2(std::int64_t v) {
  char b[24];
  std::snprintf(b, sizeof b, "%02lld", static_cast<long long>(v));
  return b;
}

}  // namespace

std::string formatLyricTime(std::int64_t ms) {
  if (ms < 0) ms = 0;
  return pad2(ms / 60000) + ":" + pad2((ms / 1000) % 60) + "." + pad2((ms % 1000) / 10);
}

Lyrics parseLyrics(const std::string& text) {
  Lyrics out;
  std::vector<LyricLine> timed;
  std::vector<LyricLine> plain;

  std::size_t pos = 0;
  while (pos <= text.size()) {
    std::size_t nl = text.find('\n', pos);
    if (nl == std::string::npos) nl = text.size();
    std::string line = text.substr(pos, nl - pos);
    pos = nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF && static_cast<unsigned char>(line[1]) == 0xBB &&
        static_cast<unsigned char>(line[2]) == 0xBF)
      line.erase(0, 3);  // UTF-8 BOM

    std::vector<std::int64_t> times;
    bool wasTag = false;
    std::size_t i = 0;
    while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i])) != 0) ++i;
    while (i < line.size() && line[i] == '[') {
      const std::size_t close = line.find(']', i + 1);
      if (close == std::string::npos) break;
      const std::string inner = line.substr(i + 1, close - i - 1);
      if (auto t = parseTime(inner)) {
        times.push_back(*t);
      } else {
        const std::size_t colon = inner.find(':');
        const std::string key = colon == std::string::npos ? "" : trim(inner.substr(0, colon));
        const bool isKey = !key.empty() && times.empty() &&
                           std::all_of(key.begin(), key.end(), [](unsigned char c) { return std::isalpha(c) != 0; });
        if (!isKey) break;  // not a tag: the rest is text
        std::string k = key;
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        out.tags[k] = trim(inner.substr(colon + 1));
        wasTag = true;
      }
      i = close + 1;
    }
    const std::string rest = line.substr(i);
    if (times.empty()) {
      if (wasTag && trim(rest).empty()) continue;
      LyricLine l;
      l.text = wasTag ? line : trim(line);
      plain.push_back(l);
      continue;
    }
    for (std::int64_t t : times) {
      LyricLine l;
      l.startMs = t;
      l.words = parseWords(rest, t);
      if (l.words.empty()) {
        l.text = trim(rest);
      } else {
        for (const auto& w : l.words) l.text += w.text;
        l.text = trim(l.text);
      }
      timed.push_back(std::move(l));
    }
  }

  if (timed.empty()) {
    // Plain lyrics: drop blank lines at the start and the end, keep the ones in between (verse breaks).
    while (!plain.empty() && plain.back().text.empty()) plain.pop_back();
    std::size_t first = 0;
    while (first < plain.size() && plain[first].text.empty()) ++first;
    out.lines.assign(plain.begin() + static_cast<std::ptrdiff_t>(first), plain.end());
    return out;
  }

  std::int64_t offset = 0;
  if (auto it = out.tags.find("offset"); it != out.tags.end()) {
    std::string v = it->second;
    bool neg = false;
    if (!v.empty() && (v[0] == '+' || v[0] == '-')) {
      neg = v[0] == '-';
      v.erase(0, 1);
    }
    if (allDigits(v) && v.size() < 9) offset = neg ? -std::stoll(v) : std::stoll(v);
    out.tags.erase(it);
  }
  for (auto& l : timed) {
    l.startMs = std::max<std::int64_t>(0, l.startMs - offset);
    for (auto& w : l.words) w.startMs = std::max<std::int64_t>(0, w.startMs - offset);
    if (!l.words.empty()) out.wordSynced = true;
  }
  std::stable_sort(timed.begin(), timed.end(), [](const LyricLine& a, const LyricLine& b) { return a.startMs < b.startMs; });
  for (std::size_t k = 0; k + 1 < timed.size(); ++k) timed[k].endMs = timed[k + 1].startMs;
  out.synced = true;
  out.lines = std::move(timed);
  return out;
}

std::string formatLyrics(const Lyrics& lyrics) {
  std::string out;
  for (const auto& [k, v] : lyrics.tags) {
    if (k == "offset") continue;
    out += "[" + k + ":" + v + "]\n";
  }
  for (const auto& l : lyrics.lines) {
    if (lyrics.synced && l.startMs >= 0) {
      out += "[" + formatLyricTime(l.startMs) + "]";
      if (!l.words.empty()) {
        for (const auto& w : l.words) out += "<" + formatLyricTime(w.startMs) + ">" + w.text;
      } else {
        out += l.text;
      }
    } else {
      out += l.text;
    }
    out += "\n";
  }
  return out;
}

int lyricLineAt(const Lyrics& lyrics, std::int64_t ms) {
  if (!lyrics.synced || lyrics.lines.empty()) return -1;
  const auto it = std::upper_bound(lyrics.lines.begin(), lyrics.lines.end(), ms,
                                   [](std::int64_t t, const LyricLine& l) { return t < l.startMs; });
  return static_cast<int>(it - lyrics.lines.begin()) - 1;
}

int lyricWordAt(const Lyrics& lyrics, int line, std::int64_t ms) {
  if (line < 0 || line >= static_cast<int>(lyrics.lines.size())) return -1;
  const auto& words = lyrics.lines[static_cast<std::size_t>(line)].words;
  const auto it =
      std::upper_bound(words.begin(), words.end(), ms, [](std::int64_t t, const LyricWord& w) { return t < w.startMs; });
  return static_cast<int>(it - words.begin()) - 1;
}

}  // namespace rancha
