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
}
