// Tests for the DXVK / VKD3D-Proton manager's core (core/src/graphics_tools.cpp).
#include <algorithm>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/graphics_tools.h"

using rancha::GraphicsAsset;
using rancha::GraphicsLayer;
using rancha::GraphicsRelease;
using rancha::WineFs;
using rancha::WineHost;

void testGraphicsTools() {
  using namespace rancha;
  CHECK(std::string(graphicsLayerId(GraphicsLayer::Dxvk)) == "dxvk");
  CHECK(std::string(graphicsLayerId(GraphicsLayer::Vkd3dProton)) == "vkd3d");
  CHECK(graphicsLayerFromId("dxvk") == GraphicsLayer::Dxvk);
  CHECK(graphicsLayerFromId("vkd3d") == GraphicsLayer::Vkd3dProton);
  CHECK(!graphicsLayerFromId("other"));
  CHECK(graphicsLayerRepo(GraphicsLayer::Dxvk) == std::string("doitsujin/dxvk"));
  CHECK(graphicsLayerRepo(GraphicsLayer::Vkd3dProton) == std::string("HansKristian-Work/vkd3d-proton"));
  CHECK(graphicsReleasesUrl(GraphicsLayer::Dxvk, 5) == "https://api.github.com/repos/doitsujin/dxvk/releases?per_page=5");
  CHECK(graphicsReleasesUrl(GraphicsLayer::Vkd3dProton, 999).find("per_page=100") != std::string::npos);

  CHECK(isGraphicsDownloadUrl(GraphicsLayer::Dxvk, "https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz"));
  CHECK(isGraphicsDownloadUrl(GraphicsLayer::Vkd3dProton,
                              "https://github.com/HansKristian-Work/vkd3d-proton/releases/download/v3.2/vkd3d-proton-3.2.tar.zst"));
  CHECK(!isGraphicsDownloadUrl(GraphicsLayer::Dxvk, "https://github.com/evil/dxvk/releases/download/v1/x.tar.gz"));
  CHECK(!isGraphicsDownloadUrl(GraphicsLayer::Dxvk, "https://example.com/doitsujin/dxvk/releases/download/v1/x.tar.gz"));
  CHECK(!isGraphicsDownloadUrl(GraphicsLayer::Dxvk, "https://github.com/doitsujin/dxvk/releases/download/../x.tar.gz"));
  CHECK(!isGraphicsDownloadUrl(GraphicsLayer::Vkd3dProton, "https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz"));

  const std::vector<GraphicsAsset> assets = {
      {"dxvk-3.2.1-arm64.tar.gz", "https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1-arm64.tar.gz", 1},
      {"dxvk-3.2.1.tar.gz", "https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz", 2},
      {"dxvk-3.2.1.tar.zst", "https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.zst", 3},
  };
  const GraphicsAsset* picked = pickGraphicsAsset(GraphicsLayer::Dxvk, assets);
  CHECK(picked != nullptr && picked->name == "dxvk-3.2.1.tar.gz" && picked->size == 2);
  CHECK(pickGraphicsAsset(GraphicsLayer::Dxvk, {{"dxvk-3.2.1-arm64.tar.gz", assets[0].url, 1}}) == nullptr);
  CHECK(pickGraphicsAsset(GraphicsLayer::Vkd3dProton, assets) == nullptr);

  const std::string releases = R"([
    {"tag_name":"v3.2.1","draft":false,"prerelease":false,"published_at":"2026-12-01T10:00:00Z",
     "html_url":"https://github.com/doitsujin/dxvk/releases/tag/v3.2.1",
     "assets":[{"name":"dxvk-3.2.1.tar.gz","browser_download_url":"https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz","size":12345}]},
    {"tag_name":"v3.2.1","draft":false,"prerelease":false,"published_at":"2026-12-01T10:00:00Z",
     "assets":[{"name":"dxvk-3.2.1.tar.gz","browser_download_url":"https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz","size":12345}]},
    {"tag_name":"v9.9-draft","draft":true,"prerelease":false,
     "assets":[{"name":"dxvk-9.9.tar.gz","browser_download_url":"https://github.com/doitsujin/dxvk/releases/download/v9.9/dxvk-9.9.tar.gz","size":1}]},
    {"tag_name":"../bad","draft":false,"prerelease":false,
     "assets":[{"name":"dxvk-1.tar.gz","browser_download_url":"https://github.com/doitsujin/dxvk/releases/download/v1/dxvk-1.tar.gz","size":1}]},
    {"tag_name":"v3.2","draft":false,"prerelease":true,"published_at":"2026-11-01",
     "html_url":"https://github.com/doitsujin/dxvk/releases/tag/v3.2",
     "assets":[{"name":"dxvk-3.2.tar.gz","browser_download_url":"https://github.com/doitsujin/dxvk/releases/download/v3.2/dxvk-3.2.tar.gz","size":100}]},
    {"tag_name":"broken","draft":false,"prerelease":false,
     "assets":[{"name":"dxvk-1.zip","browser_download_url":"https://github.com/doitsujin/dxvk/releases/download/v1/dxvk-1.zip","size":1}]}
  ])";
  const auto parsed = parseGraphicsReleases(GraphicsLayer::Dxvk, releases);
  CHECK(parsed.has_value());
  CHECK(parsed && parsed->size() == 2);
  if (parsed && parsed->size() == 2) {
    const GraphicsRelease& first = (*parsed)[0];
    CHECK(first.tag == "v3.2.1" && first.folder == "v3.2.1");
    CHECK(first.fileName == "dxvk-3.2.1.tar.gz" && first.size == 12345);
    CHECK(first.date == "2026-12-01");
    CHECK(first.notes == "https://github.com/doitsujin/dxvk/releases/tag/v3.2.1");
    CHECK(!first.prerelease);
    CHECK((*parsed)[1].tag == "v3.2" && (*parsed)[1].prerelease);
  }
  CHECK(!parseGraphicsReleases(GraphicsLayer::Dxvk, "not json").has_value());
  CHECK(!parseGraphicsReleases(GraphicsLayer::Dxvk, "{}").has_value());

  WineHost host;
  host.toolsFolder = "/d/rancha/tools";
  CHECK(graphicsLayerFolder(host, GraphicsLayer::Dxvk) == "/d/rancha/tools/dxvk");
  CHECK(graphicsLayerFolder(host, GraphicsLayer::Vkd3dProton) == "/d/rancha/tools/vkd3d");

  std::vector<std::string> files;
  WineFs fs;
  fs.isFile = [&](const std::string& path) {
    return std::find(files.begin(), files.end(), path) != files.end();
  };
  CHECK(!isInstalledGraphicsLayer(GraphicsLayer::Dxvk, "/t/v", fs));
  files = {"/t/v/x64/d3d11.dll"};
  CHECK(isInstalledGraphicsLayer(GraphicsLayer::Dxvk, "/t/v", fs));
  CHECK(!isInstalledGraphicsLayer(GraphicsLayer::Vkd3dProton, "/t/v", fs));
  files = {"/t/v/x64/d3d12.dll"};
  CHECK(isInstalledGraphicsLayer(GraphicsLayer::Vkd3dProton, "/t/v", fs));
  CHECK(!isInstalledGraphicsLayer(GraphicsLayer::Dxvk, "/t/v", fs));
  files = {"/t/v/x64/d3d9.dll"};
  CHECK(isInstalledGraphicsLayer(GraphicsLayer::Dxvk, "/t/v", fs));
}
