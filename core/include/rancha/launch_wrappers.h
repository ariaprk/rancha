#pragma once
// LAUNCH WRAPPERS: the programs a game is started through on Linux, one tool per layer, and one frame limit per
// launch through exactly one limiter.
//
// Order, outermost first: gamescope, the user's own wrappers, MangoHud, GameMode, then the game's own command
// (umu-run, Proton or Wine). Every tool is optional and per game; a tool that is not installed is skipped with a
// note, never required. Written for Rancha (ideas only from Irori's runtime wrappers and frame_limit modules).
//
// Pure functions: the installed tools are passed in, so all of it is tested without touching the system.
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace rancha {

/// Which program applies the frame limit. Auto picks the best one this launch can use.
enum class FpsLimiter { Auto, Gamescope, MangoHud, Dxvk };

inline constexpr int kMaxFpsLimit = 1000;
inline constexpr int kMaxGamescopeSize = 16384;

/// A game's wrapper choices. All off by default.
struct WrapperOptions {
  bool gamescope = false;
  int gamescopeWidth = 0;       // output size (-W/-H), 0 = gamescope decides
  int gamescopeHeight = 0;
  int gamescopeGameWidth = 0;   // size the game renders at (-w/-h), 0 = same as output
  int gamescopeGameHeight = 0;
  bool gamescopeFullscreen = true;
  std::string gamescopeArgs;    // extra gamescope arguments, split like a command line
  bool mangohud = false;
  bool gamemode = false;
  std::string wrappers;         // the user's own wrapper command, e.g. "obs-gamecapture", split like a command line
  int fpsLimit = 0;             // 0 = no limit
  FpsLimiter limiter = FpsLimiter::Auto;
  bool operator==(const WrapperOptions&) const = default;
};

/// The tools found on this computer: their full paths, "" = not installed (always "" on Windows).
struct WrapperTools {
  std::string gamescope;
  std::string mangohud;
  std::string gamemode;  // gamemoderun
  bool operator==(const WrapperTools&) const = default;
};

struct FrameLimit {
  FpsLimiter by = FpsLimiter::Dxvk;  // never Auto
  int fps = 0;
  bool hiddenHud = false;            // MangoHud is loaded only to limit, with its overlay hidden
  bool operator==(const FrameLimit&) const = default;
};

/// Which limiter applies `options.fpsLimit` (none when there is no limit or nothing can apply it). `wine` = the game
/// runs through Wine or Proton, where DXVK and VKD3D read their frame-rate variables. Notes say why a choice changed.
std::optional<FrameLimit> resolveFrameLimit(const WrapperOptions& options, const WrapperTools& tools, bool wine,
                                            std::vector<std::string>* notes = nullptr);

/// A command to start, plus its variables.
struct WrappedLaunch {
  std::string command;
  std::vector<std::string> args;
  std::map<std::string, std::string> env;
  std::vector<std::string> notes;  // tools that were skipped and why, for the game's log
};

/// Wraps `inner` (command, args, env) in the chosen tools. `userKeys` = the variables the user set themselves; they
/// are never overwritten. `fsr`/`fsrStrength` = Wine's fullscreen FSR: inside gamescope it becomes gamescope's FSR, so
/// the picture is never upscaled twice.
WrappedLaunch wrapLaunch(WrappedLaunch inner, const std::set<std::string>& userKeys, const WrapperOptions& options,
                         const WrapperTools& tools, bool wine, bool fsr, int fsrStrength, bool hdr = false);

/// Reads/writes a limiter name ("auto", "gamescope", "mangohud", "dxvk"); unknown = Auto.
FpsLimiter fpsLimiterFromName(const std::string& name);
const char* fpsLimiterName(FpsLimiter limiter);

}  // namespace rancha
