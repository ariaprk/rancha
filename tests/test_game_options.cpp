// Tests for a game's own start options (core/src/game_options.cpp): reading them safely and applying them to a plan.
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "check.h"
#include "rancha/game_options.h"
#include "rancha/gaming_settings.h"

using namespace rancha;

namespace {

LaunchPlan spawnPlan() {
  LaunchPlan plan;
  plan.type = LaunchPlan::Type::Spawn;
  plan.command = "/games/a/game";
  plan.args = {"-first"};
  plan.cwd = "/games/a";
  return plan;
}

void testNames() {
  CHECK(std::string(toString(ProcessPriority::Normal)) == "normal");
  CHECK(std::string(toString(ProcessPriority::High)) == "high");
  CHECK(std::string(toString(ProcessPriority::Low)) == "low");
  CHECK(std::string(toString(WhilePlaying::Minimize)) == "minimize");
  CHECK(std::string(toString(WhilePlaying::Stay)) == "stay");
  CHECK(std::string(toString(WhilePlaying::Close)) == "close");
  CHECK(std::string(toString(WhilePlaying::Tray)) == "tray");
  CHECK(parsePriority("high") == ProcessPriority::High);
  CHECK(!parsePriority("High").has_value());
  CHECK(!parsePriority("").has_value());
  CHECK(parseWhilePlaying("close") == WhilePlaying::Close);
  CHECK(parseWhilePlaying("tray") == WhilePlaying::Tray);
  CHECK(!parseWhilePlaying("hide").has_value());
}

void testSanitize() {
  // anything that is not an object gives the defaults
  CHECK(sanitizeGameOptions(nlohmann::json()) == GameOptions{});
  CHECK(sanitizeGameOptions(nlohmann::json::array()) == GameOptions{});
  CHECK(sanitizeGameOptions("text") == GameOptions{});

  auto raw = nlohmann::json::parse(R"({
    "args": "-windowed -dx11", "workingDir": "/games/a/bin",
    "env": [["DXVK_HUD", "1"], ["bad name", "x"], ["DXVK_HUD", "fps"], ["ONLY_ONE"], ["N", 5], "x", ["_OK2", ""]],
    "beforeCommand": "sh /scripts/before.sh", "afterCommand": "sh /scripts/after.sh",
    "runAsAdmin": true, "priority": "high", "whilePlaying": "close", "unknown": 1
  })");
  GameOptions o = sanitizeGameOptions(raw);
  CHECK(o.args == "-windowed -dx11");
  CHECK(o.workingDir == "/games/a/bin");
  CHECK(o.env.size() == 2);
  CHECK(o.env.size() == 2 && o.env[0] == std::make_pair(std::string("DXVK_HUD"), std::string("fps")));
  CHECK(o.env.size() == 2 && o.env[1] == std::make_pair(std::string("_OK2"), std::string()));
  CHECK(o.beforeCommand == "sh /scripts/before.sh");
  CHECK(o.afterCommand == "sh /scripts/after.sh");
  CHECK(o.runAsAdmin);
  CHECK(o.priority == ProcessPriority::High);
  CHECK(o.whilePlaying == WhilePlaying::Close);
  CHECK(sanitizeGameOptions(nlohmann::json{{"whilePlaying", "tray"}}).whilePlaying == WhilePlaying::Tray);

  // wrong types and unknown values fall back
  auto bad = nlohmann::json::parse(R"({"args": 5, "workingDir": [], "env": {}, "runAsAdmin": "yes",
                                       "priority": "realtime", "whilePlaying": 2})");
  CHECK(sanitizeGameOptions(bad) == GameOptions{});

  // too long texts are dropped
  nlohmann::json longText = {{"args", std::string(kMaxCommandLength + 1, 'a')},
                             {"beforeCommand", std::string(kMaxCommandLength, 'b')}};
  GameOptions l = sanitizeGameOptions(longText);
  CHECK(l.args.empty());
  CHECK(l.beforeCommand.size() == kMaxCommandLength);

  // at most kMaxEnvVars variables, but a known name can still be replaced
  nlohmann::json many = {{"env", nlohmann::json::array()}};
  for (std::size_t i = 0; i < kMaxEnvVars + 5; ++i) many["env"].push_back({"V" + std::to_string(i), "x"});
  many["env"].push_back({"V0", "last"});
  GameOptions m = sanitizeGameOptions(many);
  CHECK(m.env.size() == kMaxEnvVars);
  CHECK(!m.env.empty() && m.env[0].second == "last");

  // toJson and back gives the same options
  CHECK(sanitizeGameOptions(nlohmann::json::parse(toJson(o).dump())) == o);
  CHECK(sanitizeGameOptions(nlohmann::json::parse(toJson(GameOptions{}).dump())) == GameOptions{});
  CHECK(toJson(GameOptions{})["priority"] == "normal");
  CHECK(toJson(GameOptions{})["whilePlaying"] == "stay");
  GameOptions tray;
  tray.whilePlaying = WhilePlaying::Tray;
  CHECK(toJson(tray)["whilePlaying"] == "tray");
  CHECK(sanitizeGameOptions(toJson(tray)) == tray);
}

void testApply() {
  GameOptions o;
  o.args = "-windowed \"two words\"";
  o.workingDir = "/games/a/bin";
  o.env = {{"A", "1"}, {"B", "2"}};
  o.beforeCommand = "sh before.sh";
  o.afterCommand = "notify-send done";
  o.runAsAdmin = true;
  o.priority = ProcessPriority::Low;
  o.whilePlaying = WhilePlaying::Stay;

  // a program Rancha starts itself gets everything
  GameStart s = applyGameOptions(spawnPlan(), o, Platform::Windows, false);
  CHECK(s.plan.type == LaunchPlan::Type::Spawn);
  CHECK(s.plan.command == "/games/a/game");
  CHECK((s.plan.args == std::vector<std::string>{"-first", "-windowed", "two words"}));
  CHECK(s.plan.cwd == "/games/a/bin");
  CHECK(s.env.size() == 2 && s.env["A"] == "1" && s.env["B"] == "2");
  CHECK((s.before == std::vector<std::string>{"sh", "before.sh"}));
  CHECK((s.after == std::vector<std::string>{"notify-send", "done"}));
  CHECK(s.runAsAdmin);
  CHECK(s.priority == ProcessPriority::Low);
  CHECK(s.whilePlaying == WhilePlaying::Stay);

  // administrator and priority only exist on Windows
  GameStart lin = applyGameOptions(spawnPlan(), o, Platform::Linux, false);
  CHECK(!lin.runAsAdmin);
  CHECK(lin.priority == ProcessPriority::Normal);
  CHECK(lin.plan.args.size() == 3);

  // through Wine the arguments and variables come from the Wine options, the folder still applies
  GameStart wine = applyGameOptions(spawnPlan(), o, Platform::Linux, true);
  CHECK((wine.plan.args == std::vector<std::string>{"-first"}));
  CHECK(wine.env.empty());
  CHECK(wine.plan.cwd == "/games/a/bin");
  CHECK(wine.before.size() == 2);

  // an empty working folder keeps the program's own folder
  GameOptions plain;
  GameStart keep = applyGameOptions(spawnPlan(), plain, Platform::Linux, false);
  CHECK(keep.plan.cwd == "/games/a");
  CHECK((keep.plan.args == std::vector<std::string>{"-first"}));
  CHECK(keep.before.empty() && keep.after.empty());
  CHECK(keep.whilePlaying == WhilePlaying::Stay);

  // a file the system opens (Windows game) also gets the explicit working folder, still opened by the system
  LaunchPlan opened;
  opened.type = LaunchPlan::Type::Open;
  opened.path = "C:\\Games\\game.exe";
  opened.cwd = "C:\\Games";
  GameOptions dirOnly;
  dirOnly.workingDir = "C:\\Games\\data";
  GameStart op = applyGameOptions(opened, dirOnly, Platform::Windows, false);
  CHECK(op.plan.type == LaunchPlan::Type::Open);
  CHECK(op.plan.path == "C:\\Games\\game.exe");
  CHECK(op.plan.cwd == "C:\\Games\\data");
  // an empty working folder keeps the default folder given by planLaunch
  GameStart opKeep = applyGameOptions(opened, GameOptions{}, Platform::Windows, false);
  CHECK(opKeep.plan.cwd == "C:\\Games");

  // a link or a file the system opens keeps its target, but gets the commands; never as administrator
  LaunchPlan link;
  link.type = LaunchPlan::Type::External;
  link.url = "steam://rungameid/10";
  GameStart ext = applyGameOptions(link, o, Platform::Windows, false);
  CHECK(ext.plan.type == LaunchPlan::Type::External);
  CHECK(ext.plan.url == "steam://rungameid/10");
  CHECK(ext.plan.args.empty());
  CHECK(ext.plan.cwd.empty());
  CHECK(ext.env.empty());
  CHECK(!ext.runAsAdmin);
  CHECK(ext.before.size() == 2 && ext.after.empty());
  CHECK(ext.whilePlaying == WhilePlaying::Stay);

  // an error plan runs nothing at all
  LaunchPlan error;
  error.type = LaunchPlan::Type::Error;
  error.message = "no";
  GameStart err = applyGameOptions(error, o, Platform::Windows, false);
  CHECK(err.plan.type == LaunchPlan::Type::Error);
  CHECK(err.plan.message == "no");
  CHECK(err.before.empty() && err.after.empty());
  CHECK(!err.runAsAdmin);
}

void testBaseAndSettings() {
  // missing or bad values keep the base (the defaults from Settings)
  GameOptions base;
  base.args = "-base";
  base.env = {{"X", "1"}};
  base.whilePlaying = WhilePlaying::Close;
  base.priority = ProcessPriority::High;
  GameOptions b = sanitizeGameOptions(nlohmann::json::parse(R"({"workingDir": "/w", "priority": "bad"})"), base);
  CHECK(b.args == "-base");
  CHECK(b.workingDir == "/w");
  CHECK(b.env == base.env);
  CHECK(b.whilePlaying == WhilePlaying::Close);
  CHECK(b.priority == ProcessPriority::High);
  CHECK(sanitizeGameOptions(nlohmann::json(), base) == base);
  // an empty list is a real choice, not a missing one
  CHECK(sanitizeGameOptions(nlohmann::json::parse(R"({"env": []})"), base).env.empty());

  // gaming.json keeps the start defaults and each game's own start options
  GamingSettings s;
  s.startDefaults.whilePlaying = WhilePlaying::Stay;
  s.startDefaults.afterCommand = "echo done";
  GameGaming game;
  game.start.args = "-windowed";
  game.start.runAsAdmin = true;
  s.games["0123456789abcdef"] = game;
  GamingSettings back = sanitizeGaming(nlohmann::json::parse(toJson(s).dump()));
  CHECK(back.startDefaults == s.startDefaults);
  CHECK(back.games.count("0123456789abcdef") == 1);
  if (back.games.count("0123456789abcdef") == 1) {
    CHECK(back.games["0123456789abcdef"].start == game.start);
  }
  // a new game starts from the start defaults
  CHECK(gameGaming(s, "unknown-id").start == s.startDefaults);
  // an old gaming.json without start options gives the defaults
  GamingSettings old = sanitizeGaming(nlohmann::json::parse(
      R"({"version": 1, "startDefaults": {"whilePlaying": "close"}, "games": {"0123456789abcdef": {"build": ""}}})"));
  CHECK(old.startDefaults.whilePlaying == WhilePlaying::Close);
  CHECK(old.games.count("0123456789abcdef") == 1 &&
        old.games["0123456789abcdef"].start.whilePlaying == WhilePlaying::Close);
}

void testWindowsCommandLine() {
  using V = std::vector<std::string>;
  CHECK(windowsCommandLine(V{}).empty());
  CHECK(windowsCommandLine(V{"-windowed", "-dx11"}) == "-windowed -dx11");
  CHECK(windowsCommandLine(V{""}) == "\"\"");
  CHECK(windowsCommandLine(V{"two words"}) == "\"two words\"");
  CHECK(windowsCommandLine(V{"C:\\Games\\a"}) == "C:\\Games\\a");          // no quoting needed, slashes stay
  CHECK(windowsCommandLine(V{"C:\\My Games\\"}) == "\"C:\\My Games\\\\\"");  // trailing slash doubled before "
  CHECK(windowsCommandLine(V{"say \"hi\""}) == "\"say \\\"hi\\\"\"");
  CHECK(windowsCommandLine(V{"a\\\"b"}) == "\"a\\\\\\\"b\"");               // a\"b -> "a\\\"b"
  CHECK(windowsCommandLine(V{"tab\there"}) == "\"tab\there\"");
}

}  // namespace

void testGameOptions() {
  testNames();
  testSanitize();
  testApply();
  testBaseAndSettings();
  testWindowsCommandLine();
}
