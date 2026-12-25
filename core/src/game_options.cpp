#include "rancha/game_options.h"

#include "rancha/gaming_settings.h"

namespace rancha {

const char* toString(ProcessPriority priority) {
  switch (priority) {
    case ProcessPriority::High: return "high";
    case ProcessPriority::Low: return "low";
    case ProcessPriority::Normal: break;
  }
  return "normal";
}

const char* toString(WhilePlaying mode) {
  switch (mode) {
    case WhilePlaying::Stay: return "stay";
    case WhilePlaying::Close: return "close";
    case WhilePlaying::Tray: return "tray";
    case WhilePlaying::Minimize: break;
  }
  return "minimize";
}

std::optional<ProcessPriority> parsePriority(std::string_view text) {
  if (text == "normal") return ProcessPriority::Normal;
  if (text == "high") return ProcessPriority::High;
  if (text == "low") return ProcessPriority::Low;
  return std::nullopt;
}

std::optional<WhilePlaying> parseWhilePlaying(std::string_view text) {
  if (text == "minimize") return WhilePlaying::Minimize;
  if (text == "stay") return WhilePlaying::Stay;
  if (text == "close") return WhilePlaying::Close;
  if (text == "tray") return WhilePlaying::Tray;
  return std::nullopt;
}

namespace {

std::string textOf(const nlohmann::json& raw, const char* key, const std::string& fallback) {
  auto it = raw.find(key);
  if (it == raw.end() || !it->is_string()) return fallback;
  std::string text = it->get<std::string>();
  return text.size() <= kMaxCommandLength ? text : fallback;
}

bool flagOf(const nlohmann::json& raw, const char* key, bool fallback) {
  auto it = raw.find(key);
  return it != raw.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

// [["NAME", "value"], ...]; a later one with the same name replaces the earlier one but keeps its place.
std::vector<std::pair<std::string, std::string>> envOf(const nlohmann::json& raw,
                                                       const std::vector<std::pair<std::string, std::string>>& fallback) {
  std::vector<std::pair<std::string, std::string>> out;
  auto it = raw.find("env");
  if (it == raw.end() || !it->is_array()) return fallback;
  for (const auto& entry : *it) {
    if (!entry.is_array() || entry.size() != 2 || !entry[0].is_string() || !entry[1].is_string()) continue;
    std::string name = entry[0].get<std::string>();
    std::string value = entry[1].get<std::string>();
    if (!isEnvVarName(name) || value.size() > kMaxCommandLength) continue;
    bool replaced = false;
    for (auto& [key, old] : out) {
      if (key == name) {
        old = value;
        replaced = true;
        break;
      }
    }
    if (replaced) continue;
    if (out.size() >= kMaxEnvVars) continue;
    out.emplace_back(std::move(name), std::move(value));
  }
  return out;
}

}  // namespace

GameOptions sanitizeGameOptions(const nlohmann::json& raw, const GameOptions& base) {
  GameOptions options = base;
  if (!raw.is_object()) return options;
  options.args = textOf(raw, "args", base.args);
  options.workingDir = textOf(raw, "workingDir", base.workingDir);
  options.env = envOf(raw, base.env);
  options.beforeCommand = textOf(raw, "beforeCommand", base.beforeCommand);
  options.afterCommand = textOf(raw, "afterCommand", base.afterCommand);
  options.runAsAdmin = flagOf(raw, "runAsAdmin", base.runAsAdmin);
  if (auto it = raw.find("priority"); it != raw.end() && it->is_string())
    options.priority = parsePriority(it->get<std::string>()).value_or(base.priority);
  if (auto it = raw.find("whilePlaying"); it != raw.end() && it->is_string())
    options.whilePlaying = parseWhilePlaying(it->get<std::string>()).value_or(base.whilePlaying);
  return options;
}

nlohmann::ordered_json toJson(const GameOptions& options) {
  nlohmann::ordered_json env = nlohmann::ordered_json::array();
  for (const auto& [name, value] : options.env) env.push_back({name, value});
  return {
      {"args", options.args},
      {"workingDir", options.workingDir},
      {"env", env},
      {"beforeCommand", options.beforeCommand},
      {"afterCommand", options.afterCommand},
      {"runAsAdmin", options.runAsAdmin},
      {"priority", toString(options.priority)},
      {"whilePlaying", toString(options.whilePlaying)},
  };
}

GameStart applyGameOptions(LaunchPlan plan, const GameOptions& options, Platform platform, bool withWine) {
  GameStart start;
  const bool spawn = plan.type == LaunchPlan::Type::Spawn;
  if (spawn) {
    if (!withWine) {
      for (auto& arg : tokenize(options.args)) plan.args.push_back(std::move(arg));
      for (const auto& [name, value] : options.env) start.env[name] = value;
    }
  }
  // The game's own folder is the default (planLaunch gives Spawn plans the program's folder and Windows Open
  // plans the target file's folder); an explicit Working folder replaces it for both.
  if (!options.workingDir.empty() && (spawn || plan.type == LaunchPlan::Type::Open)) plan.cwd = options.workingDir;
  if (plan.type != LaunchPlan::Type::Error) start.before = tokenize(options.beforeCommand);
  if (spawn) start.after = tokenize(options.afterCommand);
  const bool windows = platform == Platform::Windows;
  start.runAsAdmin = windows && spawn && options.runAsAdmin;
  start.priority = windows ? options.priority : ProcessPriority::Normal;
  start.whilePlaying = options.whilePlaying;
  start.plan = std::move(plan);
  return start;
}

std::string windowsCommandLine(const std::vector<std::string>& args) {
  std::string out;
  for (const std::string& arg : args) {
    if (!out.empty()) out += ' ';
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) {
      out += arg;
      continue;
    }
    out += '"';
    std::size_t slashes = 0;
    for (char c : arg) {
      if (c == '\\') {
        ++slashes;
        continue;
      }
      // backslashes are only special right before a quote
      out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
      slashes = 0;
      out += c;
    }
    out.append(slashes * 2, '\\');  // so the closing quote stays a quote
    out += '"';
  }
  return out;
}

}  // namespace rancha
