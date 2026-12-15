#pragma once

// "Why didn't the game start?" (R10): reads the log of the last start, the DLLs the .exe imports and the files next
// to it, and returns fixes, most likely first. Plain text in, plain data out, so it is the same on every platform and
// is tested with sample text; the app reads the files and applies the fixes.

#include <cstdint>
#include <string>
#include <vector>

namespace rancha {

// The DLL names (lower case, for example "d3dx9_43.dll") in the import table of a Windows .exe or .dll. Works for
// 32- and 64-bit files; anything that is not a valid PE file, or points outside the data, gives an empty list.
std::vector<std::string> peImportedDlls(const std::vector<std::uint8_t>& file);

// The winetricks verb that installs a DLL ("d3dx9_43.dll" -> "d3dx9", "msvcp140.dll" -> "vcrun2022"); "" when
// winetricks has no verb for it (or Wine's own copy is the right one, like kernel32.dll).
std::string winetricksVerbForDll(const std::string& dll);

// The anti-cheat named by the files and folders next to the game ("EasyAntiCheat", "BattlEye", ...); "" when none.
// Names are the bare file/folder names, any case.
std::string antiCheatFromFiles(const std::vector<std::string>& names);

struct LaunchFix {
  enum class Kind {
    Winetricks,   // install `value` (a winetricks verb) in the game's prefix
    Env,          // add the variable `value` ("NAME=value") to the game's options
    WrapperOff,   // turn off the wrapper `value` ("gamescope", "mangohud", "gamemode") for this game
    Info          // nothing to apply; the text says what to do
  };
  Kind kind = Kind::Info;
  std::string value;
  std::string title;   // one line, for example "Install d3dx9"
  std::string detail;  // why, with the log line or DLL that showed it
  int score = 0;       // higher = more likely; the list is sorted by it
};

struct DiagnosisInput {
  std::string log;                         // the game's log ("" when there is none)
  std::vector<std::string> importedDlls;   // from peImportedDlls
  std::vector<std::string> gameFiles;      // the file/folder names next to the .exe
  bool proton = false;                     // a Proton build (else Wine)
  bool gamescope = false, mangohud = false, gamemode = false;  // the wrappers this start used
};

// The fixes, most likely first, without two fixes with the same kind and value. At most 12.
std::vector<LaunchFix> diagnoseLaunch(const DiagnosisInput& input);

}  // namespace rancha
