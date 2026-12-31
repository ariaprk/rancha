// Tests for reading Heroic (Epic) and Lutris installations (core/src/game_imports.cpp).
#include <string>
#include <vector>

#include "check.h"
#include "rancha/game_imports.h"

using rancha::imports::LutrisRow;
using rancha::imports::StoreGame;

void testGameImports() {
  using namespace rancha::imports;

  const auto epic = parseHeroicLegendary(R"({
    "Crab": {"app_name":"Crab","title":"Crab Game","install_path":"/home/u/games/Crab",
             "executable":"Binaries/Win64/Crab.exe","platform":"Windows"},
    "Lin": {"app_name":"Lin","title":"Native Game","install_path":"/home/u/games/Lin",
            "executable":"/home/u/games/Lin/run.sh","platform":"Linux"},
    "NoExe": {"app_name":"NoExe","title":"Nothing","install_path":"/home/u/games/NoExe","executable":""},
    "NoPath": {"app_name":"NoPath","title":"Nothing","install_path":"","executable":"x.exe"}
  })");
  CHECK(epic.size() == 2);
  if (epic.size() == 2) {
    CHECK(epic[0].store == "Epic Games (Heroic)" && epic[0].name == "Crab Game");
    CHECK(epic[0].target == "/home/u/games/Crab/Binaries/Win64/Crab.exe");
    CHECK((epic[1].name == "Native Game" && epic[1].target == "/home/u/games/Lin/run.sh"));
  }
  CHECK(parseHeroicLegendary("[{\"app_name\":\"A\",\"title\":\"A\",\"install_path\":\"/g/A\",\"executable\":\"a.exe\"}]").size() == 1);
  CHECK(parseHeroicLegendary("not json").empty());

  const std::string yaml = R"(game:
  exe: '/games/Doom/DOOM.EXE'
  args: -windowed
  prefix: /home/u/.local/share/lutris/runners/wine/prefix
wine:
  dxvk: true
)";
  CHECK(lutrisConfigValue(yaml, "game", "exe") == "/games/Doom/DOOM.EXE");
  CHECK(lutrisConfigValue(yaml, "game", "prefix") == "/home/u/.local/share/lutris/runners/wine/prefix");
  CHECK(lutrisConfigValue(yaml, "game", "args") == "-windowed");
  CHECK(lutrisConfigValue(yaml, "wine", "dxvk") == "true");
  CHECK(lutrisConfigValue(yaml, "game", "missing").empty());

  const std::vector<LutrisRow> rows = {
      {"Doom", "wine", "/games/Doom", "1", "", yaml},
      {"Relative", "linux", "/games/Rel", "2", "", "game:\n  exe: ./run.sh\n"},
      {"Old", "wine", "/games/Old", "", "/games/Old/old.exe", ""},
      {"Steam Game", "steam", "", "", "", yaml},
  };
  const auto lutris = lutrisGames(rows);
  CHECK(lutris.size() == 3);
  if (lutris.size() == 3) {
    CHECK(lutris[0].store == "Lutris" && lutris[0].name == "Doom");
    CHECK(lutris[0].target == "/games/Doom/DOOM.EXE");
    CHECK(lutris[0].prefix == "/home/u/.local/share/lutris/runners/wine/prefix");
    CHECK(lutris[1].name == "Relative" && lutris[1].target == "/games/Rel/./run.sh" && lutris[1].prefix.empty());
    CHECK(lutris[2].name == "Old" && lutris[2].target == "/games/Old/old.exe");
  }
}
