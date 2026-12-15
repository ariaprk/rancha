// Tests for the libretro-thumbnails URL building (core/src/rom_thumbnails.cpp).
#include <string>

#include "check.h"
#include "rancha/rom_thumbnails.h"

void testRomThumbnails() {
  using namespace rancha;

  CHECK(romThumbRepos("psx").size() == 1);
  CHECK(romThumbRepos("psx")[0] == "Sony_-_PlayStation");
  CHECK(romThumbRepos("msx").size() == 2);
  CHECK(romThumbRepos("arcade").empty());
  CHECK(romThumbRepos("switch").empty());
  CHECK(romThumbRepos("").empty());

  CHECK(romThumbGameName("/roms/psx/Crash Bandicoot (USA).cue") == "Crash Bandicoot (USA)");
  CHECK(romThumbGameName("C:\\roms\\Q*bert (USA).nes") == "Q*bert (USA)");
  CHECK(romThumbGameName("NoExtension") == "NoExtension");
  CHECK(romThumbGameName(".hidden") == ".hidden");
  CHECK(romThumbGameName("/roms/").empty());

  CHECK(romThumbFileName("Q*bert: A&B <1>?/|`\\") == "Q_bert_ A_B _1______");
  CHECK(std::string(romThumbFolder(RomThumbKind::Title)) == "Named_Titles");
  CHECK(std::string(romThumbKindId(RomThumbKind::Snap)) == "snap");

  auto c = romThumbCandidates("psx", "/roms/Crash Bandicoot (USA).cue");
  CHECK(c.size() == 3);
  CHECK(c[0].kind == RomThumbKind::Boxart);
  CHECK(c[0].url ==
        "https://raw.githubusercontent.com/libretro-thumbnails/Sony_-_PlayStation/master/Named_Boxarts/"
        "Crash%20Bandicoot%20%28USA%29.png");
  CHECK(c[1].kind == RomThumbKind::Title);
  CHECK(c[2].kind == RomThumbKind::Snap);

  // Tags in [..] give a second name; two repos double it.
  c = romThumbCandidates("psx", "Game (USA) [b] [!].bin");
  CHECK(c.size() == 6);
  CHECK(c[1].name == "Game (USA)");
  c = romThumbCandidates("msx", "Game.rom");
  CHECK(c.size() == 6);
  CHECK(romThumbCandidates("psx", "Game [unclosed.bin").size() == 3);

  // UTF-8 bytes are percent-encoded; nothing outside the host can appear.
  c = romThumbCandidates("nes", "Pok\xC3\xA9mon.nes");
  CHECK(c.size() == 3 && c[0].url.find("Pok%C3%A9mon.png") != std::string::npos);
  c = romThumbCandidates("nes", "../../evil#?.nes");
  CHECK(c.size() == 3 && c[0].url.find("/../") == std::string::npos && c[0].url.find('#') == std::string::npos);

  CHECK(romThumbCandidates("arcade", "pacman.zip").empty());
  CHECK(romThumbCandidates("psx", "").empty());
}
