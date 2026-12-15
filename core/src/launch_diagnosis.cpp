#include "rancha/launch_diagnosis.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>
#include <utility>

namespace rancha {
namespace {

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

std::string trimmed(const std::string& text, std::size_t max = 160) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  std::string out = text.substr(begin, std::min(end - begin, max));
  if (end - begin > max) out += "...";
  return out;
}

// ---- PE reading, every read checked against the size of the data

struct Bytes {
  const std::vector<std::uint8_t>& data;
  bool u16(std::size_t at, std::uint32_t& out) const {
    if (at > data.size() || data.size() - at < 2) return false;
    out = data[at] | (data[at + 1] << 8);
    return true;
  }
  bool u32(std::size_t at, std::uint32_t& out) const {
    if (at > data.size() || data.size() - at < 4) return false;
    out = static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
          (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
    return true;
  }
};

struct Section {
  std::uint32_t address = 0, size = 0, rawSize = 0, rawOffset = 0;
};

// The file offset of an RVA; false when no section holds it.
bool fileOffset(const std::vector<Section>& sections, std::uint32_t rva, std::size_t fileSize, std::size_t& out) {
  for (const Section& section : sections) {
    const std::uint64_t span = std::max(section.size, section.rawSize);
    if (rva < section.address || rva - section.address >= span) continue;
    const std::uint64_t offset = static_cast<std::uint64_t>(rva - section.address) + section.rawOffset;
    if (rva - section.address >= section.rawSize || offset >= fileSize) return false;  // not in the file
    out = static_cast<std::size_t>(offset);
    return true;
  }
  return false;
}

// A DLL name: printable ASCII ending in a NUL within 256 bytes; "" otherwise.
std::string dllName(const std::vector<std::uint8_t>& data, std::size_t at) {
  std::string name;
  for (std::size_t i = at; i < data.size() && i < at + 256; ++i) {
    const std::uint8_t c = data[i];
    if (c == 0) return lower(name);
    if (c < 0x20 || c > 0x7e) return {};
    name += static_cast<char>(c);
  }
  return {};
}

// ---- diagnosis helpers

void add(std::vector<LaunchFix>& fixes, LaunchFix::Kind kind, std::string value, std::string title, std::string detail,
         int score) {
  LaunchFix fix;
  fix.kind = kind;
  fix.value = std::move(value);
  fix.title = std::move(title);
  fix.detail = std::move(detail);
  fix.score = score;
  fixes.push_back(std::move(fix));
}

// "err:module:import_dll Library MSVCP140.dll (which is needed by ...) not found" -> "msvcp140.dll".
std::string missingDll(const std::string& lowerLine) {
  const std::size_t at = lowerLine.find("library ");
  if (at == std::string::npos || !has(lowerLine, "not found")) return {};
  const std::size_t begin = at + 8;
  std::size_t end = begin;
  while (end < lowerLine.size() && !std::isspace(static_cast<unsigned char>(lowerLine[end]))) ++end;
  const std::string name = lowerLine.substr(begin, end - begin);
  return name.size() > 4 && name.compare(name.size() - 4, 4, ".dll") == 0 ? name : std::string();
}

// "unimplemented function msvcp140.dll.?_Xbad@std" -> "msvcp140.dll".
std::string unimplementedDll(const std::string& lowerLine) {
  const std::size_t at = lowerLine.find("unimplemented function ");
  if (at == std::string::npos) return {};
  const std::size_t begin = at + 23;
  const std::size_t dll = lowerLine.find(".dll", begin);
  if (dll == std::string::npos || dll - begin > 64) return {};
  return lowerLine.substr(begin, dll + 4 - begin);
}

}  // namespace

std::vector<std::string> peImportedDlls(const std::vector<std::uint8_t>& file) {
  const Bytes bytes{file};
  std::uint32_t value = 0;
  if (file.size() < 64 || file[0] != 'M' || file[1] != 'Z') return {};
  std::uint32_t pe = 0;
  if (!bytes.u32(0x3c, pe) || pe > file.size() || file.size() - pe < 24) return {};
  if (file[pe] != 'P' || file[pe + 1] != 'E' || file[pe + 2] != 0 || file[pe + 3] != 0) return {};
  std::uint32_t sectionCount = 0, optionalSize = 0, magic = 0;
  if (!bytes.u16(pe + 6, sectionCount) || !bytes.u16(pe + 20, optionalSize)) return {};
  const std::size_t optional = pe + 24;
  if (!bytes.u16(optional, magic)) return {};
  std::size_t directories = 0, countAt = 0;
  if (magic == 0x10b) {
    countAt = optional + 92;
    directories = optional + 96;
  } else if (magic == 0x20b) {
    countAt = optional + 108;
    directories = optional + 112;
  } else {
    return {};
  }
  std::uint32_t directoryCount = 0, importRva = 0;
  if (!bytes.u32(countAt, directoryCount) || directoryCount < 2) return {};
  if (directories + 16 > optional + optionalSize || !bytes.u32(directories + 8, importRva) || importRva == 0) return {};

  std::vector<Section> sections;
  const std::size_t table = optional + optionalSize;
  for (std::uint32_t i = 0; i < sectionCount && i < 96; ++i) {
    const std::size_t at = table + static_cast<std::size_t>(i) * 40;
    Section section;
    if (!bytes.u32(at + 8, section.size) || !bytes.u32(at + 12, section.address) ||
        !bytes.u32(at + 16, section.rawSize) || !bytes.u32(at + 20, section.rawOffset))
      return {};
    sections.push_back(section);
  }

  std::size_t descriptor = 0;
  if (!fileOffset(sections, importRva, file.size(), descriptor)) return {};
  std::vector<std::string> dlls;
  for (int i = 0; i < 1024; ++i, descriptor += 20) {
    std::uint32_t lookup = 0, nameRva = 0, thunk = 0;
    if (!bytes.u32(descriptor, lookup) || !bytes.u32(descriptor + 12, nameRva) || !bytes.u32(descriptor + 16, thunk))
      break;
    if (lookup == 0 && nameRva == 0 && thunk == 0) break;  // the end of the table
    std::size_t nameAt = 0;
    if (nameRva == 0 || !fileOffset(sections, nameRva, file.size(), nameAt)) continue;
    const std::string name = dllName(file, nameAt);
    if (!name.empty() && std::find(dlls.begin(), dlls.end(), name) == dlls.end()) dlls.push_back(name);
  }
  (void)value;
  return dlls;
}

std::string winetricksVerbForDll(const std::string& dllIn) {
  const std::string dll = lower(dllIn);
  const auto starts = [&](const char* prefix) { return dll.rfind(prefix, 0) == 0; };
  if (starts("d3dx9_")) return "d3dx9";
  if (starts("d3dx10")) return "d3dx10";
  if (starts("d3dx11_")) return "d3dx11_43";
  if (dll == "d3dcompiler_43.dll") return "d3dcompiler_43";
  if (dll == "d3dcompiler_47.dll") return "d3dcompiler_47";
  if (starts("xaudio2_") || starts("x3daudio1_") || starts("xapofx1_") || dll == "xactengine3_7.dll") return "xact";
  if (starts("msvcp140") || starts("vcruntime140") || dll == "concrt140.dll" || dll == "vcomp140.dll" ||
      dll == "ucrtbase.dll")
    return "vcrun2022";
  if (dll == "msvcp120.dll" || dll == "msvcr120.dll" || dll == "vcomp120.dll") return "vcrun2013";
  if (dll == "msvcp110.dll" || dll == "msvcr110.dll" || dll == "vcomp110.dll") return "vcrun2012";
  if (dll == "msvcp100.dll" || dll == "msvcr100.dll" || dll == "vcomp100.dll") return "vcrun2010";
  if (dll == "msvcp90.dll" || dll == "msvcr90.dll") return "vcrun2008";
  if (dll == "msvcp80.dll" || dll == "msvcr80.dll") return "vcrun2005";
  if (dll == "msvcp71.dll" || dll == "msvcr71.dll") return "vcrun2003";
  if (starts("physxloader") || starts("physxcore") || starts("physxcudart") || starts("physx3")) return "physx";
  return {};
}

std::string antiCheatFromFiles(const std::vector<std::string>& names) {
  for (const std::string& raw : names) {
    const std::string name = lower(raw);
    if (has(name, "easyanticheat")) return "EasyAntiCheat";
    if (has(name, "battleye") || name == "beclient.dll" || name == "beclient_x64.dll") return "BattlEye";
    if (has(name, "vanguard") || name == "vgc.exe") return "Riot Vanguard";
    if (has(name, "xigncode")) return "XIGNCODE3";
    if (has(name, "nprotect") || has(name, "gameguard")) return "nProtect GameGuard";
    if (has(name, "equ8")) return "EQU8";
    if (name == "mhyprot2.sys" || name == "mhyprot3.sys") return "mhyprot";
  }
  return {};
}

std::vector<LaunchFix> diagnoseLaunch(const DiagnosisInput& input) {
  using Kind = LaunchFix::Kind;
  std::vector<LaunchFix> fixes;

  // The end of a very big log is where the failure is.
  const std::size_t keep = 4u << 20;
  const std::string log = input.log.size() > keep ? input.log.substr(input.log.size() - keep) : input.log;
  std::set<std::string> missing;  // DLLs the log says are missing

  std::istringstream in(log);
  std::string line;
  bool vulkanShown = false;
  while (std::getline(in, line)) {
    const std::string l = lower(line);
    if (const std::string dll = missingDll(l); !dll.empty() && missing.insert(dll).second) {
      const std::string verb = winetricksVerbForDll(dll);
      if (!verb.empty())
        add(fixes, Kind::Winetricks, verb, "Install " + verb, "The game needs " + dll + ": " + trimmed(line), 90);
      else if (dll == "mscoree.dll")
        add(fixes, Kind::Info, "dotnet", "Install Wine Mono or .NET",
            "The game is a .NET program and the prefix has no .NET: " + trimmed(line), 60);
      else
        add(fixes, Kind::Info, "dll:" + dll, dll + " is missing",
            "Wine has no " + dll + "; copy it from the game's own redistributables folder: " + trimmed(line), 50);
    }
    if (const std::string dll = unimplementedDll(l); !dll.empty()) {
      const std::string verb = winetricksVerbForDll(dll);
      if (!verb.empty())
        add(fixes, Kind::Winetricks, verb, "Install " + verb, "Wine's " + dll + " is not complete: " + trimmed(line), 75);
      else
        add(fixes, Kind::Info, "unimplemented:" + dll, "Wine's " + dll + " is not complete",
            "A newer Wine or Proton (for example GE-Proton) may have it: " + trimmed(line), 40);
    }
    if (!vulkanShown && (has(l, "vk_error_incompatible_driver") || has(l, "dxvk: no adapters found") ||
                         has(l, "failed to create vulkan instance") || has(l, "vkcreateinstance failed") ||
                         has(l, "failed to load vulkan"))) {
      vulkanShown = true;
      add(fixes, Kind::Info, "vulkan", "Vulkan does not work",
          "Install your GPU's Vulkan driver, the 32-bit one too (Mesa's RADV/ANV, or the NVIDIA driver): " +
              trimmed(line),
          85);
      if (input.proton)
        add(fixes, Kind::Env, "PROTON_USE_WINED3D=1", "Use OpenGL instead of Vulkan",
            "Slower, but works without Vulkan.", 45);
    }
    if (has(l, "too many open files") || (has(l, "esync") && (has(l, "fail") || has(l, "error")))) {
      if (input.proton)
        add(fixes, Kind::Env, "PROTON_NO_ESYNC=1", "Turn off esync", "Esync failed: " + trimmed(line), 60);
      else
        add(fixes, Kind::Env, "WINEESYNC=0", "Turn off esync", "Esync failed: " + trimmed(line), 60);
    }
    if (input.proton && has(l, "fsync") && (has(l, "fail") || has(l, "error")))
      add(fixes, Kind::Env, "PROTON_NO_FSYNC=1", "Turn off fsync", "Fsync failed: " + trimmed(line), 60);
    if (input.gamescope && has(l, "gamescope") && (has(l, "error") || has(l, "failed")))
      add(fixes, Kind::WrapperOff, "gamescope", "Start without gamescope", "gamescope failed: " + trimmed(line), 70);
    if (input.mangohud && has(l, "mangohud") && (has(l, "error") || has(l, "failed") || has(l, "cannot be preloaded")))
      add(fixes, Kind::WrapperOff, "mangohud", "Start without MangoHud", "MangoHud failed: " + trimmed(line), 35);
    if (input.gamemode && has(l, "gamemode") && (has(l, "error") || has(l, "failed")))
      add(fixes, Kind::WrapperOff, "gamemode", "Start without GameMode", "GameMode failed: " + trimmed(line), 35);
    if (has(l, "steamapi_init") && (has(l, "fail") || has(l, "false")))
      add(fixes, Kind::Info, "steam", "The game wants Steam",
          "Start Steam first, or start the game from Steam: " + trimmed(line), 40);
    if (has(l, "could not load kernel32.dll") || has(l, "wine: could not load ntdll") ||
        has(l, "wineserver: version mismatch") || has(l, "version mismatch"))
      add(fixes, Kind::Info, "prefix", "The prefix does not fit this Wine",
          "It was made by another Wine version; give the game a new prefix: " + trimmed(line), 55);
    if (has(l, "unhandled page fault") || has(l, "unhandled exception"))
      add(fixes, Kind::Info, "crash", "The game crashed",
          "Try another Proton or Wine version, or look up the game on ProtonDB: " + trimmed(line), 25);
  }

  if (const std::string antiCheat = antiCheatFromFiles(input.gameFiles); !antiCheat.empty())
    add(fixes, Kind::Info, "anticheat", antiCheat + " found",
        "Games with " + antiCheat + " often refuse to start (or to play online) on Linux unless the developer turned "
        "on its Proton support.",
        80);

  // DLLs the game imports that Wine's own copies may not cover well; only a hint when the log did not name them.
  for (const std::string& dll : input.importedDlls) {
    if (missing.count(lower(dll))) continue;
    const std::string verb = winetricksVerbForDll(dll);
    if (verb.empty()) continue;
    add(fixes, Kind::Winetricks, verb, "Install " + verb,
        "The game uses " + lower(dll) + "; Wine has its own copy, but if the game still does not start, the real one "
        "can help.",
        15);
  }

  if (input.log.empty())
    add(fixes, Kind::Info, "nolog", "No log yet", "Start the game once from Rancha, then look again.", 5);

  // Most likely first; one entry per kind and value (the first, which has the highest score after sorting).
  std::stable_sort(fixes.begin(), fixes.end(), [](const LaunchFix& a, const LaunchFix& b) { return a.score > b.score; });
  std::vector<LaunchFix> out;
  std::set<std::pair<int, std::string>> seen;
  for (LaunchFix& fix : fixes) {
    if (!seen.insert({static_cast<int>(fix.kind), fix.value}).second) continue;
    out.push_back(std::move(fix));
    if (out.size() == 12) break;
  }
  return out;
}

}  // namespace rancha
