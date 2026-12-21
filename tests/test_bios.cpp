#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/bios.h"
#include "rancha/retroarch_systems.h"

void testBios() {
  using namespace rancha;

  // Every BIOS entry belongs to a known console, once, with at least one file.
  std::set<std::string> ids;
  for (const auto& system : retroArchSystems()) ids.insert(std::string(system.id));
  std::set<std::string> seen;
  for (const auto& spec : biosSpecs()) {
    CHECK(ids.count(spec.system) == 1);
    CHECK(seen.insert(spec.system).second);
    CHECK(!spec.files.empty());
  }

  CHECK(findBiosSpec("psx") != nullptr);
  CHECK(findBiosSpec("wonderswan") == nullptr);
  // Every console that needs or can use a BIOS has an entry.
  for (const char* id : {"gb", "gbc", "snes", "gamecube", "sms", "gamegear", "genesis", "32x", "dreamcast",
                         "atari7800", "jaguar", "msx", "arcade", "lynx", "coleco", "ps2"}) {
    CHECK(findBiosSpec(id) != nullptr);
  }
  CHECK(findBiosSpec("lynx")->rule == BiosRule::AnyOf);
  CHECK(findBiosSpec("coleco")->rule == BiosRule::AnyOf);
  CHECK(biosTargetName("gb", "DMG_BOOT.BIN") == "dmg_boot.bin");

  std::map<std::string, std::vector<std::string>> folders;
  const ListFolder list = [&](const std::string& folder) -> std::optional<std::vector<std::string>> {
    auto it = folders.find(folder);
    if (it == folders.end()) return std::nullopt;
    return it->second;
  };

  // A console without BIOS files.
  CHECK(biosStatus("wonderswan", "/sys", list).state == BiosState::None);

  // AnyOf: one file is enough, names compared without case.
  CHECK(biosStatus("psx", "/sys", list).state == BiosState::Missing);
  folders["/sys"] = {"SCPH5501.BIN", "other.txt"};
  auto psx = biosStatus("psx", "/sys", list);
  CHECK(psx.state == BiosState::Ready);
  CHECK(psx.found.size() == 1);
  CHECK(psx.found[0] == "scph5501.bin");
  CHECK(psx.missing.size() == 4);

  // All: every file is needed.
  folders["/sys"] = {"exec.bin"};
  CHECK(biosStatus("intellivision", "/sys", list).state == BiosState::Missing);
  folders["/sys"] = {"exec.bin", "grom.bin"};
  CHECK(biosStatus("intellivision", "/sys", list).state == BiosState::Ready);

  // Optional: missing files only make it partial.
  folders["/sys"] = {};
  CHECK(biosStatus("gba", "/sys", list).state == BiosState::Partial);
  folders["/sys"] = {"gba_bios.bin"};
  CHECK(biosStatus("gba", "/sys", list).state == BiosState::Ready);

  // A folder that cannot be listed counts as empty.
  CHECK(biosStatus("psx", "/nowhere", list).state == BiosState::Missing);
  CHECK(biosStatus("psx", "/sys", ListFolder{}).state == BiosState::Missing);

  // The name an added file gets.
  CHECK(biosTargetName("psx", "SCPH1001.bin") == "scph1001.bin");
  CHECK(biosTargetName("segacd", "bios_cd_u.bin") == "bios_CD_U.bin");
  CHECK(biosTargetName("psx", "game.bin").empty());
  // PS2: no fixed names, a pattern; the user's own name is kept
  CHECK(biosTargetName("ps2", "SCPH-70012_BIOS_V12_USA_200.BIN") == "SCPH-70012_BIOS_V12_USA_200.BIN");
  CHECK(biosTargetName("ps2", "ps2-0230a-20080220.bin") == "ps2-0230a-20080220.bin");
  CHECK(biosTargetName("ps2", "scph10000.rom").empty());
  CHECK(biosTargetName("ps2", "game.bin").empty());
  CHECK(biosTargetName("snes", "scph1001.bin").empty());

  // MD5: known good copies, compared without case; files without a known MD5 are not checked.
  CHECK(biosMd5Known("psx", "scph5501.bin", "490F666E1AFB15B7362B406ED1CEA246"));
  CHECK(!biosMd5Known("psx", "scph5501.bin", "00000000000000000000000000000000"));
  CHECK(biosMd5Known("nds", "firmware.bin", "anything"));
  CHECK(!biosMd5Known("psx", "game.bin", "490f666e1afb15b7362b406ed1cea246"));
  CHECK(biosMd5Known("atari800", "ATARIOSB.ROM", "a3e8d617c95d08031fe1b20d541434b2"));

  std::map<std::string, std::string> sums;
  const FileMd5 md5 = [&](const std::string& path) {
    auto it = sums.find(path);
    return it == sums.end() ? std::string() : it->second;
  };
  // AnyOf: one good copy is ready; only a bad copy is unverified.
  folders["/sys"] = {"scph5501.bin"};
  sums["/sys/scph5501.bin"] = "deadbeef";
  auto bad = biosStatus("psx", "/sys", list, md5);
  CHECK(bad.state == BiosState::Unverified);
  CHECK(bad.bad.size() == 1);
  CHECK(bad.found.empty());
  sums["/sys/scph5501.bin"] = "490f666e1afb15b7362b406ed1cea246";
  CHECK(biosStatus("psx", "/sys", list, md5).state == BiosState::Ready);
  folders["/sys"] = {"scph5501.bin", "scph1001.bin"};
  sums["/sys/scph1001.bin"] = "deadbeef";
  CHECK(biosStatus("psx", "/sys", list, md5).state == BiosState::Ready);
  // All: one bad file makes it unverified.
  folders["/sys"] = {"exec.bin", "grom.bin"};
  sums["/sys/exec.bin"] = "62e761035cb657903761800f4437b8af";
  sums["/sys/grom.bin"] = "deadbeef";
  CHECK(biosStatus("intellivision", "/sys", list, md5).state == BiosState::Unverified);
  sums["/sys/grom.bin"] = "0cd5946c6473e42e8e4c2137785e427f";
  CHECK(biosStatus("intellivision", "/sys", list, md5).state == BiosState::Ready);
  // The file is read under the name it really has in the folder.
  folders["/sys"] = {"GBA_BIOS.BIN"};
  sums["/sys/GBA_BIOS.BIN"] = "a860e8c0b6d573d191e4ec7db1b1e4f6";
  CHECK(biosStatus("gba", "/sys", list, md5).state == BiosState::Ready);

  // Scanning a folder for BIOS files.
  std::map<std::string, std::string> scanSums = {
      {"/d/psx-us.rom", "490F666E1AFB15B7362B406ED1CEA246"},  // a good scph5501 under another name
      {"/d/scph1001.bin", "00000000000000000000000000000000"},  // right name, not a known good copy
      {"/d/notes.txt", "11111111111111111111111111111111"},
  };
  std::set<std::string> hashed;
  const FileMd5 scanMd5 = [&scanSums, &hashed](const std::string& path) {
    hashed.insert(path);
    const auto it = scanSums.find(path);
    return it == scanSums.end() ? std::string() : it->second;
  };
  const auto findOf = [](const std::vector<BiosFind>& finds, const std::string& source) -> const BiosFind* {
    for (const auto& find : finds) {
      if (find.source == source) return &find;
    }
    return nullptr;
  };
  auto finds = biosScan({{"/d/psx-us.rom", 512 * 1024},
                         {"/d/scph1001.bin", 512 * 1024},
                         {"/d/notes.txt", 100},
                         {"/d/game.iso", 700ULL * 1024 * 1024},
                         {"/d/firmware.bin", 256 * 1024}},
                        scanMd5);
  const BiosFind* psxFind = findOf(finds, "/d/psx-us.rom");
  CHECK(psxFind != nullptr && psxFind->target == "scph5501.bin" && psxFind->system == "psx" && psxFind->checked);
  CHECK(findOf(finds, "/d/scph1001.bin") == nullptr);  // a bad copy is left out
  CHECK(findOf(finds, "/d/notes.txt") == nullptr);
  CHECK(findOf(finds, "/d/game.iso") == nullptr);
  CHECK(hashed.count("/d/game.iso") == 0);  // too big: not read
  const BiosFind* nds = findOf(finds, "/d/firmware.bin");
  CHECK(nds != nullptr && !nds->checked);  // no MD5 known: found by name
  // Without MD5s, files are found by name only.
  finds = biosScan({{"/d/scph1001.bin", 512 * 1024}, {"/d/psx-us.rom", 512 * 1024}});
  CHECK(finds.size() == 1 && finds[0].target == "scph1001.bin" && !finds[0].checked);
  // One find per target: a checked copy wins over one found by name only.
  finds = biosScan({{"/d/a/SCPH5501.BIN", 512 * 1024}, {"/d/psx-us.rom", 512 * 1024}}, scanMd5);
  CHECK(finds.size() == 1 && finds[0].source == "/d/psx-us.rom" && finds[0].checked);

  // ---- One BIOS folder per console (R10h)
  CHECK(consoleBiosFolder("/r/bios", "psx") == "/r/bios/psx");
  CHECK(consoleBiosFolder("/r/bios/", "psx") == "/r/bios/psx");
  CHECK(consoleBiosFolder("/r/bios", "..").empty());
  CHECK(consoleBiosFolder("/r/bios", "a/b").empty());
  CHECK(consoleBiosFolder("/r/bios", "PSX").empty());
  CHECK(consoleBiosFolder("", "psx").empty());

  // Copies the console's files that are missing; never replaces one that is there.
  folders["/r/bios/psx"] = {"SCPH5501.BIN", "scph1001.bin", "readme.txt", "scph5502.bin"};
  folders["/e/bios"] = {"scph5502.BIN"};
  auto plan = biosSyncPlan("psx", "/r/bios/psx", "/e/bios", list);
  CHECK(plan.size() == 2);
  CHECK(plan.size() == 2 && plan[0] == (BiosCopy{"/r/bios/psx/SCPH5501.BIN", "/e/bios/scph5501.bin"}));
  CHECK(plan.size() == 2 && plan[1] == (BiosCopy{"/r/bios/psx/scph1001.bin", "/e/bios/scph1001.bin"}));
  // The emulator's folder does not exist yet: everything is copied. The console's folder does not exist: nothing.
  CHECK(biosSyncPlan("psx", "/r/bios/psx", "/e/none", list).size() == 3);
  CHECK(biosSyncPlan("psx", "/r/none", "/e/bios", list).empty());
  CHECK(biosSyncPlan("snes", "/r/bios/psx", "/e/bios", list).empty());
  // Two copies whose names differ only in case: one.
  folders["/r/bios/gba"] = {"gba_bios.bin", "GBA_BIOS.BIN"};
  CHECK(biosSyncPlan("gba", "/r/bios/gba", "/e/none", list).size() == 1);

  // Which consoles an emulator gets the files of.
  const auto ra = biosSystemsOf("retroarch");
  CHECK(std::find(ra.begin(), ra.end(), "psx") != ra.end());
  CHECK(std::find(ra.begin(), ra.end(), "gba") != ra.end());
  CHECK(biosSystemsOf("duckstation") == std::vector<std::string>{"psx"});
  CHECK(biosSystemsOf("ppsspp").empty());
  CHECK(biosSystemsOf("nope").empty());

  // The emulators' own BIOS folders.
  std::set<std::string> existing;
  std::map<std::string, std::string> texts;
  BiosPlaces lin;
  lin.home = "/home/u";
  lin.exists = [&](const std::string& path) { return existing.count(path) > 0; };
  lin.readText = [&](const std::string& path) {
    auto it = texts.find(path);
    return it == texts.end() ? std::string() : it->second;
  };
  BiosPlaces windows = lin;
  windows.windows = true;
  windows.home = "C:/Users/u";
  windows.documents = "C:/Users/u/Documents";
  windows.localAppData = "C:/Users/u/AppData/Local";

  CHECK(emulatorBiosFolder("ppsspp", "/usr/bin/ppsspp", lin).empty());
  // RetroArch: retroarch.cfg's system_directory, else the default.
  CHECK(emulatorBiosFolder("retroarch", "/usr/bin/retroarch", lin) == "/home/u/.config/retroarch/system");
  texts["/home/u/.config/retroarch/retroarch.cfg"] = "video_driver = \"gl\"\nsystem_directory = \"~/bios\"\n";
  CHECK(emulatorBiosFolder("retroarch", "/usr/bin/retroarch", lin) == "/home/u/bios");
  texts["/home/u/.config/retroarch/retroarch.cfg"] = "system_directory = \"/data/sys\"\n";
  CHECK(emulatorBiosFolder("retroarch", "/usr/bin/retroarch", lin) == "/data/sys");
  texts["/home/u/.config/retroarch/retroarch.cfg"] = "system_directory = \"default\"\n";
  CHECK(emulatorBiosFolder("retroarch", "/usr/bin/retroarch", lin).empty());
  lin.xdgConfig = "/x/cfg";
  CHECK(emulatorBiosFolder("retroarch", "/usr/bin/retroarch", lin) == "/x/cfg/retroarch/system");
  texts.erase("/home/u/.config/retroarch/retroarch.cfg");
  lin.xdgConfig = "relative";  // not absolute: ignored
  CHECK(emulatorBiosFolder("retroarch", "/usr/bin/retroarch", lin) == "/home/u/.config/retroarch/system");
  lin.xdgConfig.clear();
  // An AppImage with its own home folder.
  existing.insert("/apps/RetroArch.AppImage.home");
  CHECK(emulatorBiosFolder("retroarch", "/apps/RetroArch.AppImage", lin) ==
        "/apps/RetroArch.AppImage.home/.config/retroarch/system");
  CHECK(emulatorBiosFolder("retroarch", "C:/RA/retroarch.exe", windows) == "C:/RA/system");
  texts["C:/RA/retroarch.cfg"] = "system_directory = \":\\bios\"\n";
  CHECK(emulatorBiosFolder("retroarch", "C:/RA/retroarch.exe", windows) == "C:/RA/bios");
  texts["C:/RA/retroarch.cfg"] = "system_directory = \"D:\\sys\"\n";
  CHECK(emulatorBiosFolder("retroarch", "C:/RA/retroarch.exe", windows) == "D:\\sys");

  // DuckStation.
  CHECK(emulatorBiosFolder("duckstation", "/apps/DuckStation.AppImage", lin) == "/home/u/.local/share/duckstation/bios");
  lin.xdgConfig = "/x/cfg";
  CHECK(emulatorBiosFolder("duckstation", "/apps/DuckStation.AppImage", lin) == "/x/cfg/duckstation/bios");
  lin.xdgConfig.clear();
  existing.insert("/apps/portable.txt");
  CHECK(emulatorBiosFolder("duckstation", "/apps/DuckStation.AppImage", lin) == "/apps/bios");
  CHECK(emulatorBiosFolder("duckstation", "C:/DS/duckstation-qt.exe", windows) ==
        "C:/Users/u/AppData/Local/DuckStation/bios");
  existing.insert("C:/Users/u/Documents/DuckStation");
  CHECK(emulatorBiosFolder("duckstation", "C:/DS/duckstation-qt.exe", windows) == "C:/Users/u/Documents/DuckStation/bios");
  existing.insert("C:/DS/settings.ini");
  CHECK(emulatorBiosFolder("duckstation", "C:/DS/duckstation-qt.exe", windows) == "C:/DS/bios");

  // PCSX2 (an AppImage is never portable through files next to it).
  CHECK(emulatorBiosFolder("pcsx2", "/apps/pcsx2.AppImage", lin) == "/home/u/.config/PCSX2/bios");
  CHECK(emulatorBiosFolder("pcsx2", "/opt/pcsx2/pcsx2-qt", lin) == "/home/u/.config/PCSX2/bios");
  CHECK(emulatorBiosFolder("pcsx2", "C:/P2/pcsx2-qt.exe", windows) == "C:/Users/u/Documents/PCSX2/bios");
  existing.insert("C:/P2/portable.txt");
  CHECK(emulatorBiosFolder("pcsx2", "C:/P2/pcsx2-qt.exe", windows) == "C:/P2/bios");
  texts["C:/P2/portable.txt"] = " data \r\n";
  CHECK(emulatorBiosFolder("pcsx2", "C:/P2/pcsx2-qt.exe", windows) == "C:/P2/data/bios");
  texts["C:/P2/portable.txt"] = "D:\\elsewhere";
  CHECK(emulatorBiosFolder("pcsx2", "C:/P2/pcsx2-qt.exe", windows).empty());
  existing.insert("C:/P2/portable.ini");
  CHECK(emulatorBiosFolder("pcsx2", "C:/P2/pcsx2-qt.exe", windows) == "C:/P2/bios");

  // Before an emulator starts: the files of every console it gets.
  EmulatorProfile duck;
  duck.preset = "duckstation";
  duck.exe = "C:/DS/duckstation-qt.exe";  // portable (settings.ini): C:/DS/bios
  folders["C:/DS/bios"] = {"scph1001.bin"};
  auto launch = biosLaunchPlan(duck, "/r/bios", windows, list);
  CHECK(launch.size() == 2);
  CHECK(launch.size() == 2 && launch[0] == (BiosCopy{"/r/bios/psx/SCPH5501.BIN", "C:/DS/bios/scph5501.bin"}));
  EmulatorProfile ra2;
  ra2.preset = "custom";
  ra2.retroarch = true;  // a RetroArch made by hand still gets RetroArch's consoles
  ra2.exe = "C:/RA/retroarch.exe";
  launch = biosLaunchPlan(ra2, "/r/bios", windows, list);
  CHECK(launch.size() == 4);  // three PlayStation files and one GBA file
  CHECK(std::any_of(launch.begin(), launch.end(), [](const BiosCopy& c) { return c.target == "D:\\sys/scph5501.bin"; }));
  EmulatorProfile other;
  other.preset = "ppsspp";
  other.exe = "/usr/bin/ppsspp";
  CHECK(biosLaunchPlan(other, "/r/bios", lin, list).empty());

  // Consoles that need keys or firmware instead of BIOS files get legal guidance, never a download.
  for (const char* id : {"3ds", "switch", "ps3", "vita"}) CHECK(!firmwareGuide(id).empty());
  CHECK(firmwareGuide("snes").empty());
  CHECK(firmwareGuide("psx").empty());
  CHECK(firmwareGuide("").empty());
}
