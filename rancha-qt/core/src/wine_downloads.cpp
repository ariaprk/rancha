#include "rancha/wine_downloads.h"

#include <algorithm>
#include <cctype>
#include <nlohmann/json.hpp>
#include <set>

namespace rancha {
namespace {

bool startsWith(std::string_view text, std::string_view start) {
  return text.size() >= start.size() && text.substr(0, start.size()) == start;
}
bool endsWith(std::string_view text, std::string_view end) {
  return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}
std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}
bool isHex(std::string_view text) {
  return std::all_of(text.begin(), text.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
}
std::string_view trim(std::string_view text) {
  const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  while (!text.empty() && space(text.front())) text.remove_prefix(1);
  while (!text.empty() && space(text.back())) text.remove_suffix(1);
  return text;
}

constexpr std::string_view kTarballEnds[] = {".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2"};

std::string_view tarballStem(std::string_view name) {
  for (std::string_view end : kTarballEnds) {
    if (endsWith(name, end)) return name.substr(0, name.size() - end.size());
  }
  return name;
}

/// The parts of a "/"-separated path, without empty parts and ".".
std::vector<std::string> cleanParts(std::string_view path) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= path.size()) {
    std::size_t end = path.find('/', start);
    if (end == std::string_view::npos) end = path.size();
    const std::string_view part = path.substr(start, end - start);
    if (!part.empty() && part != ".") parts.emplace_back(part);
    start = end + 1;
  }
  return parts;
}

std::string joinParts(const std::vector<std::string>& parts) {
  std::string out;
  for (const std::string& part : parts) {
    if (!out.empty()) out += '/';
    out += part;
  }
  return out;
}

std::string join(const std::string& folder, std::string_view name) {
  if (folder.empty()) return std::string(name);
  return folder.back() == '/' ? folder + std::string(name) : folder + "/" + std::string(name);
}

std::string textOf(const nlohmann::json& object, const char* key) {
  const auto it = object.find(key);
  return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool flagOf(const nlohmann::json& object, const char* key) {
  const auto it = object.find(key);
  return it != object.end() && it->is_boolean() && it->get<bool>();
}
std::uint64_t sizeOf(const nlohmann::json& object) {
  const auto it = object.find("size");
  if (it == object.end()) return 0;
  if (it->is_number_unsigned()) return it->get<std::uint64_t>();
  if (it->is_number_integer() && it->get<std::int64_t>() > 0) return static_cast<std::uint64_t>(it->get<std::int64_t>());
  return 0;
}

std::optional<std::string> resolveFrom(std::vector<std::string> out, std::string_view target, const LinkFs& fs,
                                       int& hops) {
  if (target.empty() || target.front() == '/') return std::nullopt;
  bool exists = true;  // everything in `out` so far is on disk
  for (const std::string& part : cleanParts(target)) {
    if (part.find('\\') != std::string::npos) return std::nullopt;
    if (part == "..") {
      if (!exists || out.empty()) return std::nullopt;
      out.pop_back();
      continue;
    }
    out.push_back(part);
    if (!exists) continue;
    const std::string here = joinParts(out);
    const std::optional<std::string> link = fs.readLink ? fs.readLink(here) : std::nullopt;
    if (link) {
      if (++hops > kMaxLinkHops) return std::nullopt;
      out.pop_back();
      const std::optional<std::string> next = resolveFrom(out, *link, fs, hops);
      if (!next) return std::nullopt;
      out = cleanParts(*next);
      exists = next->empty() || (fs.exists && fs.exists(*next));
    } else if (!(fs.exists && fs.exists(here))) {
      exists = false;
    }
  }
  return joinParts(out);
}

}  // namespace

const char* toolSourceId(ToolSource source) {
  switch (source) {
    case ToolSource::GeProton: return "ge-proton";
    case ToolSource::ProtonCachyOs: return "proton-cachyos";
    case ToolSource::WineKron4ek: return "wine-kron4ek";
  }
  return "ge-proton";
}

const char* toolSourceName(ToolSource source) {
  switch (source) {
    case ToolSource::GeProton: return "GE-Proton";
    case ToolSource::ProtonCachyOs: return "Proton-CachyOS";
    case ToolSource::WineKron4ek: return "Wine (Kron4ek)";
  }
  return "GE-Proton";
}

const char* toolSourceRepo(ToolSource source) {
  switch (source) {
    case ToolSource::GeProton: return "GloriousEggroll/proton-ge-custom";
    case ToolSource::ProtonCachyOs: return "CachyOS/proton-cachyos";
    case ToolSource::WineKron4ek: return "Kron4ek/Wine-Builds";
  }
  return "GloriousEggroll/proton-ge-custom";
}

std::optional<ToolSource> toolSourceFromId(std::string_view id) {
  for (ToolSource source : kToolSources) {
    if (id == toolSourceId(source)) return source;
  }
  return std::nullopt;
}

WineKind toolSourceKind(ToolSource source) {
  return source == ToolSource::WineKron4ek ? WineKind::Wine : WineKind::Proton;
}

std::string toolReleasesUrl(ToolSource source, int count) {
  return std::string("https://api.github.com/repos/") + toolSourceRepo(source) +
         "/releases?per_page=" + std::to_string(std::clamp(count, 1, 100));
}

bool isToolDownloadUrl(ToolSource source, std::string_view url) {
  const std::string prefix = lower(std::string("https://github.com/") + toolSourceRepo(source) + "/releases/download/");
  if (url.size() <= prefix.size() || lower(url.substr(0, prefix.size())) != prefix) return false;
  const std::string_view rest = url.substr(prefix.size());
  return rest.find("..") == std::string_view::npos && rest.find_first_of("?#\\ ") == std::string_view::npos;
}

bool isTarball(std::string_view name) {
  return std::any_of(std::begin(kTarballEnds), std::end(kTarballEnds),
                     [&](std::string_view end) { return endsWith(name, end); });
}

bool isArmBuild(std::string_view name) {
  const std::string text = lower(name);
  return text.find("aarch64") != std::string::npos || text.find("arm64") != std::string::npos;
}

const ToolAsset* pickToolAsset(ToolSource source, const std::vector<ToolAsset>& assets) {
  const auto first = [&](auto&& fits) -> const ToolAsset* {
    for (const ToolAsset& asset : assets) {
      if (isToolDownloadUrl(source, asset.url) && fits(asset.name)) return &asset;
    }
    return nullptr;
  };
  switch (source) {
    case ToolSource::GeProton:
      return first([](const std::string& name) { return isTarball(name) && !isArmBuild(name); });
    case ToolSource::ProtonCachyOs:
      // Also published: "-x86_64_v3" (newer processors only) and "-arm64" builds.
      return first([](const std::string& name) { return endsWith(name, "-x86_64.tar.xz"); });
    case ToolSource::WineKron4ek:
      // Staging (Wine with the extra game fixes) first, else plain Wine; never the "tkg" or "wow64" variants.
      if (const ToolAsset* staging = first([](const std::string& name) {
            return endsWith(name, "-staging-amd64.tar.xz") && name.find("tkg") == std::string::npos;
          })) {
        return staging;
      }
      return first([](const std::string& name) {
        return endsWith(name, "-amd64.tar.xz") && name.find("tkg") == std::string::npos;
      });
  }
  return nullptr;
}

std::string pickChecksumUrl(std::string_view assetName, const std::vector<ToolAsset>& assets) {
  const std::string stem(tarballStem(assetName));
  const std::string asset(assetName);
  for (const std::string& wanted : {stem + ".sha512sum", asset + ".sha512sum", stem + ".sha256sum", asset + ".sha256sum"}) {
    for (const ToolAsset& candidate : assets) {
      if (candidate.name == wanted) return candidate.url;
    }
  }
  return {};
}

bool isSafeToolFolder(std::string_view name) {
  if (name.empty() || name.size() > 120 || name.front() == '.') return false;
  return std::all_of(name.begin(), name.end(), [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == '+' || c == '-';
  });
}

std::string toolFolderName(std::string_view fileName) {
  std::string_view stem = tarballStem(fileName);
  for (std::string_view arch : {std::string_view("-x86_64"), std::string_view("-amd64")}) {
    if (endsWith(stem, arch)) {
      stem.remove_suffix(arch.size());
      break;
    }
  }
  return isSafeToolFolder(stem) ? std::string(stem) : std::string();
}

std::optional<std::vector<ToolRelease>> parseToolReleases(ToolSource source, std::string_view json) {
  const nlohmann::json doc = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
  if (doc.is_discarded() || !doc.is_array()) return std::nullopt;
  std::vector<ToolRelease> out;
  std::set<std::string> folders;
  for (const nlohmann::json& release : doc) {
    if (!release.is_object() || flagOf(release, "draft")) continue;
    std::vector<ToolAsset> assets;
    const auto list = release.find("assets");
    if (list != release.end() && list->is_array()) {
      for (const nlohmann::json& item : *list) {
        if (!item.is_object()) continue;
        assets.push_back(ToolAsset{textOf(item, "name"), textOf(item, "browser_download_url"), sizeOf(item)});
      }
    }
    const ToolAsset* asset = pickToolAsset(source, assets);
    if (!asset) continue;
    ToolRelease entry;
    entry.source = source;
    entry.tag = textOf(release, "tag_name");
    entry.folder = toolFolderName(asset->name);
    entry.fileName = asset->name;
    entry.download = asset->url;
    entry.size = asset->size;
    entry.checksum = pickChecksumUrl(asset->name, assets);
    // A checksum from anywhere else would prove nothing, so such a release is not offered at all.
    if (entry.folder.empty() || (!entry.checksum.empty() && !isToolDownloadUrl(source, entry.checksum))) continue;
    if (!folders.insert(entry.folder).second) continue;  // the same build listed twice
    const std::string published = textOf(release, "published_at");
    entry.date = published.substr(0, std::min<std::size_t>(published.find('T'), 10));
    const std::string page = textOf(release, "html_url");
    if (startsWith(page, "https://github.com/")) entry.notes = page;
    entry.prerelease = flagOf(release, "prerelease");
    out.push_back(std::move(entry));
  }
  return out;
}

std::optional<DigestKind> digestKindOf(std::string_view checksumName) {
  const std::string name = lower(checksumName);
  if (endsWith(name, ".sha512sum")) return DigestKind::Sha512;
  if (endsWith(name, ".sha256sum")) return DigestKind::Sha256;
  return std::nullopt;
}

std::size_t digestHexLength(DigestKind kind) { return kind == DigestKind::Sha512 ? 128 : 64; }

std::optional<std::string> parseChecksumFile(std::string_view text, std::string_view fileName, DigestKind kind) {
  std::vector<std::string> alone;
  std::size_t start = 0;
  while (start < text.size()) {
    std::size_t end = text.find('\n', start);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = trim(text.substr(start, end - start));
    start = end + 1;
    const std::size_t gap = line.find_first_of(" \t");
    const std::string_view digest = line.substr(0, gap);
    if (digest.size() != digestHexLength(kind) || !isHex(digest)) continue;
    std::string_view name = gap == std::string_view::npos ? std::string_view() : trim(line.substr(gap));
    if (name.empty()) {
      alone.push_back(lower(digest));
      continue;
    }
    if (name.front() == '*') name.remove_prefix(1);  // "binary mode"
    const std::size_t slash = name.rfind('/');
    if (slash != std::string_view::npos) name.remove_prefix(slash + 1);
    if (name == fileName) return lower(digest);
  }
  if (alone.size() == 1) return alone.front();
  return std::nullopt;
}

bool checksumMatches(std::string_view expected, std::string_view actual) {
  const std::string a = lower(trim(expected));
  return !a.empty() && a == lower(trim(actual));
}

std::string toolKindFolder(const WineHost& host, WineKind kind) {
  return join(host.toolsFolder, kind == WineKind::Proton ? "proton" : "wine");
}

bool isToolBuild(WineKind kind, const std::string& folder, const WineFs& fs) {
  if (!fs.isFile || folder.empty()) return false;
  if (kind == WineKind::Proton) return fs.isFile(join(folder, "proton"));
  return fs.isFile(join(folder, "bin/wine")) || fs.isFile(join(folder, "bin/wine64"));
}

EntryPath archiveEntryPath(std::string_view raw, std::size_t strip) {
  EntryPath out;
  if (!raw.empty() && raw.front() == '/') {
    out.safe = false;
    return out;
  }
  const std::vector<std::string> parts = cleanParts(raw);
  for (const std::string& part : parts) {
    if (part == ".." || part.find('\\') != std::string::npos) {
      out.safe = false;
      return out;
    }
  }
  if (parts.size() > strip) {
    out.rel = joinParts(std::vector<std::string>(parts.begin() + static_cast<std::ptrdiff_t>(strip), parts.end()));
  }
  return out;
}

std::optional<std::string> resolveLinkInside(std::string_view base, std::string_view target, const LinkFs& fs) {
  if (target.empty() || target.front() == '/') return std::nullopt;
  // The link's own folder is walked too: it may hold links already, or not be on disk yet (then ".." is refused).
  const std::string path = base.empty() ? std::string(target) : std::string(base) + "/" + std::string(target);
  int hops = 0;
  return resolveFrom({}, path, fs, hops);
}

}  // namespace rancha
