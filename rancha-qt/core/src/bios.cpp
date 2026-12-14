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

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

const BiosFile* findFile(const BiosSpec& spec, std::string_view fileName) {
  for (const auto& file : spec.files) {
    if (sameNameNoCase(file.name, fileName)) return &file;
  }
  return nullptr;
}

bool md5Matches(const BiosFile& file, std::string_view md5) {
  if (file.md5.empty()) return true;  // nothing to check against
  const std::string wanted = lower(md5);
  return std::find(file.md5.begin(), file.md5.end(), wanted) != file.md5.end();
}

}  // namespace

const std::vector<BiosSpec>& biosSpecs() {
  // Only the file names emulators look for and the MD5 of known good copies. Rancha never downloads these:
  // the user adds their own copies.
  static const std::vector<BiosSpec> specs = {
      {"nes", BiosRule::Optional, {{"disksys.rom", "JP", {"ca30b50f880eb660a320674ed365ef7a"}}}},
      {"gba", BiosRule::Optional, {{"gba_bios.bin", "", {"a860e8c0b6d573d191e4ec7db1b1e4f6"}}}},
      {"nds",
       BiosRule::Optional,
       {{"bios7.bin", "", {"df692a80a5b1bc90728bc3dfc76cd948"}},
        {"bios9.bin", "", {"a392174eb3e572fed6447e956bde4b25"}},
        {"firmware.bin", "", {}}}},
      {"segacd",
       BiosRule::AnyOf,
       {{"bios_CD_U.bin", "US", {"2efd74e3232ff260e371b99f84024f7f"}},
        {"bios_CD_E.bin", "EU", {"e66fa1dc5820d254611fdcdba0662372"}},
        {"bios_CD_J.bin", "JP", {"278a9397d192149e84e820ac621a8edd"}}}},
      {"psx",
       BiosRule::AnyOf,
       {{"scph5501.bin", "US", {"490f666e1afb15b7362b406ed1cea246"}},
        {"scph1001.bin", "US", {"924e392ed05558ffdb115408c263dccf"}},
        {"scph101.bin", "US", {"6e3735ff4c7dc899ee98981385f6f3d0"}},
        {"scph5502.bin", "EU", {"32736f17079d0b2b7024407c39bd3050"}},
        {"scph5500.bin", "JP", {"8dd7d5296a650fac7319bce665a6a53c"}}}},
      {"saturn",
       BiosRule::AnyOf,
       {{"mpr-17933.bin", "US/EU", {"3240872c70984b6cbfda1586cab68dbe"}},
        {"sega_101.bin", "JP", {"85ec9ca47d8f6807718151cbcca8b964"}}}},
      {"pcecd", BiosRule::AnyOf, {{"syscard3.pce", "", {}}}},
      {"pcfx", BiosRule::AnyOf, {{"pcfx.rom", "JP", {"08e36edbea28a017f79f8d4f7ff9b6d7"}}}},
      {"3do",
       BiosRule::Optional,
       {{"panafz10.bin", "", {"51f2f43ae2f3508a14d9f56597e2d3ce"}},
        {"panafz1.bin", "", {"f47264dd47fe30f73ab3c010015c155b"}},
        {"goldstar.bin", "", {"8639fd5e549bd6238cfee79e3e749114"}}}},
      {"cdi", BiosRule::AnyOf, {{"cdimono1.zip", "", {}}}},
      {"neogeocd",
       BiosRule::AnyOf,
       {{"neocd_z.rom", "", {"11526d58d4c524daef7d5d677dc6b004"}},
        {"neocd_sz.rom", "", {"971ee8a36fb72da57aed01758f0a37f5"}},
        {"neocd_f.rom", "", {"8834880c33164ccbe6476b559f3e37de"}},
        {"neocd.bin", "", {"f39572af7584cb5b3f70ae8cc848aba2"}},
        {"uni-bioscd.rom", "", {"08ca8b2dba6662e8024f9e789711c6fc"}}}},
      {"naomi", BiosRule::AnyOf, {{"naomi.zip", "", {}}, {"naomi2.zip", "", {}}, {"awbios.zip", "", {}}}},
      {"atari5200", BiosRule::Optional, {{"5200.rom", "", {"281f20ea4320404ec820fb7ec0693b38"}}}},
      {"atari800",
       BiosRule::Optional,
       {{"ATARIXL.ROM", "", {"06daac977823773a3eea3422fd26a703"}},
        {"ATARIOSB.ROM", "US", {"4177f386a3bac989a981d3fe3388cb6c", "a3e8d617c95d08031fe1b20d541434b2"}},
        {"ATARIOSA.ROM", "EU", {"eb1f32f5d9f382db1bbfb8d7f9cb343a"}},
        {"ATARIBAS.ROM", "", {"0bac0c6a50104045d902df4503a4c30b"}}}},
      {"atarist",
       BiosRule::Optional,
       {{"tos.img",
         "",
         {"c1c57ce48e8ee4135885cee9e63a68a2", "b2a8570de2e850c5acf81cb80512d9f6", "736adb2dc835df4d323191fdc8926cc9",
          "036c5ae4f885cbf62c9bed651c6c58a8", "d0f682ee6237497004339fb02172638b", "c87a52c277f7952b41c639fc7bf0a43b",
          "c9093f27159e7d13ac0d1501a95e53d4", "e690bec90d902024beed549d22150755",
          "4a0d4f282c3f2a0196681adf88862dd4"}}}},
      {"amiga",
       BiosRule::Optional,
       {{"kick34005.A500", "", {"82a21c1890cae844b3df741f2762d48d"}},
        {"kick40063.A600", "", {"e40a5dfb3d017ba8779faba30cbd1c8e"}},
        {"kick40068.A1200", "", {"646773759326fbac3b2311fd8c8793ee"}}}},
      {"x68000",
       BiosRule::All,
       {{"iplrom.dat", "", {"7fd4caabac1d9169e289f0f7bbf71d8e"}},
        {"cgrom.dat", "", {"cb0a5cfcf7247a7eab74bb2716260269"}}}},
      {"intellivision",
       BiosRule::All,
       {{"exec.bin", "", {"62e761035cb657903761800f4437b8af"}},
        {"grom.bin", "", {"0cd5946c6473e42e8e4c2137785e427f"}}}},
      {"odyssey2",
       BiosRule::AnyOf,
       {{"o2rom.bin", "US", {"562d5ebf9e030a40d6fabfc2f33139fd"}},
        {"c52.bin", "FR", {"f1071cdb0b6b10dde94d3bc8a6146387"}},
        {"g7400.bin", "EU", {"c500ff71236068e0dc0d0603d265ae76"}},
        {"jopac.bin", "FR", {"279008e4a0db2dc5f1c048853b033828"}}}},
      {"pokemini", BiosRule::Optional, {{"bios.min", "", {"1e4fb124a3a886865acb574f388c803d"}}}},
  };
  return specs;
}

const BiosSpec* findBiosSpec(std::string_view system) {
  for (const auto& spec : biosSpecs()) {
    if (spec.system == system) return &spec;
  }
  return nullptr;
}

BiosStatus biosStatus(std::string_view system, const std::string& folder, const ListFolder& list,
                      const FileMd5& md5) {
  BiosStatus status;
  const BiosSpec* spec = findBiosSpec(system);
  if (!spec) return status;

  std::vector<std::string> names;
  if (list) {
    if (auto listed = list(folder)) names = std::move(*listed);
  }
  for (const auto& file : spec->files) {
    const auto there = std::find_if(names.begin(), names.end(),
                                    [&](const std::string& name) { return sameNameNoCase(name, file.name); });
    if (there == names.end()) {
      status.missing.push_back(file.name);
      continue;
    }
    const bool good = !md5 || file.md5.empty() || md5Matches(file, md5(folder + "/" + *there));
    (good ? status.found : status.bad).push_back(file.name);
  }

  const bool enough = spec->rule == BiosRule::AnyOf ? !(status.found.empty() && status.bad.empty())
                                                    : status.missing.empty();
  switch (spec->rule) {
    case BiosRule::Optional:
      status.state = !enough ? BiosState::Partial : status.bad.empty() ? BiosState::Ready : BiosState::Unverified;
      break;
    case BiosRule::AnyOf:
      // One good copy is enough; only bad copies may not play.
      status.state = !enough ? BiosState::Missing : !status.found.empty() ? BiosState::Ready : BiosState::Unverified;
      break;
    case BiosRule::All:
      status.state = !enough ? BiosState::Missing : status.bad.empty() ? BiosState::Ready : BiosState::Unverified;
      break;
  }
  return status;
}

std::string biosTargetName(std::string_view system, std::string_view fileName) {
  const BiosSpec* spec = findBiosSpec(system);
  if (!spec) return {};
  const BiosFile* file = findFile(*spec, fileName);
  return file ? file->name : std::string();
}

bool biosMd5Known(std::string_view system, std::string_view fileName, std::string_view md5) {
  const BiosSpec* spec = findBiosSpec(system);
  if (!spec) return false;
  const BiosFile* file = findFile(*spec, fileName);
  return file && md5Matches(*file, md5);
}

namespace {

// The last part of a path ("/" or "\\"), or the whole text.
std::string_view lastPathPart(std::string_view path) {
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

}  // namespace

std::vector<BiosFind> biosScan(const std::vector<BiosScanFile>& files, const FileMd5& md5) {
  std::vector<BiosFind> out;
  // Keeps one find per target; a checked copy replaces one found by name only.
  const auto add = [&out](BiosFind find) {
    for (auto& have : out) {
      if (!sameNameNoCase(have.target, find.target)) continue;
      if (!have.checked && find.checked) have = std::move(find);
      return;
    }
    out.push_back(std::move(find));
  };

  for (const auto& file : files) {
    const std::string_view name = lastPathPart(file.path);
    if (name.empty()) continue;
    // Read the MD5 once, and only when it is needed.
    bool hashed = false;
    std::string sum;
    const auto fileMd5 = [&]() -> const std::string& {
      if (!hashed) {
        hashed = true;
        if (md5 && file.size <= kBiosHashLimit) sum = lower(md5(file.path));
      }
      return sum;
    };

    for (const auto& spec : biosSpecs()) {
      for (const auto& bios : spec.files) {
        if (sameNameNoCase(lastPathPart(bios.name), name)) {
          if (bios.md5.empty() || fileMd5().empty()) {
            add({spec.system, file.path, bios.name, false});  // nothing to check against, or it cannot be read
          } else if (md5Matches(bios, fileMd5())) {
            add({spec.system, file.path, bios.name, true});
          }
          // A matching name with an unknown MD5 is another version or a damaged copy: left out.
        } else if (!bios.md5.empty() && md5 && file.size <= kBiosHashLimit && !fileMd5().empty() &&
                   md5Matches(bios, fileMd5())) {
          add({spec.system, file.path, bios.name, true});  // a known good copy under another name
        }
      }
    }
  }
  return out;
}

}  // namespace rancha
