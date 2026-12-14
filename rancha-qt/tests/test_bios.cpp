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
  CHECK(findBiosSpec("snes") == nullptr);

  std::map<std::string, std::vector<std::string>> folders;
  const ListFolder list = [&](const std::string& folder) -> std::optional<std::vector<std::string>> {
    auto it = folders.find(folder);
    if (it == folders.end()) return std::nullopt;
    return it->second;
  };

  // A console without BIOS files.
  CHECK(biosStatus("snes", "/sys", list).state == BiosState::None);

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
}
