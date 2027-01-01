// Tests for core/src/emulators.cpp (port of src/shared/emulators.ts, src/main/emulatorLaunch.ts and
// runWithEmulator of src/main/ipc.ts). The platform is always passed explicitly so the results are the same on
// Linux and Windows.
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/emulators.h"

using namespace rancha;

namespace {

constexpr Platform kWin = Platform::Windows;
constexpr Platform kLinux = Platform::Linux;

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A fake file system: folder -> names inside it. Folders that are not in the map do not exist.
ListFolder fakeList(std::map<std::string, std::vector<std::string>> folders) {
  return [folders = std::move(folders)](const std::string& folder) -> std::optional<std::vector<std::string>> {
    const auto found = folders.find(folder);
    if (found == folders.end()) return std::nullopt;
    return found->second;
  };
}

EmulatorProfile profile(std::string id, std::string exe, std::string args, bool retroarch = false,
                        std::string entry = "") {
  return EmulatorProfile{id, "Emu " + id, "custom", std::move(exe), std::move(args), retroarch, std::move(entry)};
}

Item rom(std::string target, std::optional<std::string> emulator, std::optional<std::string> core = std::nullopt) {
  Item item;
  item.id = "g1";
  item.kind = ItemKind::Launchable;
  item.name = "Game";
  item.target = std::move(target);
  item.emulator = std::move(emulator);
  item.core = std::move(core);
  return item;
}

void testPresets() {
  CHECK(emulatorPresets().size() == 15);
  CHECK(emulatorPresets().front().id == "retroarch");
  CHECK(emulatorPresets().front().retroarch);
  CHECK(emulatorPresets().back().id == "custom");
  const EmulatorPreset* cemu = findPreset("cemu");
  CHECK(cemu != nullptr && cemu->entry == "code\\*.rpx" && cemu->args == "-f -g \"{entry}\"");
  CHECK(findPreset("nope") == nullptr);
  CHECK(findPreset("azahar") != nullptr && findPreset("azahar")->args == "-f \"{rom}\"");
  CHECK(findPreset("xemu") != nullptr && findPreset("xemu")->args == "-dvd_path \"{rom}\"");
  CHECK(findPreset("flycast") != nullptr && findPreset("flycast")->args == "\"{rom}\"");
  CHECK(findPreset("vita3k") != nullptr && findPreset("vita3k")->args == "\"{rom}\"");
  CHECK(findPreset("azahar")->name == "Azahar" && findPreset("xemu")->name == "xemu");

  const EmulatorPreset& retroarch = *findPreset("retroarch");
  const EmulatorProfile first = newProfile(retroarch, {});
  CHECK(first.id == "retroarch" && first.name == "RetroArch" && first.preset == "retroarch");
  CHECK(first.exe.empty() && first.retroarch && first.args == "-f -L \"{core}\" \"{rom}\"" && first.entry.empty());
  CHECK(newProfile(retroarch, {first}).id == "retroarch-2");
  CHECK(newProfile(retroarch, {first, profile("retroarch-2", "", "")}).id == "retroarch-3");
  CHECK(newProfile(*findPreset("rpcs3"), {}).entry == "PS3_GAME\\USRDIR\\EBOOT.BIN");
  CHECK(emulatorNameFromProgram("C:/Emulators/eden.exe") == "Eden");
  CHECK(emulatorNameFromProgram("C:/Tools/my_emulator-x64.exe") == "My Emulator X64");
  CHECK(emulatorNameFromProgram("C:/Program Files/mGBA/mGBA.exe") == "mGBA");
  CHECK(emulatorNameFromProgram("").empty());
}

void testRomFiles() {
  CHECK(isAmbiguousRom("D:\\Roms\\game.ISO"));
  CHECK(isAmbiguousRom("/roms/game.chd"));
  CHECK(isAmbiguousRom("game.m3u"));
  CHECK(!isAmbiguousRom("game.sfc"));
  CHECK(!isAmbiguousRom(".iso"));  // dot at the start: no extension (dot > 0 in the original)
  CHECK(!isAmbiguousRom("game"));

  CHECK(isCoreFileName("snes9x_libretro.dll"));
  CHECK(isCoreFileName("mupen64plus_next_libretro.so"));
  CHECK(!isCoreFileName(""));
  CHECK(!isCoreFileName("_x_libretro.dll"));
  CHECK(!isCoreFileName("../evil_libretro.dll"));
  CHECK(!isCoreFileName("a\\b_libretro.dll"));
  CHECK(!isCoreFileName(std::string(101, 'a')));
}

void testResolveEntry() {
  const auto list = fakeList({{"C:\\Games\\WiiU\\code", {"Zeta.rpx", "alpha.RPX", "readme.txt"}},
                              {"/games/wiiu/code", {"b.rpx", "a.rpx"}}});
  CHECK(resolveEntry("C:\\Games\\WiiU", "code\\*.rpx", list, kWin) == std::optional<std::string>("C:\\Games\\WiiU\\code\\alpha.RPX"));
  CHECK(resolveEntry("C:\\Games\\WiiU\\", "code/*.rpx", list, kWin) == std::optional<std::string>("C:\\Games\\WiiU\\code\\alpha.RPX"));
  CHECK(resolveEntry("/games/wiiu", "code\\*.rpx", list, kLinux) == std::optional<std::string>("/games/wiiu/code/a.rpx"));
  // no wildcard: the path is built without looking at the disk
  CHECK(resolveEntry("C:\\PS3\\Game", "PS3_GAME\\USRDIR\\EBOOT.BIN", list, kWin) ==
        std::optional<std::string>("C:\\PS3\\Game\\PS3_GAME\\USRDIR\\EBOOT.BIN"));
  CHECK(!resolveEntry("C:\\Games\\WiiU", "code\\*.elf", list, kWin));     // nothing matches
  CHECK(!resolveEntry("C:\\Games\\Other", "code\\*.rpx", list, kWin));    // folder missing
  CHECK(!resolveEntry("C:\\Games\\WiiU", "..\\code\\*.rpx", list, kWin));  // never ".."
  CHECK(!resolveEntry("C:\\Games\\WiiU", "\\/", list, kWin));             // empty pattern
}

void testBuildLaunch() {
  const EmulatorProfile ra = profile("ra", "C:\\RA\\retroarch.exe", "-f -L \"{core}\" \"{rom}\"", true);
  const LaunchCommand launch =
      buildLaunch(ra, "D:\\Roms\\Mario World.sfc", std::string("C:\\RA\\cores\\snes9x_libretro.dll"), std::nullopt, kWin);
  CHECK(launch.command == "C:\\RA\\retroarch.exe");
  CHECK((launch.args == std::vector<std::string>{"-f", "-L", "C:\\RA\\cores\\snes9x_libretro.dll", "D:\\Roms\\Mario World.sfc"}));
  CHECK(launch.cwd == "C:\\RA");

  const EmulatorProfile tokens = profile("t", "/usr/bin/emu", "{romdir} {romname} \"{entry}\" {other} x{rom}y");
  const LaunchCommand filled = buildLaunch(tokens, "/roms/snes/Mario World.sfc", std::nullopt, std::nullopt, kLinux);
  CHECK((filled.args == std::vector<std::string>{"/roms/snes", "Mario World", "/roms/snes/Mario World.sfc", "{other}",
                                                  "x/roms/snes/Mario World.sfcy"}));
  CHECK(filled.cwd == "/usr/bin");
  // a value containing braces is not filled again
  const LaunchCommand braces = buildLaunch(profile("b", "/e", "{rom}"), "/r/{core}.nes", std::nullopt, std::nullopt, kLinux);
  CHECK((braces.args == std::vector<std::string>{"/r/{core}.nes"}));
  const LaunchCommand entry =
      buildLaunch(profile("c", "C:\\Cemu\\Cemu.exe", "-f -g \"{entry}\""), "D:\\WiiU\\Game", std::nullopt,
                  std::string("D:\\WiiU\\Game\\code\\a.rpx"), kWin);
  CHECK((entry.args == std::vector<std::string>{"-f", "-g", "D:\\WiiU\\Game\\code\\a.rpx"}));

  bool noExe = false;
  try {
    buildLaunch(profile("e", "  ", "{rom}"), "x.nes", std::nullopt, std::nullopt, kWin);
  } catch (const LaunchError& error) {
    noExe = contains(error.what(), "Settings > Emulators");
  }
  CHECK(noExe);
  bool noCore = false;
  try {
    buildLaunch(ra, "x.sfc", std::nullopt, std::nullopt, kWin);
  } catch (const LaunchError& error) {
    noCore = contains(error.what(), "needs a RetroArch core");
  }
  CHECK(noCore);
}

void testCores() {
  CHECK((coreFiles({"b_libretro.so", "readme.txt", "A_libretro.DLL", "c_libretro.dylib", "_libretro.txt"}) ==
         std::vector<std::string>{"A_libretro.DLL", "b_libretro.so", "c_libretro.dylib"}));
  const EmulatorProfile ra = profile("ra", "C:\\RA\\retroarch.exe", "", true);
  CHECK(coresFolder(ra, kWin) == "C:\\RA\\cores");
  CHECK(isBareCommand("retroarch"));
  CHECK(!isBareCommand("/usr/bin/retroarch"));
  CHECK(!isBareCommand("C:\\RA\\retroarch.exe"));
  CHECK(!isBareCommand("   "));

  CHECK((coresFolders(ra, kWin, "C:\\Users\\me") == std::vector<std::string>{"C:\\RA\\cores"}));
  {
    // Rancha's own RetroArch folders: newest version first, "cores" at the top or one folder down
    const std::map<std::string, std::vector<std::string>> tree = {
        {"/t", {"retroarch-1.9.0", "retroarch-1.22.2", "other"}},
        {"/t/retroarch-1.22.2", {"RetroArch-Linux-x86_64"}},
        {"/t/retroarch-1.22.2/RetroArch-Linux-x86_64", {"cores", "RetroArch-Linux-x86_64.AppImage"}},
        {"/t/retroarch-1.9.0", {"cores"}},
    };
    const ListFolder list = [&tree](const std::string& folder) -> std::optional<std::vector<std::string>> {
      const auto it = tree.find(folder);
      if (it == tree.end()) return std::nullopt;
      return it->second;
    };
    const auto own = ranchaCoresFolders("/t", list, kLinux);
    CHECK((own == std::vector<std::string>{"/t/retroarch-1.22.2/RetroArch-Linux-x86_64/cores", "/t/retroarch-1.9.0/cores"}));
    CHECK(ranchaCoresFolders("", list, kLinux).empty());
    CHECK(ranchaCoresFolders("/missing", list, kLinux).empty());
    // they always come first, even for a system RetroArch, and are not listed twice
    const auto system = coresFolders(profile("ra", "retroarch", "", true), kLinux, "/home/me", own);
    CHECK(system.size() > 2 && system[0] == own[0] && system[1] == own[1] && system[2] == "/home/me/.config/retroarch/cores");
    const auto ranchas = coresFolders(profile("ra", "/t/retroarch-1.22.2/RetroArch-Linux-x86_64/RetroArch-Linux-x86_64.AppImage", "", true),
                                      kLinux, "/home/me", own);
    CHECK(std::count(ranchas.begin(), ranchas.end(), own[0]) == 1 && ranchas[0] == own[0]);
  }
  CHECK(coresFolders(profile("ra", "retroarch", "", true), kWin, "C:\\Users\\me").empty());
  const auto onLinux = coresFolders(profile("ra", "retroarch", "", true), kLinux, "/home/me");
  CHECK(onLinux.size() == 6);
  CHECK(!onLinux.empty() && onLinux.front() == "/home/me/.config/retroarch/cores");
  CHECK(coresFolders(profile("ra", "/opt/ra/retroarch", "", true), kLinux, "/home/me").front() == "/opt/ra/cores");
  const auto appImage = coresFolders(profile("ra", "/opt/ra/RA.AppImage", "", true), kLinux, "/home/me");
  CHECK(appImage.size() == 8);
  CHECK(appImage.size() > 1 && appImage[0] == "/opt/ra/cores" && appImage[1] == "/opt/ra/RA.AppImage.home/.config/retroarch/cores");
  CHECK(coresFolders(profile("ra", "C:\\RA\\RA.AppImage", "", true), kWin, "C:\\Users\\me").size() == 1);

  // Rancha's own RetroArch folders: newest version first, both layouts, always searched first
  const std::string root = "/d/tools/retroarch";
  const auto ownList = fakeList({{root, {"retroarch-1.9.0", "retroarch-1.22.2", "other"}},
                              {root + "/retroarch-1.22.2", {"RetroArch-Linux-x86_64"}},
                              {root + "/retroarch-1.22.2/RetroArch-Linux-x86_64", {"cores", "RA.AppImage"}},
                              {root + "/retroarch-1.9.0", {"cores"}}});
  const auto own = ranchaCoresFolders(root, ownList, kLinux);
  CHECK(own.size() == 2);
  CHECK(own.size() == 2 && own[0] == root + "/retroarch-1.22.2/RetroArch-Linux-x86_64/cores" &&
        own[1] == root + "/retroarch-1.9.0/cores");
  CHECK(ranchaCoresFolders("", ownList, kLinux).empty());
  CHECK(ranchaCoresFolders("/missing", ownList, kLinux).empty());
  const auto mixed = coresFolders(
      profile("ra", root + "/retroarch-1.22.2/RetroArch-Linux-x86_64/RA.AppImage", "", true), kLinux, "/home/me", own);
  CHECK(mixed.size() == 9);  // the folder next to the program is the same as own[0] and is not repeated
  CHECK(mixed.size() > 2 && mixed[0] == own[0] && mixed[1] == own[1]);
  const auto bare = coresFolders(profile("ra", "retroarch", "", true), kLinux, "/home/me", own);
  CHECK(!bare.empty() && bare[0] == own[0]);

  const auto list = fakeList({{"C:\\A", {"x_libretro.dll", "notes.txt"}}, {"C:\\B", {"y_libretro.dll", "x_libretro.dll"}}});
  const auto cores = installedCores({"C:\\A", "C:\\Missing", "C:\\B"}, list, kWin);
  CHECK((cores == std::vector<std::pair<std::string, std::string>>{{"x_libretro.dll", "C:\\A\\x_libretro.dll"},
                                                                   {"y_libretro.dll", "C:\\B\\y_libretro.dll"}}));

  const std::vector<std::string> installed = {"mgba_libretro.dll", "bsnes_libretro.dll", "snes9x_libretro.dll"};
  CHECK((suggestCores("D:\\Roms\\GAME.SFC", installed) ==
         std::vector<CoreChoice>{{"snes9x_libretro.dll", true}, {"bsnes_libretro.dll", true}, {"mgba_libretro.dll", false}}));
  CHECK((suggestCores("game.unknown", installed) ==
         std::vector<CoreChoice>{{"bsnes_libretro.dll", false}, {"mgba_libretro.dll", false}, {"snes9x_libretro.dll", false}}));
  CHECK(likelyCore("game.sfc", installed) == std::optional<std::string>("snes9x_libretro.dll"));
  CHECK(!likelyCore("game.sfc", {"mgba_libretro.dll"}));
  CHECK(!likelyCore("game.iso", {"pcsx2_libretro.dll"}));  // ambiguous: never guessed
  CHECK(!likelyCore("game.sfc", {}));

  CHECK(coreLabel("snes9x_libretro.dll") == "snes9x");
  CHECK(coreLabel("mupen64plus_next_libretro.SO") == "mupen64plus_next");
  CHECK(coreLabel("plain") == "plain");
}

void testRunWithEmulator() {
  std::vector<LaunchCommand> started;
  EmulatorDeps deps;
  deps.platform = kWin;
  deps.home = "C:\\Users\\me";
  deps.list = fakeList({{"C:\\RA\\cores", {"snes9x_libretro.dll"}}, {"D:\\WiiU\\Game\\code", {"main.rpx"}}});
  deps.exists = [](const std::string& path) {
    return path == "C:\\RA\\retroarch.exe" || path == "C:\\Cemu\\Cemu.exe" || path == "D:\\WiiU\\Game\\code\\main.rpx";
  };
  deps.isFolder = [](const std::string& path) { return path == "D:\\WiiU\\Game" || path == "D:\\WiiU\\Empty"; };
  deps.start = [&](const LaunchCommand& launch) {
    started.push_back(launch);
    return std::string();
  };
  const std::vector<EmulatorProfile> profiles = {
      profile("ra", "C:\\RA\\retroarch.exe", "-L \"{core}\" \"{rom}\"", true),
      profile("cemu", "C:\\Cemu\\Cemu.exe", "-g \"{entry}\"", false, "code\\*.rpx"),
      profile("gone", "C:\\Gone\\emu.exe", "\"{rom}\""),
      profile("unset", "", "\"{rom}\""),
  };

  CHECK(runWithEmulator(rom("D:\\a.sfc", "ra", "snes9x_libretro.dll"), profiles, deps).empty());
  CHECK(started.size() == 1);
  CHECK(!started.empty() && (started.back().args == std::vector<std::string>{"-L", "C:\\RA\\cores\\snes9x_libretro.dll", "D:\\a.sfc"}));

  CHECK(contains(runWithEmulator(rom("D:\\a.sfc", "deleted"), profiles, deps), "was removed from Settings"));
  CHECK(contains(runWithEmulator(rom("D:\\a.sfc", std::nullopt), profiles, deps), "was removed from Settings"));
  CHECK(contains(runWithEmulator(rom("D:\\a.sfc", "unset"), profiles, deps), "Set the program of"));
  const std::string noCore = runWithEmulator(rom("D:\\a.sfc", "ra", "bsnes_libretro.dll"), profiles, deps);
  CHECK(contains(noCore, "“bsnes_libretro.dll” was not found") && contains(noCore, "C:\\RA\\cores"));
  CHECK(contains(runWithEmulator(rom("D:\\a.sfc", "ra"), profiles, deps), "needs a RetroArch core"));
  CHECK(contains(runWithEmulator(rom("D:\\a.nes", "gone"), profiles, deps), "The emulator program was not found"));

  // a game kept as a folder: the main file inside is found
  CHECK(runWithEmulator(rom("D:\\WiiU\\Game", "cemu"), profiles, deps).empty());
  CHECK(!started.empty() && (started.back().args == std::vector<std::string>{"-g", "D:\\WiiU\\Game\\code\\main.rpx"}));
  CHECK(contains(runWithEmulator(rom("D:\\WiiU\\Empty", "cemu"), profiles, deps), "Could not find “code\\*.rpx”"));
  // a plain file with an entry setting is used as it is
  CHECK(runWithEmulator(rom("D:\\WiiU\\game.wua", "cemu"), profiles, deps).empty());
  CHECK(!started.empty() && (started.back().args == std::vector<std::string>{"-g", "D:\\WiiU\\game.wua"}));

  deps.start = [](const LaunchCommand&) { return std::string("The program could not be started."); };
  CHECK(runWithEmulator(rom("D:\\a.sfc", "ra", "snes9x_libretro.dll"), profiles, deps) == "The program could not be started.");
}

void testListFolderNames() {
  CHECK(!listFolderNames(""));
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "rancha_test_emulators";
  std::error_code ignored;
  fs::remove_all(root, ignored);
  fs::create_directories(root / "sub");
  std::ofstream(root / "snes9x_libretro.dll") << "x";
  {
    const auto names = listFolderNames(root.generic_string());
    CHECK(names && names->size() == 2);
    CHECK(names && coreFiles(*names) == std::vector<std::string>{"snes9x_libretro.dll"});
  }
  CHECK(!listFolderNames((root / "missing").generic_string()));
  fs::remove_all(root, ignored);
}

}  // namespace

void testEmulators() {
  testPresets();
  testRomFiles();
  testResolveEntry();
  testBuildLaunch();
  testCores();
  testRunWithEmulator();
  testListFolderNames();
}
