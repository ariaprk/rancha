#include "rancha/retroarch_downloads.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>

namespace rancha {

namespace {

bool startsWith(std::string_view text, std::string_view start) {
  return text.size() >= start.size() && text.substr(0, start.size()) == start;
}
bool endsWith(std::string_view text, std::string_view end) {
  return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}
bool isDigit(char c) { return c >= '0' && c <= '9'; }

/// "1.21.0": three groups of digits split by dots, nothing else.
bool isDottedVersion(std::string_view text) {
  int groups = 0;
  std::size_t i = 0;
  while (i < text.size()) {
    const std::size_t start = i;
    while (i < text.size() && isDigit(text[i])) ++i;
    if (i == start || i - start > 6) return false;
    ++groups;
    if (i == text.size()) break;
    if (text[i] != '.') return false;
    ++i;
    if (i == text.size()) return false;
  }
  return groups == 3;
}

const char* coreExtension(EmuHost host) { return host == EmuHost::Windows ? "dll" : "so"; }

bool isSafeRelative(const std::string& file) {
  return !file.empty() && file.front() != '/' && file.find("..") == std::string::npos &&
         file.find('\\') == std::string::npos;
}

}  // namespace

int compareDottedVersions(std::string_view a, std::string_view b) {
  auto next = [](std::string_view& text) -> long long {
    long long value = 0;
    std::size_t i = 0;
    while (i < text.size() && text[i] != '.') {
      if (isDigit(text[i]) && value < 1000000000) value = value * 10 + (text[i] - '0');
      ++i;
    }
    text.remove_prefix(i < text.size() ? i + 1 : i);
    return value;
  };
  while (!a.empty() || !b.empty()) {
    const long long x = next(a);
    const long long y = next(b);
    if (x != y) return x < y ? -1 : 1;
  }
  return 0;
}

std::optional<std::string> latestRetroArchVersion(std::string_view html) {
  std::optional<std::string> best;
  constexpr std::string_view kHref = "href=\"";
  std::size_t at = 0;
  while ((at = html.find(kHref, at)) != std::string_view::npos) {
    at += kHref.size();
    const std::size_t end = html.find('"', at);
    if (end == std::string_view::npos) break;
    std::string_view href = html.substr(at, end - at);
    at = end + 1;
    // The page may link "1.21.0/", "/stable/1.21.0/" or the full address.
    if (startsWith(href, kRetroArchStableIndex)) href.remove_prefix(std::string_view(kRetroArchStableIndex).size());
    while (startsWith(href, "/")) href.remove_prefix(1);
    if (startsWith(href, "stable/")) href.remove_prefix(7);
    if (!endsWith(href, "/")) continue;
    href.remove_suffix(1);
    if (!isDottedVersion(href)) continue;
    if (!best || compareDottedVersions(href, *best) > 0) best = std::string(href);
  }
  return best;
}

std::string retroArchDownloadUrl(std::string_view version, EmuHost host) {
  if (!isDottedVersion(version)) return {};
  const char* path = host == EmuHost::Windows ? "/windows/x86_64/RetroArch.7z" : "/linux/x86_64/RetroArch.7z";
  return std::string(kRetroArchStableIndex) + std::string(version) + path;
}

bool isLibretroUrl(std::string_view url) {
  if (!startsWith(url, kLibretroBuildbot) || url.size() == std::string_view(kLibretroBuildbot).size()) return false;
  if (url.find("..") != std::string_view::npos) return false;
  for (const char c : url) {
    if (static_cast<unsigned char>(c) <= ' ' || c == '\\' || c == '?' || c == '#' || c == '@') return false;
  }
  return true;
}

std::string retroArchFolderName(std::string_view version) {
  return isDottedVersion(version) ? "retroarch-" + std::string(version) : std::string();
}

std::string pickRetroArchProgram(EmuHost host, const std::vector<std::string>& files) {
  // Lower rank wins first, then the least deep path, then alphabetical order.
  auto rankOf = [host](std::string_view name) -> int {
    if (host == EmuHost::Windows) return name == "retroarch.exe" ? 0 : -1;
    if (globMatch("RetroArch-Linux-x86_64*.AppImage", name)) return 0;
    if (name == "retroarch") return 1;
    return -1;
  };
  std::string best;
  int bestRank = 99, bestDepth = kMaxProgramDepth + 1;
  for (const std::string& file : files) {
    if (!isSafeRelative(file)) continue;
    const int depth = static_cast<int>(std::count(file.begin(), file.end(), '/'));
    if (depth > kMaxProgramDepth) continue;
    const std::size_t slash = file.rfind('/');
    const std::string_view name = std::string_view(file).substr(slash == std::string::npos ? 0 : slash + 1);
    const int rank = rankOf(name);
    if (rank < 0) continue;
    if (rank < bestRank || (rank == bestRank && (depth < bestDepth || (depth == bestDepth && file < best)))) {
      best = file;
      bestRank = rank;
      bestDepth = depth;
    }
  }
  return best;
}

std::string libretroCoresBase(EmuHost host) {
  return std::string(kLibretroBuildbot) +
         (host == EmuHost::Windows ? "nightly/windows/x86_64/latest/" : "nightly/linux/x86_64/latest/");
}

std::string libretroCoresIndexUrl(EmuHost host) { return libretroCoresBase(host) + ".index-extended"; }

bool isSafeCoreId(std::string_view core) {
  if (core.empty() || core.size() > 64) return false;
  return std::all_of(core.begin(), core.end(),
                     [](char c) { return (c >= 'a' && c <= 'z') || isDigit(c) || c == '_'; });
}

std::string libretroCoreFile(std::string_view core, EmuHost host) {
  if (!isSafeCoreId(core)) return {};
  return std::string(core) + "_libretro." + coreExtension(host);
}

std::vector<LibretroCore> parseLibretroIndex(std::string_view text, EmuHost host) {
  const std::string suffix = std::string("_libretro.") + coreExtension(host) + ".zip";
  std::map<std::string, LibretroCore> byId;
  std::size_t at = 0;
  while (at < text.size()) {
    std::size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(at, end - at);
    at = end + 1;
    std::array<std::string_view, 3> parts;
    std::size_t count = 0, i = 0;
    while (i < line.size() && count < 4) {
      while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
      const std::size_t start = i;
      while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) ++i;
      if (i > start) {
        if (count < 3) parts[count] = line.substr(start, i - start);
        ++count;
      }
    }
    if (count != 3) continue;
    const std::string_view date = parts[0], crc = parts[1], zip = parts[2];
    if (crc.size() != 8 || !std::all_of(crc.begin(), crc.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }))
      continue;
    if (!endsWith(zip, suffix)) continue;
    const std::string_view id = zip.substr(0, zip.size() - suffix.size());
    if (!isSafeCoreId(id)) continue;
    LibretroCore core;
    core.id = std::string(id);
    core.date = std::string(date.substr(0, std::min<std::size_t>(date.size(), 10)));
    core.crc32 = static_cast<std::uint32_t>(std::stoul(std::string(crc), nullptr, 16));
    core.zipName = std::string(zip);
    byId.emplace(core.id, std::move(core));  // the first line of an id wins
  }
  std::vector<LibretroCore> out;
  out.reserve(byId.size());
  for (auto& [id, core] : byId) out.push_back(std::move(core));
  return out;
}

std::uint32_t crc32Update(std::uint32_t crc, const void* data, std::size_t size) {
  static const std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t n = 0; n < 256; ++n) {
      std::uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[n] = c;
    }
    return t;
  }();
  const auto* bytes = static_cast<const unsigned char*>(data);
  crc = ~crc;
  for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ bytes[i]) & 0xFFu] ^ (crc >> 8);
  return ~crc;
}

}  // namespace rancha
