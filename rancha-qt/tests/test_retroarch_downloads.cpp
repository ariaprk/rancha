#include <string>
#include <vector>

#include "check.h"
#include "rancha/retroarch_downloads.h"

using namespace rancha;

namespace {

void testVersions() {
  CHECK(compareDottedVersions("1.9.0", "1.21.0") < 0);
  CHECK(compareDottedVersions("1.21.0", "1.21.0") == 0);
  CHECK(compareDottedVersions("2.0.0", "1.99.9") > 0);
  const std::string html =
      "<a href=\"../\">..</a><a href=\"1.9.0/\">1.9.0/</a><a href=\"/stable/1.21.0/\">x</a>"
      "<a href=\"https://buildbot.libretro.com/stable/1.20.0/\">y</a><a href=\"nightly/\">n</a>"
      "<a href=\"1.22.0-rc1/\">rc</a><a href=\"1.2/\">short</a>";
  const auto latest = latestRetroArchVersion(html);
  CHECK(latest.has_value() && *latest == "1.21.0");
  CHECK(!latestRetroArchVersion("<a href=\"nightly/\">n</a>").has_value());
}

void testUrls() {
  CHECK(retroArchDownloadUrl("1.21.0", EmuHost::Linux) ==
        "https://buildbot.libretro.com/stable/1.21.0/linux/x86_64/RetroArch.7z");
  CHECK(retroArchDownloadUrl("1.21.0", EmuHost::Windows) ==
        "https://buildbot.libretro.com/stable/1.21.0/windows/x86_64/RetroArch.7z");
  CHECK(retroArchDownloadUrl("../1.0.0", EmuHost::Linux).empty());
  CHECK(retroArchFolderName("1.21.0") == "retroarch-1.21.0");
  CHECK(retroArchFolderName("x").empty());
  CHECK(isLibretroUrl("https://buildbot.libretro.com/nightly/linux/x86_64/latest/mgba_libretro.so.zip"));
  CHECK(!isLibretroUrl("http://buildbot.libretro.com/stable/"));
  CHECK(!isLibretroUrl("https://buildbot.libretro.com.evil.example/x"));
  CHECK(!isLibretroUrl("https://buildbot.libretro.com/../x"));
  CHECK(!isLibretroUrl("https://buildbot.libretro.com/x?y"));
  CHECK(libretroCoresIndexUrl(EmuHost::Linux) ==
        "https://buildbot.libretro.com/nightly/linux/x86_64/latest/.index-extended");
  CHECK(libretroCoresBase(EmuHost::Windows) == "https://buildbot.libretro.com/nightly/windows/x86_64/latest/");
}

void testCores() {
  CHECK(libretroCoreFile("mgba", EmuHost::Linux) == "mgba_libretro.so");
  CHECK(libretroCoreFile("mgba", EmuHost::Windows) == "mgba_libretro.dll");
  CHECK(libretroCoreFile("../x", EmuHost::Linux).empty());
  CHECK(!isSafeCoreId("Mgba"));
  CHECK(isSafeCoreId("mupen64plus_next"));
  const std::string index =
      "2026-12-01 0a1b2c3d snes9x_libretro.so.zip\n"
      "2026-11-30 ffffffff mgba_libretro.so.zip\n"
      "2026-11-29 00000000 mgba_libretro.so.zip\n"
      "2026-11-28 12345678 bad_libretro.dll.zip\n"
      "2026-11-28 1234567 short_libretro.so.zip\n"
      "2026-11-28 12345678 Evil_libretro.so.zip\n"
      "broken line\n";
  const auto cores = parseLibretroIndex(index, EmuHost::Linux);
  CHECK(cores.size() == 2);
  if (cores.size() == 2) {
    CHECK(cores[0].id == "mgba" && cores[0].crc32 == 0xffffffffu && cores[0].date == "2026-11-30");
    CHECK(cores[1].id == "snes9x" && cores[1].crc32 == 0x0a1b2c3du);
    CHECK(cores[1].zipName == "snes9x_libretro.so.zip");
  }
  CHECK(parseLibretroIndex(index, EmuHost::Windows).size() == 1);
  const std::string data = "123456789";
  CHECK(crc32Update(0, data.data(), data.size()) == 0xCBF43926u);
  const std::uint32_t half = crc32Update(0, data.data(), 4);
  CHECK(crc32Update(half, data.data() + 4, 5) == 0xCBF43926u);
}

void testProgram() {
  const std::vector<std::string> linuxFiles = {"RetroArch-Linux-x86_64/retroarch",
                                          "RetroArch-Linux-x86_64/RetroArch-Linux-x86_64.AppImage"};
  CHECK(pickRetroArchProgram(EmuHost::Linux, linuxFiles) == "RetroArch-Linux-x86_64/RetroArch-Linux-x86_64.AppImage");
  CHECK(pickRetroArchProgram(EmuHost::Linux, {"a/retroarch"}) == "a/retroarch");
  CHECK(pickRetroArchProgram(EmuHost::Linux, {"a/b/c/retroarch", "../retroarch", "/retroarch"}).empty());
  CHECK(pickRetroArchProgram(EmuHost::Windows, {"RetroArch-Win64/retroarch.exe", "RetroArch-Win64/x.exe"}) ==
        "RetroArch-Win64/retroarch.exe");
}

void testLatestStable() {
  EmulatorRelease pre, stable, old;
  pre.tag = "v3-rc"; pre.prerelease = true;
  stable.tag = "v2";
  old.tag = "v1";
  const auto pick = latestStableEmulatorRelease({pre, stable, old});
  CHECK(pick.has_value() && pick->tag == "v2");
  CHECK(!latestStableEmulatorRelease({pre}).has_value());
  CHECK(!latestStableEmulatorRelease({}).has_value());
}

}  // namespace

void testRetroArchDownloads() {
  testVersions();
  testUrls();
  testCores();
  testProgram();
  testLatestStable();
}
