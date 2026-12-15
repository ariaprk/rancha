#include <set>
#include <string>

#include "check.h"
#include "rancha/retroarch_downloads.h"
#include "rancha/retroarch_systems.h"

void testRetroArchSystems() {
  using namespace rancha;
  const auto& all = retroArchSystems();
  CHECK(all.size() >= 40);

  // every console has a unique id, a name, a maker and at least one safe core id
  std::set<std::string> ids;
  bool allFilled = true;
  bool allSafe = true;
  for (const RetroArchSystem& s : all) {
    ids.insert(s.id);
    // something has to play it: a RetroArch core or an emulator of its own
    if (s.id.empty() || s.name.empty() || s.maker.empty() || (s.cores.empty() && s.emulators.empty()))
      allFilled = false;
    for (const std::string& core : s.cores) {
      if (!isSafeCoreId(core)) allSafe = false;
    }
  }
  CHECK(ids.size() == all.size());
  CHECK(allFilled);
  CHECK(allSafe);

  // the user picks a console, Rancha picks the core
  CHECK(recommendedCoreFor("genesis") == "genesis_plus_gx");
  CHECK(recommendedCoreFor("gba") == "mgba");
  CHECK(recommendedCoreFor("psx") == "swanstation");
  CHECK(recommendedCoreFor("nope").empty());
  CHECK(recommendedCoreFor("").empty());

  CHECK(findRetroArchSystem("snes") != nullptr);
  CHECK(findRetroArchSystem("snes")->maker == "Nintendo");
  CHECK(findRetroArchSystem("SNES") == nullptr);

  // consoles RetroArch does not play still list the emulator that does
  CHECK(recommendedCoreFor("ps2").empty());
  CHECK(findRetroArchSystem("ps2") != nullptr);
  CHECK(findRetroArchSystem("ps2")->emulators.size() == 1);
  CHECK(findRetroArchSystem("ps2")->emulators.front() == "pcsx2");
  CHECK(findRetroArchSystem("psx")->emulators.front() == "duckstation");

  // one core can play several consoles
  const auto gpgx = systemsOfCore("genesis_plus_gx");
  CHECK(gpgx.size() >= 4);
  CHECK(std::set<std::string>(gpgx.begin(), gpgx.end()).count("sms") == 1);
  CHECK(systemsOfCore("mgba").size() == 1);
  CHECK(systemsOfCore("not_a_core").empty());
}
