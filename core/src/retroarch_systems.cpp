#include "rancha/retroarch_systems.h"

#include <algorithm>

namespace rancha {

const std::vector<RetroArchSystem>& retroArchSystems() {
  // cores: the first one is what Rancha downloads; the others are used when the first is not on the
  // buildbot for this platform. emulators: presets from emulators.h that play the console on their own.
  static const std::vector<RetroArchSystem> systems = {
      // Nintendo
      {"nes", "Nintendo Entertainment System (NES)", "Nintendo", {"mesen", "nestopia"}, {}},
      {"snes", "Super Nintendo (SNES)", "Nintendo", {"snes9x", "bsnes"}, {}},
      {"n64", "Nintendo 64", "Nintendo", {"mupen64plus_next"}, {}},
      {"gamecube", "GameCube", "Nintendo", {}, {"dolphin"}},
      {"wii", "Wii", "Nintendo", {}, {"dolphin"}},
      {"wiiu", "Wii U", "Nintendo", {}, {"cemu"}},
      {"switch", "Switch", "Nintendo", {}, {"ryujinx"}},
      {"3ds", "Nintendo 3DS", "Nintendo", {}, {"azahar"}},
      {"gb", "Game Boy", "Nintendo", {"gambatte", "sameboy"}, {"mgba"}},
      {"gbc", "Game Boy Color", "Nintendo", {"gambatte", "sameboy"}, {"mgba"}},
      {"gba", "Game Boy Advance", "Nintendo", {"mgba"}, {"mgba"}},
      {"nds", "Nintendo DS", "Nintendo", {"melondsds", "melonds", "desmume"}, {"melonds"}},
      {"virtualboy", "Virtual Boy", "Nintendo", {"mednafen_vb"}, {}},
      {"pokemini", "Pokémon Mini", "Nintendo", {"pokemini"}, {}},
      // Sony
      {"psx", "PlayStation", "Sony", {"swanstation", "pcsx_rearmed", "mednafen_psx_hw"}, {"duckstation"}},
      {"ps2", "PlayStation 2", "Sony", {}, {"pcsx2"}},
      {"ps3", "PlayStation 3", "Sony", {}, {"rpcs3"}},
      {"psp", "PlayStation Portable", "Sony", {"ppsspp"}, {"ppsspp"}},
      {"vita", "PlayStation Vita", "Sony", {}, {"vita3k"}},
      // Sega
      {"sg1000", "SG-1000", "Sega", {"genesis_plus_gx"}, {}},
      {"sms", "Master System", "Sega", {"genesis_plus_gx", "picodrive"}, {}},
      {"genesis", "Genesis / Mega Drive", "Sega", {"genesis_plus_gx", "picodrive"}, {}},
      {"gamegear", "Game Gear", "Sega", {"genesis_plus_gx", "picodrive"}, {}},
      {"segacd", "Sega CD / Mega-CD", "Sega", {"genesis_plus_gx", "picodrive"}, {}},
      {"32x", "32X", "Sega", {"picodrive"}, {}},
      {"saturn", "Saturn", "Sega", {"mednafen_saturn", "yabasanshiro"}, {}},
      {"dreamcast", "Dreamcast", "Sega", {"flycast"}, {"flycast"}},
      // NEC
      {"pce", "PC Engine / TurboGrafx-16", "NEC", {"mednafen_pce_fast", "mednafen_pce"}, {}},
      {"pcecd", "PC Engine CD / TurboGrafx-CD", "NEC", {"mednafen_pce_fast", "mednafen_pce"}, {}},
      {"pcfx", "PC-FX", "NEC", {"mednafen_pcfx"}, {}},
      // SNK
      {"neogeocd", "Neo Geo CD", "SNK", {"neocd", "fbneo"}, {}},
      {"ngp", "Neo Geo Pocket / Color", "SNK", {"mednafen_ngp"}, {}},
      // Atari
      {"atari2600", "Atari 2600", "Atari", {"stella"}, {}},
      {"atari5200", "Atari 5200", "Atari", {"a5200", "atari800"}, {}},
      {"atari7800", "Atari 7800", "Atari", {"prosystem"}, {}},
      {"atari800", "Atari 800 / XL / XE", "Atari", {"atari800"}, {}},
      {"lynx", "Atari Lynx", "Atari", {"handy", "mednafen_lynx"}, {}},
      {"jaguar", "Atari Jaguar", "Atari", {"virtualjaguar"}, {}},
      {"atarist", "Atari ST", "Atari", {"hatari"}, {}},
      // Arcade
      {"arcade", "Arcade (FinalBurn Neo)", "Arcade", {"fbneo", "mame"}, {}},
      {"naomi", "Sega NAOMI", "Arcade", {"flycast"}, {}},
      // Others
      {"xbox", "Xbox", "Microsoft", {}, {"xemu"}},
      {"wonderswan", "WonderSwan / Color", "Bandai", {"mednafen_wswan"}, {}},
      {"3do", "3DO", "Panasonic", {"opera"}, {}},
      {"cdi", "CD-i", "Philips", {"same_cdi"}, {}},
      {"odyssey2", "Odyssey² / Videopac", "Philips", {"o2em"}, {}},
      {"coleco", "ColecoVision", "Coleco", {"gearcoleco", "bluemsx"}, {}},
      {"intellivision", "Intellivision", "Mattel", {"freeintv"}, {}},
      {"vectrex", "Vectrex", "GCE", {"vecx"}, {}},
      {"msx", "MSX", "Computers", {"bluemsx"}, {}},
      {"zxspectrum", "ZX Spectrum", "Computers", {"fuse"}, {}},
      {"amstradcpc", "Amstrad CPC", "Computers", {"cap32"}, {}},
      {"c64", "Commodore 64", "Computers", {"vice_x64sc"}, {}},
      {"amiga", "Amiga", "Computers", {"puae"}, {}},
      {"x68000", "Sharp X68000", "Computers", {"px68k"}, {}},
  };
  return systems;
}

const RetroArchSystem* findRetroArchSystem(std::string_view id) {
  const auto& all = retroArchSystems();
  const auto it = std::find_if(all.begin(), all.end(), [&](const RetroArchSystem& s) { return s.id == id; });
  return it == all.end() ? nullptr : &*it;
}

std::string recommendedCoreFor(std::string_view systemId) {
  const RetroArchSystem* system = findRetroArchSystem(systemId);
  return system && !system->cores.empty() ? system->cores.front() : std::string();
}

std::vector<std::string> systemsOfCore(std::string_view core) {
  std::vector<std::string> out;
  for (const RetroArchSystem& s : retroArchSystems()) {
    if (std::find(s.cores.begin(), s.cores.end(), core) != s.cores.end()) out.push_back(s.id);
  }
  return out;
}

}  // namespace rancha
