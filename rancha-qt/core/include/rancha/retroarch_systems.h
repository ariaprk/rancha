// The consoles of Settings > Emulators (R10f). The user picks a console ("Sega Genesis"), not an emulator:
// Rancha then offers the emulators that play it, and for RetroArch picks and downloads the right libretro
// core, so nobody has to know what "genesis_plus_gx" means.
// The idea of a console list comes from Irori; this list and code are Rancha's own.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace rancha {

struct RetroArchSystem {
  std::string id;                      // "genesis"
  std::string name;                    // "Genesis / Mega Drive"
  std::string maker;                   // "Sega" (for grouping in the list)
  std::vector<std::string> cores;      // libretro core ids, the recommended one first; empty = RetroArch cannot
  std::vector<std::string> emulators;  // emulator presets that play it on their own (see emulators.h), best first
};

/// Every console Rancha knows, grouped by maker.
const std::vector<RetroArchSystem>& retroArchSystems();

/// nullptr = unknown id.
const RetroArchSystem* findRetroArchSystem(std::string_view id);

/// The core to download for a console. "" = unknown console, or one RetroArch does not play.
std::string recommendedCoreFor(std::string_view systemId);

/// The consoles a core plays (their ids, in list order). Empty = a core Rancha has no console for.
std::vector<std::string> systemsOfCore(std::string_view core);

}  // namespace rancha
