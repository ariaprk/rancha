#include "rancha/rom_thumbnails.h"

#include <array>
#include <cstdio>
#include <utility>

namespace rancha {

namespace {

struct SystemRepos {
  std::string_view id;
  std::array<std::string_view, 2> repos;  // "" = unused
};

// RetroArch system ids (retroarch_systems.cpp) -> libretro-thumbnails repo names. Arcade, Naomi and Switch have no
// entry: arcade thumbnails are named by romset, and there is no Switch repo.
constexpr SystemRepos kRepos[] = {
    {"nes", {"Nintendo_-_Nintendo_Entertainment_System", ""}},
    {"snes", {"Nintendo_-_Super_Nintendo_Entertainment_System", ""}},
    {"n64", {"Nintendo_-_Nintendo_64", ""}},
    {"gamecube", {"Nintendo_-_GameCube", ""}},
    {"wii", {"Nintendo_-_Wii", ""}},
    {"wiiu", {"Nintendo_-_Wii_U", ""}},
    {"gb", {"Nintendo_-_Game_Boy", ""}},
    {"gbc", {"Nintendo_-_Game_Boy_Color", ""}},
    {"gba", {"Nintendo_-_Game_Boy_Advance", ""}},
    {"nds", {"Nintendo_-_Nintendo_DS", ""}},
    {"virtualboy", {"Nintendo_-_Virtual_Boy", ""}},
    {"pokemini", {"Nintendo_-_Pokemon_Mini", ""}},
    {"psx", {"Sony_-_PlayStation", ""}},
    {"ps2", {"Sony_-_PlayStation_2", ""}},
    {"ps3", {"Sony_-_PlayStation_3", ""}},
    {"psp", {"Sony_-_PlayStation_Portable", ""}},
    {"sg1000", {"Sega_-_SG-1000", ""}},
    {"sms", {"Sega_-_Master_System_-_Mark_III", ""}},
    {"genesis", {"Sega_-_Mega_Drive_-_Genesis", ""}},
    {"gamegear", {"Sega_-_Game_Gear", ""}},
    {"segacd", {"Sega_-_Mega-CD_-_Sega_CD", ""}},
    {"32x", {"Sega_-_32X", ""}},
    {"saturn", {"Sega_-_Saturn", ""}},
    {"dreamcast", {"Sega_-_Dreamcast", ""}},
    {"pce", {"NEC_-_PC_Engine_-_TurboGrafx_16", "NEC_-_PC_Engine_SuperGrafx"}},
    {"pcecd", {"NEC_-_PC_Engine_CD_-_TurboGrafx-CD", ""}},
    {"pcfx", {"NEC_-_PC-FX", ""}},
    {"neogeocd", {"SNK_-_Neo_Geo_CD", ""}},
    {"ngp", {"SNK_-_Neo_Geo_Pocket_Color", "SNK_-_Neo_Geo_Pocket"}},
    {"atari2600", {"Atari_-_2600", ""}},
    {"atari5200", {"Atari_-_5200", ""}},
    {"atari7800", {"Atari_-_7800", ""}},
    {"atari800", {"Atari_-_8-bit_Family", ""}},
    {"lynx", {"Atari_-_Lynx", ""}},
    {"jaguar", {"Atari_-_Jaguar", "Atari_-_Jaguar_CD"}},
    {"atarist", {"Atari_-_ST", ""}},
    {"wonderswan", {"Bandai_-_WonderSwan_Color", "Bandai_-_WonderSwan"}},
    {"3do", {"The_3DO_Company_-_3DO", ""}},
    {"cdi", {"Philips_-_CD-i", ""}},
    {"odyssey2", {"Magnavox_-_Odyssey2", ""}},
    {"coleco", {"Coleco_-_ColecoVision", ""}},
    {"intellivision", {"Mattel_-_Intellivision", ""}},
    {"vectrex", {"GCE_-_Vectrex", ""}},
    {"msx", {"Microsoft_-_MSX", "Microsoft_-_MSX2"}},
    {"zxspectrum", {"Sinclair_-_ZX_Spectrum", ""}},
    {"amstradcpc", {"Amstrad_-_CPC", ""}},
    {"c64", {"Commodore_-_64", ""}},
    {"amiga", {"Commodore_-_Amiga", ""}},
    {"x68000", {"Sharp_-_X68000", ""}},
};

// Percent-encodes everything but unreserved URL characters (UTF-8 bytes included).
std::string encodePathPart(std::string_view text) {
  std::string out;
  for (const char c : text) {
    const auto u = static_cast<unsigned char>(c);
    if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u == '-' || u == '.' ||
        u == '_' || u == '~') {
      out += c;
    } else {
      char buf[4];
      std::snprintf(buf, sizeof buf, "%%%02X", u);
      out += buf;
    }
  }
  return out;
}

std::string trim(std::string s) {
  const auto first = s.find_first_not_of(' ');
  if (first == std::string::npos) return {};
  const auto last = s.find_last_not_of(' ');
  return s.substr(first, last - first + 1);
}

// "Game (USA) [b] [!]" -> "Game (USA)"; a "[" without "]" is kept as it is.
std::string withoutTags(std::string_view name) {
  std::string out;
  std::size_t i = 0;
  while (i < name.size()) {
    if (name[i] == '[') {
      const auto close = name.find(']', i);
      if (close == std::string_view::npos) {
        out.append(name.substr(i));
        break;
      }
      i = close + 1;
      continue;
    }
    out += name[i++];
  }
  // Two spaces left where a tag was in the middle become one.
  std::string squeezed;
  for (const char c : out)
    if (!(c == ' ' && !squeezed.empty() && squeezed.back() == ' ')) squeezed += c;
  return trim(std::move(squeezed));
}

}  // namespace

std::vector<std::string> romThumbRepos(std::string_view systemId) {
  for (const auto& s : kRepos) {
    if (s.id != systemId) continue;
    std::vector<std::string> out;
    for (const auto r : s.repos)
      if (!r.empty()) out.emplace_back(r);
    return out;
  }
  return {};
}

std::string romThumbGameName(std::string_view romPath) {
  const auto slash = romPath.find_last_of("/\\");
  std::string_view file = slash == std::string_view::npos ? romPath : romPath.substr(slash + 1);
  const auto dot = file.rfind('.');
  if (dot != std::string_view::npos && dot > 0) file = file.substr(0, dot);
  return trim(std::string(file));
}

std::string romThumbFileName(std::string_view gameName) {
  std::string out(gameName);
  for (char& c : out)
    if (c == '&' || c == '*' || c == '/' || c == ':' || c == '`' || c == '<' || c == '>' || c == '?' || c == '\\' ||
        c == '|')
      c = '_';
  return out;
}

const char* romThumbFolder(RomThumbKind kind) {
  switch (kind) {
    case RomThumbKind::Boxart: return "Named_Boxarts";
    case RomThumbKind::Title: return "Named_Titles";
    case RomThumbKind::Snap: return "Named_Snaps";
  }
  return "Named_Boxarts";
}

const char* romThumbKindId(RomThumbKind kind) {
  switch (kind) {
    case RomThumbKind::Boxart: return "boxart";
    case RomThumbKind::Title: return "title";
    case RomThumbKind::Snap: return "snap";
  }
  return "boxart";
}

std::vector<RomThumb> romThumbCandidates(std::string_view systemId, std::string_view romPath) {
  std::vector<RomThumb> out;
  const auto repos = romThumbRepos(systemId);
  const std::string exact = romThumbGameName(romPath);
  if (repos.empty() || exact.empty()) return out;
  std::vector<std::string> names{exact};
  const std::string plain = withoutTags(exact);
  if (!plain.empty() && plain != exact) names.push_back(plain);
  for (const auto kind : {RomThumbKind::Boxart, RomThumbKind::Title, RomThumbKind::Snap})
    for (const auto& repo : repos)
      for (const auto& name : names)
        out.push_back({kind, repo, name,
                       std::string("https://") + kRomThumbHost + "/libretro-thumbnails/" + repo + "/master/" +
                           romThumbFolder(kind) + "/" + encodePathPart(romThumbFileName(name)) + ".png"});
  return out;
}

}  // namespace rancha
