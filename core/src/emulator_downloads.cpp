#include "rancha/emulator_downloads.h"

#include <algorithm>
#include <cctype>
#include <set>

#include <nlohmann/json.hpp>

#include "rancha/wine_downloads.h"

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
  return it != object.end() && it->is_number_unsigned() ? it->get<std::uint64_t>() : 0;
}
const char* assetPattern(const EmulatorDownload& emu, EmuHost host) {
  return host == EmuHost::Linux ? emu.linuxAsset : emu.windowsAsset;
}

}  // namespace

EmuHost currentEmuHost() {
#ifdef _WIN32
  return EmuHost::Windows;
#else
  return EmuHost::Linux;
#endif
}

const std::vector<EmulatorDownload>& emulatorDownloads() {
  // Only projects that put ready builds on their own GitHub releases. The file shapes follow what each project
  // publishes; a release whose files do not fit is simply not offered.
  static const std::vector<EmulatorDownload> list = {
      {"duckstation", "DuckStation", "duckstation", "CC-BY-NC-ND-4.0", "stenzek/duckstation",
       "DuckStation-x64.AppImage", "", "stenzek/duckstation", "duckstation-windows-x64-release.zip",
       "duckstation-qt-x64-ReleaseLTCG.exe"},
      {"pcsx2", "PCSX2", "pcsx2", "GPL-3.0-or-later", "PCSX2/pcsx2", "pcsx2-v*-linux-appimage-x64-Qt.AppImage", "",
       "PCSX2/pcsx2", "pcsx2-v*-windows-x64-Qt.7z", "pcsx2-qt.exe"},
      {"ppsspp", "PPSSPP", "ppsspp", "GPL-2.0-or-later", "hrydgard/ppsspp", "PPSSPP-v*-anylinux-x86_64.AppImage", "",
       "hrydgard/ppsspp", "PPSSPP-v*-Windows-x64.zip", "PPSSPPWindows64.exe"},
      {"rpcs3", "RPCS3", "rpcs3", "GPL-2.0-only", "RPCS3/rpcs3-binaries-linux", "rpcs3-v*_linux64.AppImage", "",
       "RPCS3/rpcs3-binaries-win", "rpcs3-v*_win64_msvc.7z", "rpcs3.exe"},
      {"cemu", "Cemu", "cemu", "MPL-2.0", "cemu-project/Cemu", "Cemu-*-x86_64.AppImage", "", "cemu-project/Cemu",
       "cemu-*-windows-x64.zip", "Cemu.exe"},
      {"melonds", "melonDS", "melonds", "GPL-3.0-or-later", "melonDS-emu/melonDS", "melonDS-*-appimage-x86_64.zip",
       "melonDS*.AppImage", "melonDS-emu/melonDS", "melonDS-*-windows-x86_64.zip", "melonDS.exe"},
      {"mgba", "mGBA", "mgba", "MPL-2.0", "mgba-emu/mgba", "mGBA-*-appimage-x64.appimage", "", "mgba-emu/mgba",
       "mGBA-*-win64.7z", "mGBA.exe"},
      {"azahar", "Azahar (3DS)", "custom", "GPL-2.0-or-later", "azahar-emu/azahar", "azahar.AppImage", "",
       "azahar-emu/azahar", "azahar-windows-msvc-*.zip", "azahar.exe"},
      {"xemu", "xemu (Xbox)", "custom", "GPL-2.0-only", "xemu-project/xemu", "xemu-*-x86_64.AppImage", "",
       "xemu-project/xemu", "xemu-*-windows-x86_64.zip", "xemu.exe"},
      {"flycast", "Flycast (Dreamcast)", "custom", "GPL-2.0-only", "flyinghead/flycast", "flycast-x86_64*.AppImage",
       "", "flyinghead/flycast", "flycast-win64-*.zip", "flycast.exe"},
      {"vita3k", "Vita3K (PS Vita)", "custom", "GPL-2.0-or-later", "Vita3K/Vita3K", "Vita3K-x86_64.AppImage", "",
       "Vita3K/Vita3K", "windows-latest.zip", "Vita3K.exe"},
  };
  return list;
}

const EmulatorDownload* findEmulatorDownload(std::string_view id) {
  for (const auto& emu : emulatorDownloads())
    if (id == emu.id) return &emu;
  return nullptr;
}

std::string emulatorRepo(const EmulatorDownload& emu, EmuHost host) {
  return host == EmuHost::Linux ? emu.linuxRepo : emu.windowsRepo;
}

bool emulatorOffered(const EmulatorDownload& emu, EmuHost host) {
  return !emulatorRepo(emu, host).empty() && *assetPattern(emu, host) != '\0';
}

bool globMatch(std::string_view pattern, std::string_view name) {
  std::size_t p = 0, n = 0, star = std::string_view::npos, resume = 0;
  while (n < name.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      resume = n;
    } else if (p < pattern.size() && pattern[p] == name[n]) {
      ++p;
      ++n;
    } else if (star != std::string_view::npos && name[resume] != '/') {
      p = star + 1;
      n = ++resume;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

std::string emulatorReleasesUrl(const EmulatorDownload& emu, EmuHost host, int count) {
  if (!emulatorOffered(emu, host)) return {};
  count = std::clamp(count, 1, 100);
  return "https://api.github.com/repos/" + emulatorRepo(emu, host) + "/releases?per_page=" + std::to_string(count);
}

std::string emulatorLatestReleaseUrl(const EmulatorDownload& emu, EmuHost host) {
  if (!emulatorOffered(emu, host)) return {};
  return "https://api.github.com/repos/" + emulatorRepo(emu, host) + "/releases/latest";
}

bool isEmulatorDownloadUrl(const EmulatorDownload& emu, EmuHost host, std::string_view url) {
  if (!emulatorOffered(emu, host)) return false;
  const std::string start = "https://github.com/" + emulatorRepo(emu, host) + "/releases/download/";
  if (!startsWith(url, start)) return false;
  const std::string_view rest = url.substr(start.size());
  if (rest.empty() || rest.find("..") != std::string_view::npos) return false;
  if (rest.find_first_of("\\?#%") != std::string_view::npos) return false;
  const std::size_t slash = rest.find('/');
  return slash != std::string_view::npos && slash > 0 && slash + 1 < rest.size();
}

std::optional<EmulatorPackage> emulatorPackageOf(std::string_view fileName) {
  const std::string name = lower(fileName);
  if (endsWith(name, ".appimage")) return EmulatorPackage::AppImage;
  if (endsWith(name, ".zip")) return EmulatorPackage::Zip;
  if (endsWith(name, ".7z")) return EmulatorPackage::SevenZip;
  return std::nullopt;
}

std::string emulatorFolderName(const EmulatorDownload& emu, std::string_view tag) {
  if (tag.empty()) return {};
  std::string folder = std::string(emu.id) + "-" + std::string(tag);
  return isSafeToolFolder(folder) ? folder : std::string();
}

std::optional<std::vector<EmulatorRelease>> parseEmulatorReleases(const EmulatorDownload& emu, EmuHost host,
                                                                  std::string_view json) {
  const nlohmann::json doc = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
  if (doc.is_discarded() || !doc.is_array()) return std::nullopt;
  std::vector<EmulatorRelease> out;
  if (!emulatorOffered(emu, host)) return out;
  const std::string_view pattern = assetPattern(emu, host);
  std::set<std::string> folders;
  for (const nlohmann::json& release : doc) {
    if (!release.is_object() || flagOf(release, "draft")) continue;
    std::vector<ToolAsset> assets;
    std::vector<std::string> built;  // each file's "updated_at", in the same order
    const auto list = release.find("assets");
    if (list != release.end() && list->is_array()) {
      for (const nlohmann::json& item : *list) {
        if (!item.is_object()) continue;
        assets.push_back(ToolAsset{textOf(item, "name"), textOf(item, "browser_download_url"), sizeOf(item)});
        built.push_back(textOf(item, "updated_at"));
      }
    }
    const auto asset = std::find_if(assets.begin(), assets.end(), [&](const ToolAsset& a) {
      return globMatch(pattern, a.name) && emulatorPackageOf(a.name) && isEmulatorDownloadUrl(emu, host, a.url);
    });
    if (asset == assets.end()) continue;
    EmulatorRelease entry;
    entry.tag = textOf(release, "tag_name");
    entry.folder = emulatorFolderName(emu, entry.tag);
    entry.fileName = asset->name;
    entry.download = asset->url;
    entry.size = asset->size;
    entry.checksum = pickChecksumUrl(asset->name, assets);
    // A checksum from anywhere else would prove nothing, so such a release is not offered at all.
    if (entry.folder.empty() || (!entry.checksum.empty() && !isEmulatorDownloadUrl(emu, host, entry.checksum)))
      continue;
    const auto dayOf = [](const std::string& stamp) { return stamp.substr(0, std::min<std::size_t>(stamp.find('T'), 10)); };
    const std::string published = dayOf(textOf(release, "published_at"));
    const std::string fileBuilt = dayOf(built[static_cast<std::size_t>(asset - assets.begin())]);
    // Rolling releases keep one tag ("latest") and only their build day tells them apart.
    if (std::any_of(entry.tag.begin(), entry.tag.end(), [](char c) { return c >= '0' && c <= '9'; })) {
      const std::size_t start = entry.tag.find_first_not_of("vV");
      entry.version = start == std::string::npos ? std::string() : entry.tag.substr(start);
    } else {
      entry.version = !fileBuilt.empty() ? fileBuilt : published;
    }
    if (entry.version.empty() || !isSafeToolFolder(entry.version)) continue;
    if (!folders.insert(entry.version).second) continue;
    entry.date = !fileBuilt.empty() ? fileBuilt : published;
    const std::string page = textOf(release, "html_url");
    if (startsWith(page, "https://github.com/")) entry.notes = page;
    entry.prerelease = flagOf(release, "prerelease");
    out.push_back(std::move(entry));
  }
  return out;
}

std::optional<EmulatorRelease> latestStableEmulatorRelease(const std::vector<EmulatorRelease>& releases) {
  for (const EmulatorRelease& release : releases) {
    if (!release.prerelease) return release;
  }
  return std::nullopt;
}

int compareEmulatorVersions(std::string_view a, std::string_view b) {
  const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
  std::size_t i = 0, j = 0;
  while (i < a.size() || j < b.size()) {
    // Skip what separates the parts (".", "-", "_" and the like).
    while (i < a.size() && !isDigit(a[i]) && !std::isalpha(static_cast<unsigned char>(a[i]))) ++i;
    while (j < b.size() && !isDigit(b[j]) && !std::isalpha(static_cast<unsigned char>(b[j]))) ++j;
    if (i >= a.size() || j >= b.size()) break;
    const std::size_t si = i, sj = j;
    if (isDigit(a[i]) && isDigit(b[j])) {
      while (i < a.size() && isDigit(a[i])) ++i;
      while (j < b.size() && isDigit(b[j])) ++j;
      std::string_view x = a.substr(si, i - si), y = b.substr(sj, j - sj);
      while (x.size() > 1 && x.front() == '0') x.remove_prefix(1);
      while (y.size() > 1 && y.front() == '0') y.remove_prefix(1);
      if (x.size() != y.size()) return x.size() < y.size() ? -1 : 1;
      if (x != y) return x < y ? -1 : 1;
    } else if (isDigit(a[i]) != isDigit(b[j])) {
      return isDigit(a[i]) ? 1 : -1;  // a number beats a word ("2.0" > "2.0-rc" is handled below)
    } else {
      while (i < a.size() && std::isalpha(static_cast<unsigned char>(a[i]))) ++i;
      while (j < b.size() && std::isalpha(static_cast<unsigned char>(b[j]))) ++j;
      const std::string_view x = a.substr(si, i - si), y = b.substr(sj, j - sj);
      if (x != y) return x < y ? -1 : 1;
    }
  }
  const bool moreA = i < a.size(), moreB = j < b.size();
  if (moreA == moreB) return 0;
  // "2.0" against "2.0.1": the longer one is newer; against "2.0-rc1": the one without the word is newer.
  const std::string_view rest = moreA ? a.substr(i) : b.substr(j);
  const bool word = !rest.empty() && std::isalpha(static_cast<unsigned char>(rest.front()));
  return (moreA != word) ? 1 : -1;
}

std::string pickEmulatorProgram(const EmulatorDownload& emu, EmuHost host, const std::vector<std::string>& files) {
  std::string_view pattern = host == EmuHost::Linux ? emu.linuxProgram : emu.windowsProgram;
  if (host == EmuHost::Linux && pattern.empty()) pattern = emu.linuxAsset;  // the AppImage itself
  if (pattern.empty()) return {};
  std::string best;
  int bestDepth = kMaxProgramDepth + 1;
  for (const std::string& file : files) {
    if (file.empty() || file.front() == '/' || file.find("..") != std::string::npos ||
        file.find('\\') != std::string::npos)
      continue;
    const int depth = static_cast<int>(std::count(file.begin(), file.end(), '/'));
    if (depth > kMaxProgramDepth) continue;
    const std::string_view name = std::string_view(file).substr(file.rfind('/') == std::string::npos ? 0 : file.rfind('/') + 1);
    if (!globMatch(pattern, name)) continue;
    if (depth < bestDepth || (depth == bestDepth && file < best)) {
      best = file;
      bestDepth = depth;
    }
  }
  return best;
}

}  // namespace rancha
