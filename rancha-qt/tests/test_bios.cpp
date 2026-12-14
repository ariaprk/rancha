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
}
