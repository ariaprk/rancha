#pragma once
// GAME OPTIONS (R10e): how one game is started, on every platform. Arguments, the working folder, extra variables,
// a command before the game and one after it, and what Rancha does while the game runs. Two of them only exist on
// Windows: "run as administrator" and the process priority; elsewhere they are kept but ignored.
// A Windows game that runs through Wine on Linux takes its arguments and variables from its Wine options instead
// (WineOptions::args / env), so the user never has to fill in the same thing twice.
// Like the other settings, anything read is checked first: a damaged or hand-edited value always gives valid options.
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
#include "rancha/file_kinds.h"
#include "rancha/launch.h"
#include "rancha/wine.h"

namespace rancha {

inline constexpr std::size_t kMaxCommandLength = 4096;

enum class ProcessPriority { Normal, High, Low };     // Windows only
enum class WhilePlaying { Minimize, Stay, Tray, Close };  // what Rancha does while the game runs

const char* toString(ProcessPriority priority);  // "normal" | "high" | "low"
const char* toString(WhilePlaying mode);         // "minimize" | "stay" | "tray" | "close"
std::optional<ProcessPriority> parsePriority(std::string_view text);
std::optional<WhilePlaying> parseWhilePlaying(std::string_view text);

struct GameOptions {
  std::string args;           // extra arguments, split like a command line, added after the program
  std::string workingDir;     // "" = the program's own folder
  std::vector<std::pair<std::string, std::string>> env;  // added to Rancha's own environment
  std::string beforeCommand;  // started and waited for before the game ("" = none)
  std::string afterCommand;   // started once the game has closed ("" = none)
  bool runAsAdmin = false;    // Windows only: asks through UAC
  ProcessPriority priority = ProcessPriority::Normal;  // Windows only
  WhilePlaying whilePlaying = WhilePlaying::Stay;  // Stay = what Rancha always did
  bool operator==(const GameOptions&) const = default;
};

/// Valid options from anything: unknown keys are dropped, bad values fall back to the defaults, too long texts are
/// dropped, variables with a bad name are skipped and at most kMaxEnvVars are kept (a later one with the same name wins).
/// Anything missing or bad keeps the value from `base` (a game starts from the defaults in Settings).
GameOptions sanitizeGameOptions(const nlohmann::json& raw, const GameOptions& base = {});
nlohmann::ordered_json toJson(const GameOptions& options);

/// How a game is really started once its options are applied.
struct GameStart {
  LaunchPlan plan;                    // a Spawn plan gets the arguments and the working folder
  EnvVars env;                        // only for Spawn plans
  std::vector<std::string> before;    // the command split into program + arguments (empty = none)
  std::vector<std::string> after;
  bool runAsAdmin = false;            // only true on Windows, for a Spawn plan
  ProcessPriority priority = ProcessPriority::Normal;  // Normal everywhere but Windows
  WhilePlaying whilePlaying = WhilePlaying::Stay;
};

/// Applies the options to a plan. Open and External plans keep their target (Rancha cannot pass arguments to a file
/// or link the system opens) but still get the command before the game and the "while playing" choice; they get no
/// command after the game, because Rancha cannot tell when such a game closes. An Error plan runs nothing.
/// `withWine` = the plan already runs through Wine, so arguments and variables are left to the Wine options.
GameStart applyGameOptions(LaunchPlan plan, const GameOptions& options, Platform platform, bool withWine);

/// One Windows command line from separate arguments, quoted so that the program's C runtime splits it back into
/// exactly the same arguments (needed when starting a game as administrator, which takes a single text).
std::string windowsCommandLine(const std::vector<std::string>& args);

}  // namespace rancha
