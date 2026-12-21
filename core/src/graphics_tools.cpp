// DXVK / VKD3D-Proton releases (see rancha/graphics_tools.h).
#include "rancha/graphics_tools.h"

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
bool isTarballName(std::string_view name) {
  for (std::string_view end : {std::string_view(".tar.gz"), std::string_view(".tar.xz"), std::string_view(".tar.zst"),
                                std::string_view(".tar.bz2")}) {
    if (endsWith(name, end)) return true;
  }
  return false;
}
bool isArmName(std::string_view name) {
  const std::string text = lower(name);
  return text.find("aarch64") != std::string::npos || text.find("arm64") != std::string::npos;
}
bool isSafeFolder(std::string_view name) {
  if (name.empty() || name.size() > 120 || name.front() == '.' || name == "." || name == "..") return false;
  if (name.find("..") != std::string_view::npos) return false;
  return std::all_of(name.begin(), name.end(), [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == '+' || c == '-';
  });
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
std::string join(const std::string& dir, std::string_view name) {
  if (dir.empty()) return std::string(name);
  return dir.back() == '/' ? dir + std::string(name) : dir + "/" + std::string(name);
}

}  // namespace

const char* graphicsLayerId(GraphicsLayer layer) { return layer == GraphicsLayer::Dxvk ? "dxvk" : "vkd3d"; }

const char* graphicsLayerName(GraphicsLayer layer) {
  return layer == GraphicsLayer::Dxvk ? "DXVK" : "VKD3D-Proton";
}

const char* graphicsLayerRepo(GraphicsLayer layer) {
  return layer == GraphicsLayer::Dxvk ? "doitsujin/dxvk" : "HansKristian-Work/vkd3d-proton";
}

std::optional<GraphicsLayer> graphicsLayerFromId(std::string_view id) {
  for (GraphicsLayer layer : kGraphicsLayers) {
    if (id == graphicsLayerId(layer)) return layer;
  }
  return std::nullopt;
}

std::string graphicsReleasesUrl(GraphicsLayer layer, int count) {
  return std::string("https://api.github.com/repos/") + graphicsLayerRepo(layer) +
         "/releases?per_page=" + std::to_string(std::clamp(count, 1, 100));
}

bool isGraphicsDownloadUrl(GraphicsLayer layer, std::string_view url) {
  const std::string prefix = lower(std::string("https://github.com/") + graphicsLayerRepo(layer) + "/releases/download/");
  if (url.size() <= prefix.size() || lower(url.substr(0, prefix.size())) != prefix) return false;
  const std::string_view rest = url.substr(prefix.size());
  return rest.find("..") == std::string_view::npos && rest.find_first_of("?#\\ ") == std::string_view::npos;
}

const GraphicsAsset* pickGraphicsAsset(GraphicsLayer layer, const std::vector<GraphicsAsset>& assets) {
  for (const GraphicsAsset& asset : assets) {
    if (!isGraphicsDownloadUrl(layer, asset.url) || !isTarballName(asset.name) || isArmName(asset.name)) continue;
    const std::string name = lower(asset.name);
    if (layer == GraphicsLayer::Dxvk) {
      if (startsWith(name, "dxvk-")) return &asset;
    } else if (startsWith(name, "vkd3d-proton-")) {
      return &asset;
    }
  }
  return nullptr;
}

std::optional<std::vector<GraphicsRelease>> parseGraphicsReleases(GraphicsLayer layer, std::string_view json) {
  const nlohmann::json doc = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
  if (doc.is_discarded() || !doc.is_array()) return std::nullopt;
  std::vector<GraphicsRelease> out;
  std::set<std::string> folders;
  for (const nlohmann::json& release : doc) {
    if (!release.is_object() || flagOf(release, "draft")) continue;
    std::vector<GraphicsAsset> assets;
    const auto list = release.find("assets");
    if (list != release.end() && list->is_array()) {
      for (const nlohmann::json& item : *list) {
        if (!item.is_object()) continue;
        assets.push_back(GraphicsAsset{textOf(item, "name"), textOf(item, "browser_download_url"), sizeOf(item)});
      }
    }
    const GraphicsAsset* asset = pickGraphicsAsset(layer, assets);
    if (!asset) continue;
    GraphicsRelease entry;
    entry.layer = layer;
    entry.tag = textOf(release, "tag_name");
    entry.folder = isSafeFolder(entry.tag) ? entry.tag : std::string();
    entry.fileName = asset->name;
    entry.download = asset->url;
    entry.size = asset->size;
    if (entry.folder.empty() || !isGraphicsDownloadUrl(layer, entry.download)) continue;
    if (!folders.insert(entry.folder).second) continue;  // the same release listed twice
    const std::string published = textOf(release, "published_at");
    entry.date = published.substr(0, std::min<std::size_t>(published.find('T'), 10));
    const std::string page = textOf(release, "html_url");
    if (startsWith(page, "https://github.com/")) entry.notes = page;
    entry.prerelease = flagOf(release, "prerelease");
    out.push_back(std::move(entry));
  }
  return out;
}

std::string graphicsLayerFolder(const WineHost& host, GraphicsLayer layer) {
  return join(host.toolsFolder, graphicsLayerId(layer));
}

bool isInstalledGraphicsLayer(GraphicsLayer layer, const std::string& folder, const WineFs& fs) {
  if (!fs.isFile) return false;
  const char* primary = layer == GraphicsLayer::Dxvk ? "d3d11.dll" : "d3d12.dll";
  return fs.isFile(join(join(folder, "x64"), primary)) || fs.isFile(join(join(folder, "x86"), primary)) ||
         (layer == GraphicsLayer::Dxvk && fs.isFile(join(join(folder, "x64"), "d3d9.dll")));
}

}  // namespace rancha
