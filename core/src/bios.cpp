#include "rancha/bios.h"

#include <algorithm>
#include <cctype>
#include <optional>

#include "rancha/retroarch_systems.h"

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

// A BIOS name with '*' is a pattern: the console has no fixed file names (PS2, the idea comes from Irori).
// '*' matches any text without a slash; the rest is compared without case.
bool isPattern(std::string_view name) { return name.find('*') != std::string_view::npos; }

bool patternMatches(std::string_view pattern, std::string_view name) {
  if (name.find_first_of("/\\") != std::string_view::npos) return false;
  const std::string p = lower(pattern);
  const std::string n = lower(name);
  size_t pi = 0, ni = 0, star = std::string::npos, mark = 0;
  while (ni < n.size()) {
    if (pi < p.size() && p[pi] == '*') {
      star = pi++;
      mark = ni;
    } else if (pi < p.size() && p[pi] == n[ni]) {
      ++pi;
      ++ni;
    } else if (star != std::string::npos) {
      pi = star + 1;
      ni = ++mark;
    } else {
      return false;
    }
  }
  while (pi < p.size() && p[pi] == '*') ++pi;
  return pi == p.size();
}

bool nameMatches(const BiosFile& file, std::string_view name) {
  return isPattern(file.name) ? patternMatches(file.name, name) : sameNameNoCase(file.name, name);
}

const BiosFile* findFile(const BiosSpec& spec, std::string_view fileName) {
  for (const auto& file : spec.files) {
    if (nameMatches(file, fileName)) return &file;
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
      // PS2 BIOS dumps have no fixed names (one per console model and region): any scph*.bin or ps2*.bin counts.
      {"ps2", BiosRule::AnyOf, {{"scph*.bin", "", {}}, {"ps2*.bin", "", {}}}},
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
      // Boot ROMs and add-on BIOS files the cores can use but do not need (names and MD5s from libretro's System.dat).
      {"gb",
       BiosRule::Optional,
       {{"gb_bios.bin", "", {"32fbbd84168d3482956eb3c5051637f5"}},
        {"dmg_boot.bin", "", {"32fbbd84168d3482956eb3c5051637f5"}}}},
      {"gbc",
       BiosRule::Optional,
       {{"gbc_bios.bin", "", {"dbfce9db9deaa2567f6a84fde55f9680"}},
        {"cgb_boot.bin", "", {"dbfce9db9deaa2567f6a84fde55f9680"}}}},
      {"snes",
       BiosRule::Optional,
       {{"BS-X.bin", "JP", {"fed4d8242cfbed61343d53d48432aced"}},
        {"STBIOS.bin", "JP", {"d3a44ba7d42a74d3ac58cb9c14c6a5ca"}}}},
      {"gamecube",
       BiosRule::Optional,
       {{"gc-ntsc-12.bin", "US/JP", {"b17148254a5799684c7d783206504926"}},
        {"gc-pal-12.bin", "EU", {"db92574caab77a7ec99d4605fd6f2450"}}}},
      {"sms",
       BiosRule::Optional,
       {{"bios_U.sms", "US", {"840481177270d5642a14ca71ee72844c"}},
        {"bios_E.sms", "EU", {"840481177270d5642a14ca71ee72844c"}},
        {"bios_J.sms", "JP", {"24a519c53f67b00640d0048ef7089105"}}}},
      {"gamegear", BiosRule::Optional, {{"bios.gg", "", {"672e104c3be3a238301aceffc3b23fd6"}}}},
      {"genesis", BiosRule::Optional, {{"bios_MD.bin", "", {"d3293ebaaa7f4eb2a6766b68a0fb4609"}}}},
      {"32x",
       BiosRule::Optional,
       {{"32X_G_BIOS.bin", "", {"6a5433f6a132a2b683635819a6dcf085"}},
        {"32X_M_BIOS.bin", "", {"f88354ec482be09aeccd76a97bb75868"}},
        {"32X_S_BIOS.bin", "", {"7f041b6a55cd7423a6c08a219335269e"}}}},
      {"dreamcast", BiosRule::Optional, {{"dc_boot.bin", "", {"e10c53c2f8b90bab96ead2d368858623"}}}},
      {"atari7800",
       BiosRule::Optional,
       {{"7800 BIOS (U).rom", "US", {"0763f1ffb006ddbe32e52d497ee848ae"}},
        {"7800 BIOS (E).rom", "EU", {"397bb566584be7b9764e7a68974c4263"}}}},
      {"jaguar", BiosRule::Optional, {{"jagboot.rom", "", {"6e844759720226e58d55ecaf33608a13"}}}},
      {"msx",
       BiosRule::Optional,
       {{"MSX.ROM", "", {"aa95aea2563cd5ec0a0919b44cc17d47"}},
        {"MSX2.ROM", "", {"ec3a01c91f24fbddcbcab0ad301bc9ef"}},
        {"MSX2EXT.ROM", "", {"2183c2aff17cf4297bdb496de78c2e8a"}},
        {"MSX2P.ROM", "", {"6d8c0ca64e726c82a4b726e9b01cdf1e"}},
        {"MSX2PEXT.ROM", "", {"7c8243c71d8f143b2531f01afa6a05dc"}},
        {"DISK.ROM", "", {"80dcd1ad1a4cf65d64b7ba10504e8190"}}}},
      // Neo Geo arcade games need it; zip MD5s change with how the set was packed, so only the name is checked.
      {"arcade", BiosRule::Optional, {{"neogeo.zip", "", {}}}},
      // These consoles do not start a game without their BIOS.
      {"lynx", BiosRule::AnyOf, {{"lynxboot.img", "", {"fcd403db69f54290b51035d82f835e7b"}}}},
      {"coleco",
       BiosRule::AnyOf,
       {{"colecovision.rom", "", {"2c66f5911e5b42b8ebe113403548eee7"}},
        {"coleco.rom", "", {"2c66f5911e5b42b8ebe113403548eee7"}}}},
  };
  return specs;
}

std::string firmwareGuide(std::string_view system) {
  if (system == "3ds")
    return "Nintendo 3DS: Azahar needs the AES keys and system files dumped from your own 3DS (keys and the NAND "
           "system data). Rancha cannot check or download them; put them in Azahar's user folder as its documentation "
           "describes. Using files from your own console is the legal way.";
  if (system == "switch")
    return "Nintendo Switch: Ryujinx needs the console keys (prod.keys) and the system firmware dumped from your own "
           "Switch. Rancha cannot check or download them; put them in Ryujinx's system folder as its documentation "
           "describes. Using files from your own console is the legal way.";
  if (system == "ps3")
    return "PlayStation 3: RPCS3 needs the PS3 firmware. Install it in RPCS3 (Tools > Install Firmware) from the "
           "official PS3 system software update file (PS3UPDAT.PUP) from Sony's PlayStation support page, or the same "
           "file copied from your own PS3. Rancha never downloads firmware.";
  if (system == "vita")
    return "PlayStation Vita: Vita3K needs the PS Vita firmware. Install it in Vita3K (Tools > Install Firmware) from "
           "the official PS Vita system software update file (PSVUPDAT.PUP) from Sony's support page, or copied from "
           "your own PS Vita. Rancha never downloads firmware.";
  return {};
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
                                    [&](const std::string& name) { return nameMatches(file, name); });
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
  if (!file) return {};
  return isPattern(file->name) ? std::string(fileName) : file->name;  // a pattern keeps the user's own name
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
        if (isPattern(bios.name) ? patternMatches(bios.name, name) : sameNameNoCase(lastPathPart(bios.name), name)) {
          if (isPattern(bios.name)) {
            // A pattern keeps the file's own name. A file another console names exactly (scph1001.bin is a PS1 BIOS)
            // is never taken by a pattern.
            const bool namedElsewhere = std::any_of(biosSpecs().begin(), biosSpecs().end(), [&](const BiosSpec& other) {
              return std::any_of(other.files.begin(), other.files.end(), [&](const BiosFile& f) {
                return !isPattern(f.name) && sameNameNoCase(lastPathPart(f.name), name);
              });
            });
            if (!namedElsewhere) add({spec.system, file.path, std::string(name), false});
          } else if (bios.md5.empty() || fileMd5().empty()) {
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

// ---- One BIOS folder per console (R10h)

std::string consoleBiosFolder(const std::string& root, std::string_view system) {
  if (root.empty() || system.empty()) return {};
  for (const char c : system) {
    const bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    if (!plain) return {};  // never "..", a slash or anything that leaves the root
  }
  std::string folder = root;
  while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\')) folder.pop_back();
  return folder + "/" + std::string(system);
}

std::vector<BiosCopy> biosSyncPlan(std::string_view system, const std::string& from, const std::string& to,
                                   const ListFolder& list) {
  std::vector<BiosCopy> plan;
  if (!list || from.empty() || to.empty()) return plan;
  const auto source = list(from);
  if (!source) return plan;
  std::vector<std::string> there = list(to).value_or(std::vector<std::string>{});  // a missing folder is empty

  for (const auto& name : *source) {
    const std::string target = biosTargetName(system, name);
    if (target.empty()) continue;  // not one of this console's BIOS files
    const bool have = std::any_of(there.begin(), there.end(),
                                  [&](const std::string& other) { return sameNameNoCase(other, target); });
    if (have) continue;  // never replaced (and a second copy under another case is skipped)
    plan.push_back({from + "/" + name, to + "/" + target});
    there.push_back(target);
  }
  return plan;
}

std::vector<std::string> biosSystemsOf(std::string_view preset) {
  std::vector<std::string> out;
  const EmulatorPreset* found = findPreset(preset);
  if (!found) return out;
  for (const auto& spec : biosSpecs()) {
    const RetroArchSystem* system = findRetroArchSystem(spec.system);
    if (!system) continue;
    const bool plays = found->retroarch
                           ? !system->cores.empty()
                           : std::find(system->emulators.begin(), system->emulators.end(), found->id) !=
                                 system->emulators.end();
    if (plays) out.push_back(spec.system);
  }
  return out;
}

namespace {

std::string joinPath(std::string_view a, std::string_view b) {
  std::string out(a);
  while (out.size() > 1 && (out.back() == '/' || out.back() == '\\')) out.pop_back();
  if (out.empty()) return std::string(b);
  return out + "/" + std::string(b);
}

// The folder of a path ("" when there is none).
std::string folderOf(std::string_view path) {
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

bool isAbsolute(std::string_view path, bool windows) {
  if (path.empty()) return false;
  if (path[0] == '/' || path[0] == '\\') return true;
  return windows && path.size() >= 3 && path[1] == ':' && (path[2] == '/' || path[2] == '\\');
}

bool endsWithNoCase(std::string_view text, std::string_view end) {
  return text.size() >= end.size() && sameNameNoCase(text.substr(text.size() - end.size()), end);
}

bool there(const BiosPlaces& places, const std::string& path) { return places.exists && places.exists(path); }

std::string text(const BiosPlaces& places, const std::string& path) {
  return places.readText ? places.readText(path) : std::string();
}

std::string trimmed(std::string_view value) {
  const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  while (!value.empty() && blank(value.front())) value.remove_prefix(1);
  while (!value.empty() && blank(value.back())) value.remove_suffix(1);
  return std::string(value);
}

// The value of `key = "value"` in a retroarch.cfg, or nullopt when the key is not there.
std::optional<std::string> cfgValue(std::string_view cfg, std::string_view key) {
  size_t start = 0;
  while (start < cfg.size()) {
    size_t end = cfg.find('\n', start);
    if (end == std::string_view::npos) end = cfg.size();
    const std::string line = trimmed(cfg.substr(start, end - start));
    start = end + 1;
    if (line.size() <= key.size() || line.compare(0, key.size(), key) != 0) continue;
    std::string rest = trimmed(std::string_view(line).substr(key.size()));
    if (rest.empty() || rest[0] != '=') continue;
    rest = trimmed(std::string_view(rest).substr(1));
    if (rest.size() >= 2 && rest.front() == '"' && rest.back() == '"') rest = rest.substr(1, rest.size() - 2);
    return rest;
  }
  return std::nullopt;
}

// The home folder the program runs with: an AppImage with "<AppImage>.home" next to it uses that folder.
std::string homeFor(const std::string& exe, const BiosPlaces& places) {
  if (!places.windows && endsWithNoCase(exe, ".AppImage") && there(places, exe + ".home")) return exe + ".home";
  return places.home;
}

std::string xdgConfigFor(const std::string& home, const BiosPlaces& places) {
  if (isAbsolute(places.xdgConfig, false)) return places.xdgConfig;
  return home.empty() ? std::string() : joinPath(home, ".config");
}

std::string retroArchBios(const std::string& exe, const BiosPlaces& places) {
  const std::string program = folderOf(exe);
  const std::string home = homeFor(exe, places);
  std::string cfgFolder;
  std::string fallback;
  if (places.windows) {
    if (program.empty()) return {};
    cfgFolder = program;
    fallback = joinPath(program, "system");
  } else {
    const std::string config = xdgConfigFor(home, places);
    if (config.empty()) return {};
    cfgFolder = joinPath(config, "retroarch");
    fallback = joinPath(cfgFolder, "system");
  }
  const std::string cfg = text(places, joinPath(cfgFolder, "retroarch.cfg"));
  const auto value = cfgValue(cfg, "system_directory");
  if (!value) return fallback;
  if (value->empty() || *value == "default") return {};  // the folder of each game: not one place Rancha can fill
  if ((*value)[0] == '~' && (value->size() == 1 || (*value)[1] == '/' || (*value)[1] == '\\')) {
    return home.empty() ? std::string() : joinPath(home, std::string_view(*value).substr(std::min<size_t>(2, value->size())));
  }
  if ((*value)[0] == ':' && (value->size() == 1 || (*value)[1] == '/' || (*value)[1] == '\\')) {
    return program.empty() ? std::string() : joinPath(program, std::string_view(*value).substr(std::min<size_t>(2, value->size())));
  }
  return isAbsolute(*value, places.windows) ? *value : std::string();  // a relative path: unsure, so nothing
}

std::string duckStationBios(const std::string& exe, const BiosPlaces& places) {
  const std::string program = folderOf(exe);  // for an AppImage: the folder the AppImage is in
  if (!program.empty() &&
      (there(places, joinPath(program, "portable.txt")) || there(places, joinPath(program, "settings.ini")))) {
    return joinPath(program, "bios");
  }
  if (places.windows) {
    if (!places.documents.empty()) {
      const std::string old = joinPath(places.documents, "DuckStation");
      if (there(places, old)) return joinPath(old, "bios");
    }
    return places.localAppData.empty() ? std::string() : joinPath(joinPath(places.localAppData, "DuckStation"), "bios");
  }
  if (isAbsolute(places.xdgConfig, false)) return joinPath(joinPath(places.xdgConfig, "duckstation"), "bios");
  const std::string home = homeFor(exe, places);
  return home.empty() ? std::string() : joinPath(joinPath(home, ".local/share/duckstation"), "bios");
}

std::string pcsx2Bios(const std::string& exe, const BiosPlaces& places) {
  const std::string program = folderOf(exe);
  // Inside an AppImage the program folder is the mounted image, so files next to the AppImage do not make it portable.
  const bool appImage = !places.windows && endsWithNoCase(exe, ".AppImage");
  if (!program.empty() && !appImage) {
    const std::string txt = joinPath(program, "portable.txt");
    if (there(places, joinPath(program, "portable.ini"))) return joinPath(program, "bios");
    if (there(places, txt)) {
      const std::string sub = trimmed(text(places, txt));
      if (sub.empty()) return joinPath(program, "bios");
      if (isAbsolute(sub, places.windows) || sub.find("..") != std::string::npos) return {};  // unsure: nothing
      return joinPath(joinPath(program, sub), "bios");
    }
  }
  if (places.windows) {
    return places.documents.empty() ? std::string() : joinPath(joinPath(places.documents, "PCSX2"), "bios");
  }
  const std::string config = xdgConfigFor(homeFor(exe, places), places);
  return config.empty() ? std::string() : joinPath(joinPath(config, "PCSX2"), "bios");
}

}  // namespace

std::string emulatorBiosFolder(std::string_view preset, const std::string& exe, const BiosPlaces& places) {
  if (preset == "retroarch") return retroArchBios(exe, places);
  if (preset == "duckstation") return duckStationBios(exe, places);
  if (preset == "pcsx2") return pcsx2Bios(exe, places);
  return {};  // the others: a BIOS folder is set up inside the emulator, or not needed
}

std::vector<BiosCopy> biosLaunchPlan(const EmulatorProfile& profile, const std::string& root, const BiosPlaces& places,
                                     const ListFolder& list) {
  std::vector<BiosCopy> plan;
  const std::string preset = profile.retroarch ? std::string("retroarch") : profile.preset;
  const std::string to = emulatorBiosFolder(preset, profile.exe, places);
  if (to.empty()) return plan;
  for (const auto& system : biosSystemsOf(preset)) {
    const std::string from = consoleBiosFolder(root, system);
    if (from.empty()) continue;
    for (auto& copy : biosSyncPlan(system, from, to, list)) {
      // Two consoles never put the same file in: the first one wins.
      const bool taken = std::any_of(plan.begin(), plan.end(),
                                     [&](const BiosCopy& have) { return sameNameNoCase(have.target, copy.target); });
      if (!taken) plan.push_back(std::move(copy));
    }
  }
  return plan;
}

}  // namespace rancha
