#include "rancha/bios.h"

#include <algorithm>
#include <cctype>

namespace rancha {

namespace {

bool sameNameNoCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return true;
}

}  // namespace

const std::vector<BiosSpec>& biosSpecs() {
  // Only the file names emulators look for. Rancha never downloads these: the user adds their own copies.
  static const std::vector<BiosSpec> specs = {
      {"nes", BiosRule::Optional, {{"disksys.rom", "JP"}}},
      {"gba", BiosRule::Optional, {{"gba_bios.bin", ""}}},
      {"nds", BiosRule::Optional, {{"bios7.bin", ""}, {"bios9.bin", ""}, {"firmware.bin", ""}}},
      {"segacd", BiosRule::AnyOf, {{"bios_CD_U.bin", "US"}, {"bios_CD_E.bin", "EU"}, {"bios_CD_J.bin", "JP"}}},
      {"psx",
       BiosRule::AnyOf,
       {{"scph5501.bin", "US"}, {"scph1001.bin", "US"}, {"scph101.bin", "US"}, {"scph5502.bin", "EU"},
        {"scph5500.bin", "JP"}}},
      {"saturn", BiosRule::AnyOf, {{"mpr-17933.bin", "US/EU"}, {"sega_101.bin", "JP"}}},
      {"pcecd", BiosRule::AnyOf, {{"syscard3.pce", ""}}},
      {"pcfx", BiosRule::AnyOf, {{"pcfx.rom", "JP"}}},
      {"3do", BiosRule::Optional, {{"panafz10.bin", ""}, {"panafz1.bin", ""}, {"goldstar.bin", ""}}},
      {"cdi", BiosRule::AnyOf, {{"cdimono1.zip", ""}}},
      {"neogeocd",
       BiosRule::AnyOf,
       {{"neocd_z.rom", ""}, {"neocd_sz.rom", ""}, {"neocd_f.rom", ""}, {"neocd.bin", ""}, {"uni-bioscd.rom", ""}}},
      {"naomi", BiosRule::AnyOf, {{"naomi.zip", ""}, {"naomi2.zip", ""}, {"awbios.zip", ""}}},
      {"atari5200", BiosRule::Optional, {{"5200.rom", ""}}},
      {"atari800",
       BiosRule::Optional,
       {{"ATARIXL.ROM", ""}, {"ATARIOSB.ROM", "US"}, {"ATARIOSA.ROM", "EU"}, {"ATARIBAS.ROM", ""}}},
      {"atarist", BiosRule::Optional, {{"tos.img", ""}}},
      {"amiga", BiosRule::Optional, {{"kick34005.A500", ""}, {"kick40063.A600", ""}, {"kick40068.A1200", ""}}},
      {"x68000", BiosRule::All, {{"iplrom.dat", ""}, {"cgrom.dat", ""}}},
      {"intellivision", BiosRule::All, {{"exec.bin", ""}, {"grom.bin", ""}}},
      {"odyssey2", BiosRule::AnyOf, {{"o2rom.bin", "US"}, {"c52.bin", "FR"}, {"g7400.bin", "EU"}, {"jopac.bin", "FR"}}},
      {"pokemini", BiosRule::Optional, {{"bios.min", ""}}},
  };
  return specs;
}

const BiosSpec* findBiosSpec(std::string_view system) {
  for (const auto& spec : biosSpecs()) {
    if (spec.system == system) return &spec;
  }
  return nullptr;
}

BiosStatus biosStatus(std::string_view system, const std::string& folder, const ListFolder& list) {
  BiosStatus status;
  const BiosSpec* spec = findBiosSpec(system);
  if (!spec) return status;

  std::vector<std::string> names;
  if (list) {
    if (auto listed = list(folder)) names = std::move(*listed);
  }
  for (const auto& file : spec->files) {
    const bool there = std::any_of(names.begin(), names.end(),
                                   [&](const std::string& name) { return sameNameNoCase(name, file.name); });
    (there ? status.found : status.missing).push_back(file.name);
  }

  switch (spec->rule) {
    case BiosRule::Optional:
      status.state = status.missing.empty() ? BiosState::Ready : BiosState::Partial;
      break;
    case BiosRule::AnyOf:
      status.state = status.found.empty() ? BiosState::Missing : BiosState::Ready;
      break;
    case BiosRule::All:
      status.state = status.missing.empty() ? BiosState::Ready : BiosState::Missing;
      break;
  }
  return status;
}

std::string biosTargetName(std::string_view system, std::string_view fileName) {
  const BiosSpec* spec = findBiosSpec(system);
  if (!spec) return {};
  for (const auto& file : spec->files) {
    if (sameNameNoCase(file.name, fileName)) return file.name;
  }
  return {};
}

}  // namespace rancha
