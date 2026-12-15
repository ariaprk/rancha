// Tests for "why didn't the game start?" (core/src/launch_diagnosis.cpp): the PE import reader with a small
// hand-made .exe, the DLL -> winetricks verb table, the anti-cheat file names and the log rules.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/launch_diagnosis.h"

namespace {

void put16(std::vector<std::uint8_t>& data, std::size_t at, std::uint32_t value) {
  data[at] = value & 0xff;
  data[at + 1] = (value >> 8) & 0xff;
}

void put32(std::vector<std::uint8_t>& data, std::size_t at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) data[at + i] = (value >> (8 * i)) & 0xff;
}

void putText(std::vector<std::uint8_t>& data, std::size_t at, const char* text) {
  std::memcpy(data.data() + at, text, std::strlen(text) + 1);
}

// A 32-bit (magic 0x10b) or 64-bit (0x20b) PE with one section at RVA 0x1000 (file offset 0x200) whose import table
// names D3DX9_43.dll and KERNEL32.dll.
std::vector<std::uint8_t> smallExe(bool pe64) {
  std::vector<std::uint8_t> exe(0x400, 0);
  exe[0] = 'M';
  exe[1] = 'Z';
  const std::size_t pe = 0x40;
  put32(exe, 0x3c, pe);
  exe[pe] = 'P';
  exe[pe + 1] = 'E';
  put16(exe, pe + 6, 1);  // one section
  const std::uint32_t optionalSize = pe64 ? 0xF0 : 0xE0;
  put16(exe, pe + 20, optionalSize);
  const std::size_t optional = pe + 24;
  put16(exe, optional, pe64 ? 0x20b : 0x10b);
  const std::size_t countAt = optional + (pe64 ? 108 : 92);
  put32(exe, countAt, 16);
  put32(exe, countAt + 4 + 8, 0x1000);  // the import directory (entry 1)
  put32(exe, countAt + 4 + 12, 60);
  const std::size_t section = optional + optionalSize;
  put32(exe, section + 8, 0x200);    // virtual size
  put32(exe, section + 12, 0x1000);  // virtual address
  put32(exe, section + 16, 0x200);   // raw size
  put32(exe, section + 20, 0x200);   // raw offset
  // Two import descriptors and the empty one that ends the table.
  put32(exe, 0x200, 0x1100);
  put32(exe, 0x200 + 12, 0x1080);
  put32(exe, 0x200 + 16, 0x1100);
  put32(exe, 0x214, 0x1100);
  put32(exe, 0x214 + 12, 0x1090);
  put32(exe, 0x214 + 16, 0x1100);
  putText(exe, 0x280, "D3DX9_43.dll");
  putText(exe, 0x290, "KERNEL32.dll");
  return exe;
}

bool hasFix(const std::vector<rancha::LaunchFix>& fixes, rancha::LaunchFix::Kind kind, const std::string& value) {
  for (const auto& fix : fixes)
    if (fix.kind == kind && fix.value == value) return true;
  return false;
}

}  // namespace

void testLaunchDiagnosis() {
  using namespace rancha;
  using Kind = LaunchFix::Kind;

  // PE imports, 32- and 64-bit
  for (const bool pe64 : {false, true}) {
    const std::vector<std::string> dlls = peImportedDlls(smallExe(pe64));
    CHECK(dlls.size() == 2);
    CHECK(dlls.size() == 2 && dlls[0] == "d3dx9_43.dll");
    CHECK(dlls.size() == 2 && dlls[1] == "kernel32.dll");
  }
  // Broken files give nothing and never read outside the data
  CHECK(peImportedDlls({}).empty());
  CHECK(peImportedDlls(std::vector<std::uint8_t>(0x400, 0)).empty());
  {
    std::vector<std::uint8_t> exe = smallExe(false);
    put32(exe, 0x3c, 0xFFFFFFF0);  // the PE header points past the end
    CHECK(peImportedDlls(exe).empty());
  }
  {
    std::vector<std::uint8_t> exe = smallExe(false);
    put32(exe, 0x40 + 24 + 92 + 4 + 8, 0x9000);  // the import table is in no section
    CHECK(peImportedDlls(exe).empty());
  }
  {
    std::vector<std::uint8_t> exe = smallExe(true);
    exe.resize(0x285);  // the file ends inside the first name
    CHECK(peImportedDlls(exe).empty());
  }
  {
    std::vector<std::uint8_t> exe = smallExe(false);
    put32(exe, 0x200 + 12, 0x7FFFFFFF);  // one bad name is skipped, the other is kept
    const std::vector<std::string> dlls = peImportedDlls(exe);
    CHECK(dlls.size() == 1 && dlls[0] == "kernel32.dll");
  }

  // DLL -> winetricks verb
  CHECK(winetricksVerbForDll("D3DX9_43.dll") == "d3dx9");
  CHECK(winetricksVerbForDll("msvcp140.dll") == "vcrun2022");
  CHECK(winetricksVerbForDll("VCRUNTIME140_1.dll") == "vcrun2022");
  CHECK(winetricksVerbForDll("msvcr100.dll") == "vcrun2010");
  CHECK(winetricksVerbForDll("xaudio2_7.dll") == "xact");
  CHECK(winetricksVerbForDll("d3dcompiler_47.dll") == "d3dcompiler_47");
  CHECK(winetricksVerbForDll("kernel32.dll").empty());
  CHECK(winetricksVerbForDll("").empty());

  // Anti-cheat from the files next to the game
  CHECK(antiCheatFromFiles({"Game.exe", "EasyAntiCheat"}) == "EasyAntiCheat");
  CHECK(antiCheatFromFiles({"BEClient_x64.dll"}) == "BattlEye");
  CHECK(antiCheatFromFiles({"Game.exe", "data"}).empty());

  // The log: a missing DLL with a verb, one without, and Vulkan
  DiagnosisInput input;
  input.proton = true;
  input.log =
      "0024:err:module:import_dll Library MSVCP140.dll (which is needed by L\"C:\\\\game\\\\Game.exe\") not found\n"
      "0024:err:module:import_dll Library MSVCP140.dll (which is needed by L\"C:\\\\game\\\\x.dll\") not found\n"
      "0024:err:module:import_dll Library steam_api64.dll (which is needed by L\"Game.exe\") not found\n"
      "err:   DXVK: No adapters found. Please check your device filtering settings and Vulkan setup.\n";
  input.importedDlls = {"msvcp140.dll", "d3dx9_43.dll", "kernel32.dll"};
  std::vector<LaunchFix> fixes = diagnoseLaunch(input);
  CHECK(!fixes.empty() && fixes[0].kind == Kind::Winetricks && fixes[0].value == "vcrun2022");
  CHECK(hasFix(fixes, Kind::Info, "vulkan"));
  CHECK(hasFix(fixes, Kind::Env, "PROTON_USE_WINED3D=1"));
  CHECK(hasFix(fixes, Kind::Info, "dll:steam_api64.dll"));
  CHECK(hasFix(fixes, Kind::Winetricks, "d3dx9"));  // from the imports, as a hint
  int vcrun = 0;
  for (const auto& fix : fixes) vcrun += fix.kind == Kind::Winetricks && fix.value == "vcrun2022";
  CHECK(vcrun == 1);  // the same fix only once
  for (std::size_t i = 1; i < fixes.size(); ++i) CHECK(fixes[i - 1].score >= fixes[i].score);

  // Wine (not Proton): esync off is WINEESYNC=0; wrappers only when this start used them
  DiagnosisInput wine;
  wine.log = "eventfd: Too many open files\ngamescope: error: failed to create backend\n";
  fixes = diagnoseLaunch(wine);
  CHECK(hasFix(fixes, Kind::Env, "WINEESYNC=0"));
  CHECK(!hasFix(fixes, Kind::Env, "PROTON_NO_ESYNC=1"));
  CHECK(!hasFix(fixes, Kind::WrapperOff, "gamescope"));
  wine.gamescope = true;
  CHECK(hasFix(diagnoseLaunch(wine), Kind::WrapperOff, "gamescope"));

  // Anti-cheat and no log
  DiagnosisInput empty;
  empty.gameFiles = {"EasyAntiCheat_EOS_Setup.exe"};
  fixes = diagnoseLaunch(empty);
  CHECK(hasFix(fixes, Kind::Info, "anticheat"));
  CHECK(hasFix(fixes, Kind::Info, "nolog"));
  CHECK(!fixes.empty() && fixes[0].value == "anticheat");

  // Never more than 12
  DiagnosisInput many;
  for (int i = 0; i < 40; ++i) many.log += "Library lib" + std::to_string(i) + ".dll (x) not found\n";
  CHECK(diagnoseLaunch(many).size() == 12);
}
