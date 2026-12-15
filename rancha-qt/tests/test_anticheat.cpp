// Tests for the AreWeAntiCheatYet parser and matching (core/src/anticheat.cpp).
#include <string>

#include "check.h"
#include "rancha/anticheat.h"

void testAntiCheat() {
  using namespace rancha;

  const std::string json = R"([
    {"name": "Halo: The Master Chief Collection", "status": "Supported", "slug": "halo-mcc",
     "anticheats": ["Easy Anti-Cheat"], "storeIds": {"steam": "976730"}},
    {"name": "Fortnite", "status": "Denied", "anticheats": ["Easy Anti-Cheat", "BattlEye"], "storeIds": {}},
    {"name": "Numeric Id Game", "status": "Broken", "storeIds": {"steam": 12345}},
    {"name": "", "status": "Broken"},
    {"name": "No Status"},
    42,
    {"name": "Bad Types", "status": "Running", "anticheats": "x", "storeIds": [1]}
  ])";
  const auto list = parseAntiCheatList(json);
  CHECK(list.size() == 4);
  CHECK(list[0].steamId == "976730");
  CHECK(list[0].antiCheats.size() == 1);
  CHECK(list[1].antiCheats.size() == 2);
  CHECK(list[2].steamId == "12345");
  CHECK(list[3].antiCheats.empty());
  CHECK(list[3].steamId.empty());

  CHECK(parseAntiCheatList("").empty());
  CHECK(parseAntiCheatList("{\"a\":1}").empty());
  CHECK(parseAntiCheatList("[not json").empty());

  CHECK(antiCheatKey("Halo: The Master Chief Collection") == "halothemasterchiefcollection");
  CHECK(antiCheatKey("\xD8\xA8 X-1") == "x1");

  // Steam id wins over name; exact key match only.
  auto hit = findAntiCheat(list, "Something else", "976730");
  CHECK(hit && hit->status == "Supported");
  hit = findAntiCheat(list, "FORTNITE");
  CHECK(hit && hit->status == "Denied");
  CHECK(!findAntiCheat(list, "Fortnite 2"));
  CHECK(!findAntiCheat(list, "Halo"));
  CHECK(!findAntiCheat(list, ""));
  CHECK(!findAntiCheat(list, "!!"));
  CHECK(!findAntiCheat({}, "Fortnite"));

  CHECK(antiCheatBlocks("Broken"));
  CHECK(antiCheatBlocks("Denied"));
  CHECK(antiCheatBlocks("Planned"));
  CHECK(!antiCheatBlocks("Supported"));
  CHECK(!antiCheatBlocks("Running"));
  CHECK(!antiCheatBlocks(""));
}
