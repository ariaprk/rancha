#include "rancha/anticheat.h"

#include <cctype>

#include <nlohmann/json.hpp>

namespace rancha {

namespace {

std::string stringField(const nlohmann::json& obj, const char* key) {
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_string()) return {};
  return it->get<std::string>();
}

}  // namespace

std::vector<AntiCheatEntry> parseAntiCheatList(const std::string& json) {
  std::vector<AntiCheatEntry> out;
  const nlohmann::json doc = nlohmann::json::parse(json, nullptr, false);
  if (doc.is_discarded() || !doc.is_array()) return out;
  out.reserve(doc.size());
  for (const auto& item : doc) {
    if (!item.is_object()) continue;
    AntiCheatEntry entry;
    entry.name = stringField(item, "name");
    entry.status = stringField(item, "status");
    if (entry.name.empty() || entry.status.empty()) continue;
    entry.slug = stringField(item, "slug");
    const auto cheats = item.find("anticheats");
    if (cheats != item.end() && cheats->is_array())
      for (const auto& c : *cheats)
        if (c.is_string() && !c.get<std::string>().empty()) entry.antiCheats.push_back(c.get<std::string>());
    const auto stores = item.find("storeIds");
    if (stores != item.end() && stores->is_object()) {
      const auto steam = stores->find("steam");
      if (steam != stores->end()) {
        if (steam->is_string()) entry.steamId = steam->get<std::string>();
        else if (steam->is_number_unsigned()) entry.steamId = std::to_string(steam->get<unsigned long long>());
      }
    }
    out.push_back(std::move(entry));
  }
  return out;
}

std::string antiCheatKey(const std::string& name) {
  std::string key;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x80 && std::isalnum(u)) key += static_cast<char>(std::tolower(u));
  }
  return key;
}

std::optional<AntiCheatEntry> findAntiCheat(const std::vector<AntiCheatEntry>& list, const std::string& name,
                                            const std::string& steamId) {
  if (!steamId.empty())
    for (const auto& e : list)
      if (e.steamId == steamId) return e;
  const std::string key = antiCheatKey(name);
  if (key.size() < 3) return std::nullopt;
  for (const auto& e : list)
    if (antiCheatKey(e.name) == key) return e;
  return std::nullopt;
}

bool antiCheatBlocks(const std::string& status) {
  return status == "Broken" || status == "Denied" || status == "Planned";
}

}  // namespace rancha
