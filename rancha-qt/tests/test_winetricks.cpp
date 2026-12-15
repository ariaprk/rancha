// Tests for winetricks per prefix (core/src/winetricks.cpp).
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/emulators.h"
#include "rancha/winetricks.h"

namespace {

bool throwsLaunchError(const std::function<void()>& fn) {
  try {
    fn();
  } catch (const rancha::LaunchError&) {
    return true;
  }
  return false;
}

}  // namespace

void testWinetricks() {
  using namespace rancha;

  CHECK(isWinetricksVerb("vcrun2022"));
  CHECK(isWinetricksVerb("d3dx9_43"));
  CHECK(isWinetricksVerb("vd=1280x720"));
  CHECK(isWinetricksVerb("win10"));
  CHECK(!isWinetricksVerb(""));
  CHECK(!isWinetricksVerb("-q"));
  CHECK(!isWinetricksVerb("--force"));
  CHECK(!isWinetricksVerb("_x"));
  CHECK(!isWinetricksVerb("VCRUN"));
  CHECK(!isWinetricksVerb("a b"));
  CHECK(!isWinetricksVerb("../x"));
  CHECK(!isWinetricksVerb("a;rm"));
  CHECK(!isWinetricksVerb(std::string(65, 'a')));
  CHECK(isWinetricksVerb(std::string(64, 'a')));

  auto v = splitVerbs(" vcrun2022, d3dx9  -q vcrun2022,,Bad corefonts\n");
  CHECK(v.size() == 3);
  CHECK(v[0] == "vcrun2022" && v[1] == "d3dx9" && v[2] == "corefonts");
  CHECK(splitVerbs("").empty());
  std::string many;
  for (int i = 0; i < 40; ++i) many += "v" + std::to_string(i) + " ";
  CHECK(splitVerbs(many).size() == kMaxVerbs);

  const std::string log = "vcrun2022\r\n  d3dx9 \nw_workaround_wine_bug-1\n\n# comment\n";
  const auto done = installedVerbs(log);
  CHECK(done.size() == 3);
  CHECK(done[1] == "d3dx9");
  const auto pending = pendingVerbs({"d3dx9", "corefonts", "vcrun2022", "corefonts", "-q"}, log);
  CHECK(pending.size() == 1 && pending[0] == "corefonts");
  CHECK(pendingVerbs({"a"}, "").size() == 1);

  // A fake file system with one Proton build that has files/bin/wine.
  std::set<std::string> files{"/p/GE/files/bin/wine", "/p/GE/files/bin/wineserver", "/old/dist/bin/wine64"};
  WineFs fs;
  fs.isFile = [&files](const std::string& p) { return files.count(p) > 0; };
  fs.folders = [](const std::string&) { return std::vector<std::string>{}; };
  fs.canonical = [](const std::string& p) { return p; };

  WineBuild proton{"/p/GE/proton", "GE", WineKind::Proton, "", WineSource::Custom};
  CHECK(protonToolBin(proton, fs, "wine") == "/p/GE/files/bin/wine");
  WineBuild oldProton{"/old/proton", "old", WineKind::Proton, "", WineSource::Custom};
  CHECK(protonToolBin(oldProton, fs, "wine").empty());
  CHECK(protonToolBin(oldProton, fs, "wine64") == "/old/dist/bin/wine64");

  WineOptions options;
  options.useUmu = false;

  // Wine: winetricks with WINE / WINESERVER / WINEPREFIX of the game's build and prefix.
  WineBuild wine{"/w/bin/wine", "wine", WineKind::Wine, "/w/bin/wineserver", WineSource::Custom};
  auto run = buildWinetricksRun({"vcrun2022", "bad verb", "d3dx9", "vcrun2022"}, wine, options, "/pfx/game", "",
                                "/usr/bin/winetricks", "", fs);
  CHECK(run.command == "/usr/bin/winetricks");
  CHECK(run.args.size() == 3 && run.args[0] == "-q" && run.args[1] == "vcrun2022" && run.args[2] == "d3dx9");
  CHECK(run.env["WINE"] == "/w/bin/wine");
  CHECK(run.env["WINESERVER"] == "/w/bin/wineserver");
  CHECK(run.env["WINEPREFIX"] == run.prefixFolder);
  CHECK(run.prefixFolder == winePrefixFolder("/pfx/game", wine, false));

  // Proton without umu: its own files/bin/wine.
  run = buildWinetricksRun({"corefonts"}, proton, options, "/pfx/game", "", "/usr/bin/winetricks", "", fs);
  CHECK(run.env["WINE"] == "/p/GE/files/bin/wine");
  CHECK(run.env["WINESERVER"] == "/p/GE/files/bin/wineserver");
  CHECK(run.prefixFolder == winePrefixFolder("/pfx/game", proton, false));
  CHECK(run.env["WINEPREFIX"] == run.prefixFolder);

  // Proton through umu: "umu-run winetricks -q ..." (winetricks itself not needed).
  WineOptions umuOptions;
  umuOptions.useUmu = true;
  if (usesUmu(proton, umuOptions, "/usr/bin/umu-run")) {
    run = buildWinetricksRun({"corefonts"}, proton, umuOptions, "/pfx/game", "", "", "/usr/bin/umu-run", fs);
    CHECK(run.command == "/usr/bin/umu-run");
    CHECK(run.args.size() == 3 && run.args[0] == "winetricks" && run.args[1] == "-q");
  }

  // Missing pieces are a readable error, never a half-built command.
  CHECK(throwsLaunchError([&] { buildWinetricksRun({}, wine, options, "/pfx", "", "/usr/bin/winetricks", "", fs); }));
  CHECK(throwsLaunchError([&] { buildWinetricksRun({"-q"}, wine, options, "/pfx", "", "/usr/bin/winetricks", "", fs); }));
  CHECK(throwsLaunchError([&] { buildWinetricksRun({"a"}, wine, options, "", "", "/usr/bin/winetricks", "", fs); }));
  CHECK(throwsLaunchError([&] { buildWinetricksRun({"a"}, wine, options, "/pfx", "", "", "", fs); }));
  CHECK(throwsLaunchError(
      [&] { buildWinetricksRun({"a"}, oldProton, options, "/pfx", "", "/usr/bin/winetricks", "", WineFs{}); }));
}
