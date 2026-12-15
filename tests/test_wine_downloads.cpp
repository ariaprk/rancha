// Tests for the Wine / Proton downloads (core/src/wine_downloads.cpp): which GitHub releases are offered, which file
// and checksum of a release are picked, checksum files, and the path rules that keep an archive inside its folder.
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/wine_downloads.h"

using rancha::DigestKind;
using rancha::EntryPath;
using rancha::LinkFs;
using rancha::ToolAsset;
using rancha::ToolRelease;
using rancha::ToolSource;
using rancha::WineFs;
using rancha::WineHost;
using rancha::WineKind;

namespace {

std::string ghUrl(const std::string& repo, const std::string& tag, const std::string& name) {
  return "https://github.com/" + repo + "/releases/download/" + tag + "/" + name;
}
const std::string kGe = "GloriousEggroll/proton-ge-custom";
const std::string kCachy = "CachyOS/proton-cachyos";
const std::string kKron = "Kron4ek/Wine-Builds";

void testSources() {
  for (ToolSource source : rancha::kToolSources) {
    CHECK(rancha::toolSourceFromId(rancha::toolSourceId(source)) == source);
  }
  CHECK(!rancha::toolSourceFromId("steam").has_value());
  CHECK(!rancha::toolSourceFromId("").has_value());
  CHECK(rancha::toolSourceKind(ToolSource::GeProton) == WineKind::Proton);
  CHECK(rancha::toolSourceKind(ToolSource::ProtonCachyOs) == WineKind::Proton);
  CHECK(rancha::toolSourceKind(ToolSource::WineKron4ek) == WineKind::Wine);

  CHECK(rancha::toolReleasesUrl(ToolSource::GeProton) ==
        "https://api.github.com/repos/GloriousEggroll/proton-ge-custom/releases?per_page=30");
  CHECK(rancha::toolReleasesUrl(ToolSource::WineKron4ek, 0) ==
        "https://api.github.com/repos/Kron4ek/Wine-Builds/releases?per_page=1");
  CHECK(rancha::toolReleasesUrl(ToolSource::ProtonCachyOs, 500) ==
        "https://api.github.com/repos/CachyOS/proton-cachyos/releases?per_page=100");
}

void testDownloadUrls() {
  const std::string good = ghUrl(kGe, "GE-Proton10-25", "GE-Proton10-25.tar.gz");
  CHECK(rancha::isToolDownloadUrl(ToolSource::GeProton, good));
  // Another source's repo, another site, plain http, or tricks in the rest of the path.
  CHECK(!rancha::isToolDownloadUrl(ToolSource::ProtonCachyOs, good));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, "https://evil.example/GE-Proton10-25.tar.gz"));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton,
                                   "http://github.com/GloriousEggroll/proton-ge-custom/releases/download/a/b.tar.gz"));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, ghUrl(kGe, "..", "x.tar.gz")));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, good + "?x=1"));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, good + "#top"));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, ghUrl(kGe, "a b", "x.tar.gz")));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, "https://github.com/" + kGe + "/releases/download/"));
  CHECK(!rancha::isToolDownloadUrl(ToolSource::GeProton, ""));
  // GitHub's names are not case-sensitive.
  CHECK(rancha::isToolDownloadUrl(ToolSource::GeProton,
                                  "https://github.com/gloriouseggroll/Proton-GE-Custom/releases/download/t/x.tar.gz"));
}

void testNames() {
  CHECK(rancha::isTarball("a.tar.gz"));
  CHECK(rancha::isTarball("a.tar.xz"));
  CHECK(rancha::isTarball("a.tar.zst"));
  CHECK(rancha::isTarball("a.tar.bz2"));
  CHECK(!rancha::isTarball("a.zip"));
  CHECK(!rancha::isTarball("a.sha512sum"));
  CHECK(!rancha::isTarball("a.tar"));
  CHECK(rancha::isArmBuild("GE-Proton10-25-aarch64.tar.gz"));
  CHECK(rancha::isArmBuild("proton-cachyos-11.0-ARM64.tar.xz"));
  CHECK(!rancha::isArmBuild("GE-Proton10-25.tar.gz"));

  CHECK(rancha::isSafeToolFolder("GE-Proton10-25"));
  CHECK(rancha::isSafeToolFolder("wine-10.0+fix_1"));
  CHECK(!rancha::isSafeToolFolder(""));
  CHECK(!rancha::isSafeToolFolder(".hidden"));
  CHECK(!rancha::isSafeToolFolder(".."));
  CHECK(!rancha::isSafeToolFolder("a/b"));
  CHECK(!rancha::isSafeToolFolder("a\\b"));
  CHECK(!rancha::isSafeToolFolder("a b"));
  CHECK(!rancha::isSafeToolFolder(std::string(121, 'a')));
  CHECK(rancha::isSafeToolFolder(std::string(120, 'a')));

  CHECK(rancha::toolFolderName("GE-Proton10-25.tar.gz") == "GE-Proton10-25");
  CHECK(rancha::toolFolderName("proton-cachyos-11.0-20261015-slr-x86_64.tar.xz") == "proton-cachyos-11.0-20261015-slr");
  CHECK(rancha::toolFolderName("wine-10.20-staging-amd64.tar.xz") == "wine-10.20-staging");
  CHECK(rancha::toolFolderName("../evil.tar.gz").empty());
  CHECK(rancha::toolFolderName(".hidden.tar.gz").empty());
  CHECK(rancha::toolFolderName(".tar.gz").empty());
}

void testPickAsset() {
  {
    const std::vector<ToolAsset> assets = {
        {"GE-Proton10-25.sha512sum", ghUrl(kGe, "t", "GE-Proton10-25.sha512sum"), 1},
        {"GE-Proton10-25-aarch64.tar.gz", ghUrl(kGe, "t", "GE-Proton10-25-aarch64.tar.gz"), 2},
        {"GE-Proton10-25.tar.gz", ghUrl(kGe, "t", "GE-Proton10-25.tar.gz"), 3},
    };
    const ToolAsset* asset = rancha::pickToolAsset(ToolSource::GeProton, assets);
    CHECK(asset != nullptr && asset->name == "GE-Proton10-25.tar.gz");
    CHECK(rancha::pickChecksumUrl("GE-Proton10-25.tar.gz", assets) == ghUrl(kGe, "t", "GE-Proton10-25.sha512sum"));
    // The right name somewhere else is never picked.
    const std::vector<ToolAsset> elsewhere = {{"GE-Proton10-25.tar.gz", "https://evil.example/GE-Proton10-25.tar.gz", 3}};
    CHECK(rancha::pickToolAsset(ToolSource::GeProton, elsewhere) == nullptr);
  }
  {
    const std::vector<ToolAsset> assets = {
        {"proton-cachyos-11.0-slr-x86_64_v3.tar.xz", ghUrl(kCachy, "t", "proton-cachyos-11.0-slr-x86_64_v3.tar.xz"), 1},
        {"proton-cachyos-11.0-slr-arm64.tar.xz", ghUrl(kCachy, "t", "proton-cachyos-11.0-slr-arm64.tar.xz"), 2},
        {"proton-cachyos-11.0-slr-x86_64.tar.xz", ghUrl(kCachy, "t", "proton-cachyos-11.0-slr-x86_64.tar.xz"), 3},
        {"proton-cachyos-11.0-slr-x86_64.sha512sum", ghUrl(kCachy, "t", "proton-cachyos-11.0-slr-x86_64.sha512sum"), 4},
    };
    const ToolAsset* asset = rancha::pickToolAsset(ToolSource::ProtonCachyOs, assets);
    CHECK(asset != nullptr && asset->name == "proton-cachyos-11.0-slr-x86_64.tar.xz");
    CHECK(rancha::pickChecksumUrl(asset->name, assets) ==
          ghUrl(kCachy, "t", "proton-cachyos-11.0-slr-x86_64.sha512sum"));
    // A GE file listed under CachyOS's repo is not CachyOS's file name.
    CHECK(rancha::pickToolAsset(ToolSource::ProtonCachyOs, {{"x.tar.gz", ghUrl(kCachy, "t", "x.tar.gz"), 1}}) == nullptr);
  }
  {
    std::vector<ToolAsset> assets = {
        {"wine-10.20-amd64.tar.xz", ghUrl(kKron, "10.20", "wine-10.20-amd64.tar.xz"), 1},
        {"wine-10.20-staging-tkg-amd64.tar.xz", ghUrl(kKron, "10.20", "wine-10.20-staging-tkg-amd64.tar.xz"), 2},
        {"wine-10.20-amd64-wow64.tar.xz", ghUrl(kKron, "10.20", "wine-10.20-amd64-wow64.tar.xz"), 3},
        {"wine-10.20-staging-amd64.tar.xz", ghUrl(kKron, "10.20", "wine-10.20-staging-amd64.tar.xz"), 4},
    };
    const ToolAsset* asset = rancha::pickToolAsset(ToolSource::WineKron4ek, assets);
    CHECK(asset != nullptr && asset->name == "wine-10.20-staging-amd64.tar.xz");
    assets.pop_back();  // no staging build: plain Wine, never tkg or wow64
    asset = rancha::pickToolAsset(ToolSource::WineKron4ek, assets);
    CHECK(asset != nullptr && asset->name == "wine-10.20-amd64.tar.xz");
    const std::vector<ToolAsset> tkgOnly = {
        {"wine-10.20-staging-tkg-amd64.tar.xz", ghUrl(kKron, "10.20", "wine-10.20-staging-tkg-amd64.tar.xz"), 2}};
    CHECK(rancha::pickToolAsset(ToolSource::WineKron4ek, tkgOnly) == nullptr);
    CHECK(rancha::pickChecksumUrl("wine-10.20-amd64.tar.xz", assets).empty());
  }
  {
    // SHA-512 before SHA-256, and "<archive>.sha256sum" counts too.
    const std::vector<ToolAsset> assets = {
        {"a.tar.gz.sha256sum", "u256", 1},
        {"a.sha512sum", "u512", 1},
    };
    CHECK(rancha::pickChecksumUrl("a.tar.gz", assets) == "u512");
    CHECK(rancha::pickChecksumUrl("a.tar.gz", {{"a.tar.gz.sha256sum", "u256", 1}}) == "u256");
    CHECK(rancha::pickChecksumUrl("a.tar.gz", {{"b.sha512sum", "ub", 1}}).empty());
  }
}

void testParseReleases() {
  const std::string tarball = ghUrl(kGe, "GE-Proton10-25", "GE-Proton10-25.tar.gz");
  const std::string sum = ghUrl(kGe, "GE-Proton10-25", "GE-Proton10-25.sha512sum");
  const std::string older = ghUrl(kGe, "GE-Proton10-23", "GE-Proton10-23.tar.gz");
  const std::string json = std::string("[") +
      // 1: a normal release with a checksum
      R"({"tag_name":"GE-Proton10-25","draft":false,"prerelease":false,"published_at":"2026-11-30T12:00:00Z",)"
      R"("html_url":"https://github.com/GloriousEggroll/proton-ge-custom/releases/tag/GE-Proton10-25","assets":[)"
      R"({"name":"GE-Proton10-25.sha512sum","browser_download_url":")" + sum + R"(","size":200},)"
      R"({"name":"GE-Proton10-25.tar.gz","browser_download_url":")" + tarball + R"(","size":500000000}]},)"
      // 2: a draft
      R"({"tag_name":"GE-Proton10-26","draft":true,"assets":[{"name":"GE-Proton10-26.tar.gz","browser_download_url":")" +
      ghUrl(kGe, "GE-Proton10-26", "GE-Proton10-26.tar.gz") + R"("}]},)"
      // 3: its file lives somewhere else
      R"({"tag_name":"GE-Proton10-24","assets":[{"name":"GE-Proton10-24.tar.gz",)"
      R"("browser_download_url":"https://evil.example/GE-Proton10-24.tar.gz"}]},)"
      // 4: a prerelease without checksum, date or page, and a size that makes no sense
      R"({"tag_name":"GE-Proton10-23","prerelease":true,"html_url":"https://evil.example/x","assets":[)"
      R"({"name":"GE-Proton10-23.tar.gz","browser_download_url":")" + older + R"(","size":-5}]},)"
      // 5: its checksum lives somewhere else
      R"({"tag_name":"GE-Proton10-22","assets":[{"name":"GE-Proton10-22.tar.gz","browser_download_url":")" +
      ghUrl(kGe, "GE-Proton10-22", "GE-Proton10-22.tar.gz") + R"("},)"
      R"({"name":"GE-Proton10-22.sha512sum","browser_download_url":"https://evil.example/GE-Proton10-22.sha512sum"}]},)"
      // 6: the first one again, and things that are not releases
      R"({"tag_name":"GE-Proton10-25","assets":[{"name":"GE-Proton10-25.tar.gz","browser_download_url":")" + tarball +
      R"("}]},)"
      R"(42,"text",{"tag_name":"empty"},{"tag_name":"bad","assets":"none"}])";

  const std::optional<std::vector<ToolRelease>> releases = rancha::parseToolReleases(ToolSource::GeProton, json);
  CHECK(releases.has_value());
  if (!releases) return;
  CHECK(releases->size() == 2);
  if (releases->size() != 2) return;
  const ToolRelease& first = (*releases)[0];
  CHECK(first.source == ToolSource::GeProton);
  CHECK(first.tag == "GE-Proton10-25");
  CHECK(first.folder == "GE-Proton10-25");
  CHECK(first.fileName == "GE-Proton10-25.tar.gz");
  CHECK(first.download == tarball);
  CHECK(first.size == 500000000u);
  CHECK(first.checksum == sum);
  CHECK(first.date == "2026-11-30");
  CHECK(first.notes == "https://github.com/GloriousEggroll/proton-ge-custom/releases/tag/GE-Proton10-25");
  CHECK(!first.prerelease);
  const ToolRelease& second = (*releases)[1];
  CHECK(second.tag == "GE-Proton10-23");
  CHECK(second.download == older);
  CHECK(second.size == 0u);
  CHECK(second.checksum.empty());
  CHECK(second.date.empty());
  CHECK(second.notes.empty());
  CHECK(second.prerelease);

  CHECK(!rancha::parseToolReleases(ToolSource::GeProton, "").has_value());
  CHECK(!rancha::parseToolReleases(ToolSource::GeProton, "not json").has_value());
  CHECK(!rancha::parseToolReleases(ToolSource::GeProton, R"({"message":"API rate limit exceeded"})").has_value());
  const auto none = rancha::parseToolReleases(ToolSource::GeProton, "[]");
  CHECK(none.has_value() && none->empty());
  // The same answer read as another source offers nothing: none of its files are that source's.
  const auto other = rancha::parseToolReleases(ToolSource::ProtonCachyOs, json);
  CHECK(other.has_value() && other->empty());
}

void testChecksums() {
  CHECK(rancha::digestKindOf("a.sha512sum") == DigestKind::Sha512);
  CHECK(rancha::digestKindOf("A.SHA256SUM") == DigestKind::Sha256);
  CHECK(!rancha::digestKindOf("a.md5sum").has_value());
  CHECK(!rancha::digestKindOf("a.tar.gz").has_value());
  CHECK(rancha::digestHexLength(DigestKind::Sha512) == 128);
  CHECK(rancha::digestHexLength(DigestKind::Sha256) == 64);

  const std::string d512(128, 'a');
  const std::string d256(64, 'b');
  const std::string upper(128, 'C');
  const std::string lowerC(128, 'c');
  CHECK(rancha::parseChecksumFile(d512 + "  GE-Proton10-25.tar.gz\n", "GE-Proton10-25.tar.gz", DigestKind::Sha512) == d512);
  CHECK(rancha::parseChecksumFile(upper + " *GE-Proton10-25.tar.gz\r\n", "GE-Proton10-25.tar.gz", DigestKind::Sha512) ==
        lowerC);
  CHECK(rancha::parseChecksumFile(d512 + "  ./build/GE-Proton10-25.tar.gz", "GE-Proton10-25.tar.gz", DigestKind::Sha512) ==
        d512);
  // Several files listed: only the wanted one's line counts.
  CHECK(rancha::parseChecksumFile(lowerC + "  other.tar.gz\n" + d512 + "  a.tar.gz\n", "a.tar.gz", DigestKind::Sha512) ==
        d512);
  // A digest alone (the file holds nothing else).
  CHECK(rancha::parseChecksumFile("\n" + d256 + "\n", "a.tar.gz", DigestKind::Sha256) == d256);
  CHECK(!rancha::parseChecksumFile(d256 + "\n" + std::string(64, 'e') + "\n", "a.tar.gz", DigestKind::Sha256).has_value());
  // Only another file's digest, the wrong length, or not hex at all: nothing.
  CHECK(!rancha::parseChecksumFile(d512 + "  other.tar.gz\n", "a.tar.gz", DigestKind::Sha512).has_value());
  CHECK(!rancha::parseChecksumFile(d256 + "  a.tar.gz\n", "a.tar.gz", DigestKind::Sha512).has_value());
  CHECK(!rancha::parseChecksumFile(std::string(128, 'z') + "  a.tar.gz\n", "a.tar.gz", DigestKind::Sha512).has_value());
  CHECK(!rancha::parseChecksumFile("", "a.tar.gz", DigestKind::Sha256).has_value());
  CHECK(!rancha::parseChecksumFile("<html>Not Found</html>", "a.tar.gz", DigestKind::Sha256).has_value());

  CHECK(rancha::checksumMatches("ABCDEF", "abcdef\n"));
  CHECK(!rancha::checksumMatches("abcdef", "abcdee"));
  CHECK(!rancha::checksumMatches("", ""));
  CHECK(!rancha::checksumMatches(" ", "  "));
}

void testWhereBuildsGo() {
  WineHost host;
  host.toolsFolder = "/home/u/.local/share/rancha/tools";
  CHECK(rancha::toolKindFolder(host, WineKind::Proton) == "/home/u/.local/share/rancha/tools/proton");
  CHECK(rancha::toolKindFolder(host, WineKind::Wine) == "/home/u/.local/share/rancha/tools/wine");
  host.toolsFolder = "/t/";
  CHECK(rancha::toolKindFolder(host, WineKind::Wine) == "/t/wine");

  const std::set<std::string> files = {"/t/proton/GE/proton", "/t/wine/W64/bin/wine64", "/t/wine/W/bin/wine"};
  WineFs fs;
  fs.isFile = [&files](const std::string& path) { return files.count(path) != 0; };
  CHECK(rancha::isToolBuild(WineKind::Proton, "/t/proton/GE", fs));
  CHECK(!rancha::isToolBuild(WineKind::Wine, "/t/proton/GE", fs));
  CHECK(rancha::isToolBuild(WineKind::Wine, "/t/wine/W64", fs));
  CHECK(rancha::isToolBuild(WineKind::Wine, "/t/wine/W/", fs));
  CHECK(!rancha::isToolBuild(WineKind::Proton, "/t/wine/W", fs));
  CHECK(!rancha::isToolBuild(WineKind::Proton, "", fs));
  CHECK(!rancha::isToolBuild(WineKind::Proton, "/t/proton/GE", WineFs{}));
}

void testEntryPaths() {
  EntryPath path = rancha::archiveEntryPath("GE-Proton10-25/proton", 1);
  CHECK(path.safe && path.rel == "proton");
  path = rancha::archiveEntryPath("GE-Proton10-25/files/bin/wine", 1);
  CHECK(path.safe && path.rel == "files/bin/wine");
  path = rancha::archiveEntryPath("GE-Proton10-25/", 1);
  CHECK(path.safe && path.rel.empty());
  path = rancha::archiveEntryPath("./a//b/./c", 0);
  CHECK(path.safe && path.rel == "a/b/c");
  path = rancha::archiveEntryPath("./top/x", 1);
  CHECK(path.safe && path.rel == "x");
  path = rancha::archiveEntryPath("", 0);
  CHECK(path.safe && path.rel.empty());

  CHECK(!rancha::archiveEntryPath("/etc/passwd", 0).safe);
  CHECK(!rancha::archiveEntryPath("/top/x", 1).safe);
  CHECK(!rancha::archiveEntryPath("top/../../x", 1).safe);
  CHECK(!rancha::archiveEntryPath("..", 0).safe);
  CHECK(!rancha::archiveEntryPath("top/a\\..\\b", 1).safe);
}

/// What is already unpacked: links (path -> target) and everything else that exists.
struct FakeTree {
  std::map<std::string, std::string> links;
  std::set<std::string> items;
  LinkFs make() const {
    LinkFs fs;
    fs.readLink = [this](const std::string& rel) -> std::optional<std::string> {
      const auto it = links.find(rel);
      if (it == links.end()) return std::nullopt;
      return it->second;
    };
    fs.exists = [this](const std::string& rel) { return links.count(rel) != 0 || items.count(rel) != 0; };
    return fs;
  }
};

void testLinks() {
  FakeTree tree;
  tree.items = {"bin", "bin/wine", "lib", "lib/wine"};
  tree.links = {{"self", "."}, {"up", ".."}, {"loopA", "loopB"}, {"loopB", "loopA"}, {"libs", "lib"},
                {"escape", "/usr/lib"}};
  const LinkFs fs = tree.make();

  CHECK(rancha::resolveLinkInside("bin", "wine64", fs) == std::optional<std::string>("bin/wine64"));
  CHECK(rancha::resolveLinkInside("lib", "../bin/wine", fs) == std::optional<std::string>("bin/wine"));
  CHECK(rancha::resolveLinkInside("", "lib/./wine", fs) == std::optional<std::string>("lib/wine"));
  CHECK(rancha::resolveLinkInside("", "libs/wine", fs) == std::optional<std::string>("lib/wine"));
  CHECK(rancha::resolveLinkInside("", ".", fs) == std::optional<std::string>(""));

  // Out of the folder, straight away or through links already on disk.
  CHECK(!rancha::resolveLinkInside("", "/usr/lib", fs).has_value());
  CHECK(!rancha::resolveLinkInside("", "..", fs).has_value());
  CHECK(!rancha::resolveLinkInside("bin", "../..", fs).has_value());
  CHECK(!rancha::resolveLinkInside("", "self/..", fs).has_value());
  CHECK(!rancha::resolveLinkInside("", "up/x", fs).has_value());
  CHECK(!rancha::resolveLinkInside("", "escape/x", fs).has_value());
  // ".." after a part that is not on disk yet (a later entry could make it a link).
  CHECK(!rancha::resolveLinkInside("", "new/../bin", fs).has_value());
  // Links that go round in circles, empty targets and backslashes.
  CHECK(!rancha::resolveLinkInside("", "loopA", fs).has_value());
  CHECK(!rancha::resolveLinkInside("", "", fs).has_value());
  CHECK(!rancha::resolveLinkInside("", "bin\\..\\..", fs).has_value());
  // Without anything on disk nothing is followed, but ".." still needs a known folder.
  CHECK(rancha::resolveLinkInside("a", "b", LinkFs{}) == std::optional<std::string>("a/b"));
  CHECK(!rancha::resolveLinkInside("a", "../b", LinkFs{}).has_value());
}

}  // namespace

void testWineDownloads() {
  testSources();
  testDownloadUrls();
  testNames();
  testPickAsset();
  testParseReleases();
  testChecksums();
  testWhereBuildsGo();
  testEntryPaths();
  testLinks();
}
