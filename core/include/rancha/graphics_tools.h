#pragma once
// LINUX GAMING (R10x): DXVK and VKD3D-Proton releases from GitHub, installed into Rancha's own tools folder
// (<tools folder>/dxvk/<tag> and <tools folder>/vkd3d/<tag>) and copied into a Wine prefix at launch.
// Pure logic: network and disk are passed in, so everything here is tested.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/wine.h"

namespace rancha {

enum class GraphicsLayer { Dxvk, Vkd3dProton };
inline constexpr GraphicsLayer kGraphicsLayers[] = {GraphicsLayer::Dxvk, GraphicsLayer::Vkd3dProton};

const char* graphicsLayerId(GraphicsLayer layer);    // "dxvk" | "vkd3d"
const char* graphicsLayerName(GraphicsLayer layer);  // "DXVK" | "VKD3D-Proton"
const char* graphicsLayerRepo(GraphicsLayer layer);  // "doitsujin/dxvk" | "HansKristian-Work/vkd3d-proton"
std::optional<GraphicsLayer> graphicsLayerFromId(std::string_view id);

inline constexpr int kMaxGraphicsReleases = 30;
/// GitHub's list of newest releases of that layer.
std::string graphicsReleasesUrl(GraphicsLayer layer, int count = kMaxGraphicsReleases);
/// A file of that layer's own GitHub releases. Nothing else is ever downloaded.
bool isGraphicsDownloadUrl(GraphicsLayer layer, std::string_view url);

struct GraphicsAsset {
  std::string name;
  std::string url;
  std::uint64_t size = 0;
};

/// The x86-64 archive of a release (never an ARM build), or nullptr.
const GraphicsAsset* pickGraphicsAsset(GraphicsLayer layer, const std::vector<GraphicsAsset>& assets);

struct GraphicsRelease {
  GraphicsLayer layer = GraphicsLayer::Dxvk;
  std::string tag;       // "v3.2.1"
  std::string folder;    // the installed folder's name: the tag, checked safe
  std::string fileName;  // the archive
  std::string download;
  std::uint64_t size = 0;
  std::string date;   // "2026-12-01", "" = unknown
  std::string notes;  // its page on GitHub, "" = unknown
  bool prerelease = false;
  bool operator==(const GraphicsRelease&) const = default;
};

/// GitHub's answer turned into releases, newest first. Drafts, releases without a fitting file and anything pointing
/// somewhere else are left out. nullopt when the text is not a list.
std::optional<std::vector<GraphicsRelease>> parseGraphicsReleases(GraphicsLayer layer, std::string_view json);

/// <tools folder>/dxvk or <tools folder>/vkd3d.
std::string graphicsLayerFolder(const WineHost& host, GraphicsLayer layer);
/// The installed folder holds the layer's DLLs: x64/ (and x86/) with d3d11.dll (DXVK) or d3d12.dll (VKD3D-Proton).
bool isInstalledGraphicsLayer(GraphicsLayer layer, const std::string& folder, const WineFs& fs);

}  // namespace rancha
