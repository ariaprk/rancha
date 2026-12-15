// Tests for the emulator downloads (core/src/emulator_downloads.cpp): the list, the `*` patterns, which GitHub files
// are offered, and which program inside an unpacked folder is started.
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/emulator_downloads.h"
#include "rancha/emulators.h"

using rancha::EmuHost;
using rancha::EmulatorPackage;

namespace {

std::string asset(const std::string& repo, const std::string& tag, const std::string& name, int size = 100) {
  return R"({"name":")" + name + R"(","browser_download_url":"https://github.com/)" + repo + "/releases/download/" + tag +
         "/" + name + R"(","size":)" + std::to_string(size) + "}";
}

void testList() {
  std::set<std::string> ids;
  for (const auto& emu : rancha::emulatorDownloads()) {
    CHECK(ids.insert(emu.id).second);  // no id twice
    CHECK(rancha::findPreset(emu.preset) != nullptr);
    CHECK(rancha::emulatorOffered(emu, EmuHost::Linux) || rancha::emulatorOffered(emu, EmuHost::Windows));
    CHECK(std::string(emu.license).size() > 0);
    if (rancha::emulatorOffered(emu, EmuHost::Windows)) CHECK(std::string(emu.windowsProgram).size() > 0);
    // a Linux download that is not an AppImage must say which program is inside it
    if (rancha::emulatorOffered(emu, EmuHost::Linux) &&
        rancha::emulatorPackageOf(emu.linuxAsset) != EmulatorPackage::AppImage)
      CHECK(std::string(emu.linuxProgram).size() > 0);
  }
  CHECK(ids.size() >= 8);
  CHECK(rancha::findEmulatorDownload("duckstation") != nullptr);
  CHECK(rancha::findEmulatorDownload("nope") == nullptr);
}

void testGlob() {
  CHECK(rancha::globMatch("a*c", "abc"));
  CHECK(rancha::globMatch("a*c", "ac"));
  CHECK(rancha::globMatch("a*c", "abbbc"));
  CHECK(!rancha::globMatch("a*c", "abd"));
  CHECK(!rancha::globMatch("a*c", "ab/c"));  // * never takes a '/'
  CHECK(rancha::globMatch("*", "x"));
  CHECK(!rancha::globMatch("*", "x/y"));
  CHECK(rancha::globMatch("pcsx2-v*-linux-appimage-x64-Qt.AppImage", "pcsx2-v2.4.0-linux-appimage-x64-Qt.AppImage"));
  CHECK(!rancha::globMatch("pcsx2-v*-linux-appimage-x64-Qt.AppImage", "pcsx2-v2.4.0-linux-appimage-x64-Qt.AppImage.zsync"));
  CHECK(rancha::globMatch("exact.zip", "exact.zip"));
  CHECK(!rancha::globMatch("exact.zip", "Exact.zip"));
  CHECK(!rancha::globMatch("", "a"));
  CHECK(rancha::globMatch("", ""));
}

void testUrls() {
  const auto& pcsx2 = *rancha::findEmulatorDownload("pcsx2");
  CHECK(rancha::emulatorReleasesUrl(pcsx2, EmuHost::Linux) ==
        "https://api.github.com/repos/PCSX2/pcsx2/releases?per_page=20");
  CHECK(rancha::emulatorReleasesUrl(pcsx2, EmuHost::Linux, 500).ends_with("per_page=100"));
  CHECK(rancha::emulatorLatestReleaseUrl(pcsx2, EmuHost::Linux) ==
        "https://api.github.com/repos/PCSX2/pcsx2/releases/latest");
  CHECK(rancha::emulatorReleasesUrl(pcsx2, EmuHost::Linux, 0).ends_with("per_page=1"));
  const std::string base = "https://github.com/PCSX2/pcsx2/releases/download/";
  CHECK(rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, base + "v2.4.0/a.AppImage"));
  CHECK(!rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, "https://github.com/evil/pcsx2/releases/download/v1/a"));
  CHECK(!rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, base + "v1/../../x"));
  CHECK(!rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, base + "v1/a?b"));
  CHECK(!rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, base + "v1/"));
  CHECK(!rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, base + "a.AppImage"));
  CHECK(!rancha::isEmulatorDownloadUrl(pcsx2, EmuHost::Linux, "http://github.com/PCSX2/pcsx2/releases/download/v1/a"));
  // RPCS3 builds for each system come from a different project
  const auto& rpcs3 = *rancha::findEmulatorDownload("rpcs3");
  const std::string win = "https://github.com/RPCS3/rpcs3-binaries-win/releases/download/b1/rpcs3.7z";
  CHECK(rancha::isEmulatorDownloadUrl(rpcs3, EmuHost::Windows, win));
  CHECK(!rancha::isEmulatorDownloadUrl(rpcs3, EmuHost::Linux, win));
}

void testPackages() {
  CHECK(rancha::emulatorPackageOf("a.AppImage") == EmulatorPackage::AppImage);
  CHECK(rancha::emulatorPackageOf("a.appimage") == EmulatorPackage::AppImage);
  CHECK(rancha::emulatorPackageOf("a.ZIP") == EmulatorPackage::Zip);
  CHECK(rancha::emulatorPackageOf("a.7z") == EmulatorPackage::SevenZip);
  CHECK(!rancha::emulatorPackageOf("a.tar.xz"));
  CHECK(!rancha::emulatorPackageOf("a.exe"));
  const auto& duck = *rancha::findEmulatorDownload("duckstation");
  CHECK(rancha::emulatorFolderName(duck, "v0.1-9000") == "duckstation-v0.1-9000");
  CHECK(rancha::emulatorFolderName(duck, "").empty());
  CHECK(rancha::emulatorFolderName(duck, "../x").empty());
  CHECK(rancha::emulatorFolderName(duck, "a b").empty());
}

void testParse() {
  const auto& pcsx2 = *rancha::findEmulatorDownload("pcsx2");
  const std::string repo = "PCSX2/pcsx2";
  const std::string json =
      "[" R"({"tag_name":"v2.5.1","published_at":"2026-12-01T10:00:00Z","html_url":"https://github.com/PCSX2/pcsx2/releases/tag/v2.5.1","prerelease":true,"assets":[)" +
      asset(repo, "v2.5.1", "pcsx2-v2.5.1-linux-appimage-x64-Qt.AppImage", 123) + "," +
      asset(repo, "v2.5.1", "pcsx2-v2.5.1-windows-x64-Qt.7z", 456) + "]}," +
      R"({"tag_name":"v2.5.0","draft":true,"assets":[)" + asset(repo, "v2.5.0", "pcsx2-v2.5.0-linux-appimage-x64-Qt.AppImage") +
      "]}," + R"({"tag_name":"v2.4.0","assets":[)" + asset(repo, "v2.4.0", "pcsx2-v2.4.0-macos-Qt.tar.xz") + "]}," +
      // a file of the right name that lives somewhere else is never offered
      R"({"tag_name":"v2.3.0","assets":[{"name":"pcsx2-v2.3.0-linux-appimage-x64-Qt.AppImage","browser_download_url":"https://evil.test/x.AppImage"}]},)" +
      R"({"tag_name":"v2.2.0","assets":[)" + asset(repo, "v2.2.0", "pcsx2-v2.2.0-linux-appimage-x64-Qt.AppImage") + "," +
      asset(repo, "v2.2.0", "pcsx2-v2.2.0-linux-appimage-x64-Qt.AppImage.sha256sum") + "]}," +
      R"({"tag_name":"v2.2.0","assets":[)" + asset(repo, "v2.2.0", "pcsx2-v2.2.0-linux-appimage-x64-Qt.AppImage") + "]}" + "]";
  const auto linux = rancha::parseEmulatorReleases(pcsx2, EmuHost::Linux, json);
  CHECK(linux.has_value());
  CHECK(linux->size() == 2);  // draft, macOS-only, foreign file and the repeated tag are left out
  if (linux->size() == 2) {
    const auto& newest = (*linux)[0];
    CHECK(newest.tag == "v2.5.1");
    CHECK(newest.folder == "pcsx2-v2.5.1");
    CHECK(newest.fileName == "pcsx2-v2.5.1-linux-appimage-x64-Qt.AppImage");
    CHECK(newest.size == 123);
    CHECK(newest.date == "2026-12-01");
    CHECK(newest.prerelease);
    CHECK(newest.checksum.empty());
    CHECK(newest.notes.starts_with("https://github.com/"));
    CHECK((*linux)[1].tag == "v2.2.0");
    CHECK((*linux)[1].checksum.ends_with(".sha256sum"));
    CHECK(!(*linux)[1].prerelease);
  }
  const auto windows = rancha::parseEmulatorReleases(pcsx2, EmuHost::Windows, json);
  CHECK(windows.has_value() && windows->size() == 1 && (*windows)[0].fileName == "pcsx2-v2.5.1-windows-x64-Qt.7z");
  CHECK(!rancha::parseEmulatorReleases(pcsx2, EmuHost::Linux, "{}"));
  CHECK(!rancha::parseEmulatorReleases(pcsx2, EmuHost::Linux, "not json"));
  CHECK(rancha::parseEmulatorReleases(pcsx2, EmuHost::Linux, "[]")->empty());
  CHECK(rancha::parseEmulatorReleases(pcsx2, EmuHost::Linux, "[1, null, {}]")->empty());
}

void testVersions() {
  const auto& duck = *rancha::findEmulatorDownload("duckstation");
  // A rolling tag: the version is the day its file was built.
  const std::string json = R"([{"tag_name":"latest","published_at":"2026-10-01T00:00:00Z","assets":[{"name":"DuckStation-x64.AppImage","browser_download_url":"https://github.com/stenzek/duckstation/releases/download/latest/DuckStation-x64.AppImage","size":5,"updated_at":"2026-12-12T08:00:00Z"}]}])";
  const auto rolling = rancha::parseEmulatorReleases(duck, EmuHost::Linux, json);
  CHECK(rolling && rolling->size() == 1 && (*rolling)[0].version == "2026-12-12" && (*rolling)[0].date == "2026-12-12");
  const auto& pcsx2 = *rancha::findEmulatorDownload("pcsx2");
  const std::string tagged = R"([{"tag_name":"v2.8.2","assets":[)" +
                             asset("PCSX2/pcsx2", "v2.8.2", "pcsx2-v2.8.2-linux-appimage-x64-Qt.AppImage") + "]}]";
  const auto numbered = rancha::parseEmulatorReleases(pcsx2, EmuHost::Linux, tagged);
  CHECK(numbered && numbered->size() == 1 && (*numbered)[0].version == "2.8.2");

  using rancha::compareEmulatorVersions;
  CHECK(compareEmulatorVersions("2.10", "2.9") > 0);
  CHECK(compareEmulatorVersions("2.9", "2.10") < 0);
  CHECK(compareEmulatorVersions("2.8.2", "2.8.2") == 0);
  CHECK(compareEmulatorVersions("2026-12-12", "2026-11-26") > 0);
  CHECK(compareEmulatorVersions("2.0.1", "2.0") > 0);
  CHECK(compareEmulatorVersions("2.0", "2.0-rc1") > 0);
  CHECK(compareEmulatorVersions("2.0-rc1", "2.0") < 0);
  CHECK(compareEmulatorVersions("0.1-9000", "0.1-10000") < 0);
  CHECK(compareEmulatorVersions("02.1", "2.1") == 0);
}

void testProgram() {
  const auto& duck = *rancha::findEmulatorDownload("duckstation");
  CHECK(rancha::pickEmulatorProgram(duck, EmuHost::Linux, {"readme.txt", "DuckStation-x64.AppImage"}) ==
        "DuckStation-x64.AppImage");
  CHECK(rancha::pickEmulatorProgram(duck, EmuHost::Windows,
                                    {"x/y/z/duckstation-qt-x64-ReleaseLTCG.exe", "duckstation-qt-x64-ReleaseLTCG.exe"}) ==
        "duckstation-qt-x64-ReleaseLTCG.exe");  // the least deep wins; three folders down is too deep anyway
  CHECK(rancha::pickEmulatorProgram(duck, EmuHost::Windows, {"x/y/z/duckstation-qt-x64-ReleaseLTCG.exe"}).empty());
  CHECK(rancha::pickEmulatorProgram(duck, EmuHost::Windows, {"b/duckstation-qt-x64-ReleaseLTCG.exe",
                                                             "a/duckstation-qt-x64-ReleaseLTCG.exe"}) ==
        "a/duckstation-qt-x64-ReleaseLTCG.exe");
  CHECK(rancha::pickEmulatorProgram(duck, EmuHost::Windows, {"../duckstation-qt-x64-ReleaseLTCG.exe",
                                                             "/duckstation-qt-x64-ReleaseLTCG.exe",
                                                             "a\\duckstation-qt-x64-ReleaseLTCG.exe"})
            .empty());
  const auto& melon = *rancha::findEmulatorDownload("melonds");
  CHECK(rancha::pickEmulatorProgram(melon, EmuHost::Linux, {"melonDS-x86_64.AppImage"}) == "melonDS-x86_64.AppImage");
  CHECK(rancha::pickEmulatorProgram(melon, EmuHost::Linux, {"melonDS-1.0-appimage-x86_64.zip"}).empty());
}

}  // namespace

void testEmulatorDownloads() {
  testList();
  testGlob();
  testUrls();
  testPackages();
  testParse();
  testVersions();
  testProgram();
}
