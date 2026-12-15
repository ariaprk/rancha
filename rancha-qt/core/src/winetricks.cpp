#include "rancha/winetricks.h"

#include <algorithm>
#include <filesystem>
#include <set>

#include "rancha/emulators.h"  // LaunchError

namespace rancha {

namespace {

std::string trimmed(std::string_view s) {
  const auto first = s.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) return {};
  const auto last = s.find_last_not_of(" \t\r\n");
  return std::string(s.substr(first, last - first + 1));
}

}  // namespace

bool isWinetricksVerb(std::string_view verb) {
  if (verb.empty() || verb.size() > kMaxVerbLength) return false;
  const auto first = static_cast<unsigned char>(verb.front());
  if (!((first >= 'a' && first <= 'z') || (first >= '0' && first <= '9'))) return false;
  for (const char c : verb) {
    const auto u = static_cast<unsigned char>(c);
    if (!((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u == '_' || u == '.' || u == '=' || u == '-'))
      return false;
  }
  return true;
}

std::vector<std::string> splitVerbs(std::string_view text) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  std::string word;
  const auto flush = [&] {
    if (!word.empty() && isWinetricksVerb(word) && out.size() < kMaxVerbs && seen.insert(word).second)
      out.push_back(word);
    word.clear();
  };
  for (const char c : text) {
    if (c == ' ' || c == ',' || c == '\t' || c == '\n' || c == '\r')
      flush();
    else
      word += c;
  }
  flush();
  return out;
}

std::vector<std::string> installedVerbs(std::string_view winetricksLog) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (start <= winetricksLog.size()) {
    const auto end = winetricksLog.find('\n', start);
    const std::string line =
        trimmed(winetricksLog.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
    if (isWinetricksVerb(line)) out.push_back(line);
    if (end == std::string_view::npos) break;
    start = end + 1;
  }
  return out;
}

std::vector<std::string> pendingVerbs(const std::vector<std::string>& wanted, std::string_view winetricksLog) {
  const auto done = installedVerbs(winetricksLog);
  const std::set<std::string> have(done.begin(), done.end());
  std::vector<std::string> out;
  for (const auto& v : wanted)
    if (isWinetricksVerb(v) && !have.count(v) && std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
  return out;
}

std::string protonToolBin(const WineBuild& build, const WineFs& fs, std::string_view tool) {
  // Joined with "/" by hand: std::filesystem would put "\" on Windows and the path would not match.
  const std::size_t cut = build.bin.find_last_of("/\\");
  const std::string dir = cut == std::string::npos ? std::string(".") : build.bin.substr(0, cut);
  for (const char* sub : {"files/bin", "dist/bin"}) {
    const std::string path = dir + "/" + sub + "/" + std::string(tool);
    if (fs.isFile && fs.isFile(path)) return path;
  }
  return {};
}

WinetricksRun buildWinetricksRun(const std::vector<std::string>& verbs, const WineBuild& build,
                                 const WineOptions& options, const std::string& prefix,
                                 const std::string& steamClient, const std::string& winetricks,
                                 const std::string& umuRun, const WineFs& fs) {
  std::vector<std::string> clean;
  for (const auto& v : verbs)
    if (isWinetricksVerb(v) && std::find(clean.begin(), clean.end(), v) == clean.end()) clean.push_back(v);
  if (clean.empty()) throw LaunchError("No winetricks verbs to install.");
  if (clean.size() > kMaxVerbs) clean.resize(kMaxVerbs);
  if (prefix.empty()) throw LaunchError("The game has no Wine prefix yet.");

  const bool umu = usesUmu(build, options, umuRun);
  WinetricksRun run;
  run.prefixFolder = winePrefixFolder(prefix, build, umu);
  run.env = wineEnv(build, options, prefix, steamClient, umu);
  if (umu) {
    // umu-run knows winetricks itself and uses the game's own Proton (PROTONPATH) and prefix.
    run.command = umuRun;
    run.args.push_back("winetricks");
  } else {
    if (winetricks.empty()) throw LaunchError("winetricks is not installed.");
    run.command = winetricks;
    std::string wine = build.bin;
    std::string wineserver = build.wineserver;
    if (build.kind == WineKind::Proton) {
      wine = protonToolBin(build, fs, "wine");
      if (wine.empty()) wine = protonToolBin(build, fs, "wine64");
      wineserver = protonToolBin(build, fs, "wineserver");
      if (wine.empty()) throw LaunchError("This Proton build has no wine program inside.");
    }
    run.env["WINE"] = wine;
    if (!wineserver.empty()) run.env["WINESERVER"] = wineserver;
    run.env["WINEPREFIX"] = run.prefixFolder;
  }
  run.args.push_back("-q");  // unattended: no dialogs
  for (const auto& v : clean) run.args.push_back(v);
  return run;
}

}  // namespace rancha
