// The storage layout (see core/include/rancha/data_paths.h): everything lives in ~/Rancha, the app's own
// files and caches in ~/Rancha/.data, and the old config / data / cache folders are moved there once.
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <nlohmann/json.hpp>

#include "check.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"

namespace fs = std::filesystem;

namespace {

void writeFile(const fs::path& file, const std::string& body) {
  fs::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << body;
}

std::string readFile(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

void testDataPaths() {
  using rancha::appDataFolder;
#ifdef _WIN32
  CHECK(appDataFolder(fs::path("C:/Users/a/AppData/Roaming"), std::nullopt, std::nullopt) == fs::path("C:/Users/a/AppData/Roaming"));
  CHECK(appDataFolder(std::nullopt, fs::path("x"), fs::path("y")).empty());
#else
  CHECK(appDataFolder(std::nullopt, std::nullopt, fs::path("/home/a")) == fs::path("/home/a/.config"));
  CHECK(appDataFolder(std::nullopt, fs::path("/xdg"), fs::path("/home/a")) == fs::path("/xdg"));
  CHECK(appDataFolder(std::nullopt, fs::path(""), fs::path("/home/a")) == fs::path("/home/a/.config"));  // empty = not set
  CHECK(appDataFolder(fs::path("C:/ignored"), std::nullopt, std::nullopt).empty());
#endif
  const rancha::DataPaths paths{fs::path("/d/Rancha/.data")};
  CHECK(paths.library() == fs::path("/d/Rancha/.data/library.db"));
  CHECK(paths.settings() == fs::path("/d/Rancha/.data/settings.json"));
  CHECK(paths.covers() == fs::path("/d/Rancha/.data/covers"));
  CHECK(paths.backups() == fs::path("/d/Rancha/.data/backups"));
  CHECK(paths.videoSettings() == fs::path("/d/Rancha/.data/video-settings.json"));
  CHECK(paths.videoProgress() == fs::path("/d/Rancha/.data/video-progress.json"));
  CHECK(paths.videoProfiles() == fs::path("/d/Rancha/.data/video-profiles.json"));
  CHECK(paths.subtitles() == fs::path("/d/Rancha/.data/subtitles"));
  CHECK(paths.logs() == fs::path("/d/Rancha/.data/logs"));
  CHECK(paths.themes() == fs::path("/d/Rancha/.data/themes"));
  CHECK(paths.sounds() == fs::path("/d/Rancha/.data/sounds"));
  CHECK(paths.tools() == fs::path("/d/Rancha/.data/tools"));
  CHECK(paths.prefixes() == fs::path("/d/Rancha/.data/prefixes"));
  CHECK(paths.storeCache() == fs::path("/d/Rancha/.data/store-cache"));
  CHECK(paths.storePreviews() == fs::path("/d/Rancha/.data/store-cache/previews"));
  CHECK(paths.cache() == fs::path("/d/Rancha/.data/cache"));
  CHECK(paths.videoPreviews() == fs::path("/d/Rancha/.data/cache/previews"));
  CHECK(paths.notificationCovers() == fs::path("/d/Rancha/.data/cache/notification-covers"));
  CHECK(std::string(rancha::kAppId) == "rancha");
  // The real folder of this PC ends in ".../.data" (inside the Rancha folder).
  CHECK(rancha::dataPaths().root.filename() == fs::path(".data"));
  CHECK(rancha::ranchaFolder().filename() == fs::path("Rancha"));

  // ---- the one-time migration from the old XDG / AppData folders
  const fs::path base =
      fs::temp_directory_path() / ("rancha-data-paths-" + std::to_string(std::random_device{}()));
  std::error_code ec;
  fs::remove_all(base, ec);
  const fs::path oldConfig = base / "oldconfig";
  const fs::path oldData = base / "olddata";
  const fs::path oldCache = base / "oldcache";
  const fs::path newRoot = base / "Rancha" / ".data";
  writeFile(oldConfig / "library.db", "db");
  const nlohmann::json legacySettings{
      {"uiScale", 125},
      {"tools", rancha::utf8Of(oldData / "tools" / "retroarch")},
  };
  writeFile(oldConfig / "settings.json", legacySettings.dump());
  writeFile(oldConfig / "themes" / "inside.json", "{}");
  writeFile(oldData / "tools" / "retroarch" / "core.dll", "core");
  writeFile(oldData / "themes" / "t1.json", "{}");
  writeFile(oldData / "store-cache" / "previews" / "p.jpg", "p");
  writeFile(oldData / "previews" / "v.jpg", "v");
  writeFile(oldCache / "previews" / "v2.jpg", "v2");
  writeFile(oldCache / "notification-covers" / "n.jpg", "n");

  const std::size_t moved =
      rancha::migrateLegacyFolders(oldConfig, {oldData}, {oldCache}, newRoot);
  CHECK(moved > 0);
  CHECK(fs::exists(newRoot / "library.db"));
  CHECK(fs::exists(newRoot / "themes" / "inside.json"));
  CHECK(fs::exists(newRoot / "tools" / "retroarch" / "core.dll"));
  CHECK(fs::exists(newRoot / "themes" / "t1.json"));
  CHECK(fs::exists(newRoot / "store-cache" / "previews" / "p.jpg"));
  CHECK(fs::exists(newRoot / "cache" / "previews" / "v.jpg"));
  CHECK(fs::exists(newRoot / "cache" / "previews" / "v2.jpg"));
  CHECK(fs::exists(newRoot / "cache" / "notification-covers" / "n.jpg"));
  CHECK(!fs::exists(oldConfig));
  CHECK(!fs::exists(oldData / "tools"));
  CHECK(!fs::exists(oldCache / "previews" / "v2.jpg"));
  const auto settings = nlohmann::json::parse(readFile(newRoot / "settings.json"), nullptr, false);
  CHECK(settings.is_object());
  CHECK(settings.value("uiScale", 0) == 125);
  CHECK(settings.value("tools", std::string()) == rancha::utf8Of(newRoot / "tools" / "retroarch"));
  // A second run has nothing left to move.
  CHECK(rancha::migrateLegacyFolders(oldConfig, {oldData}, {oldCache}, newRoot) == 0);

  // ---- conflicting files in the destination are never overwritten; the old copy stays where it was
  const fs::path conflictOld = base / "conflict-old";
  const fs::path conflictNew = base / "conflict-new";
  writeFile(conflictOld / "settings.json", "old");
  writeFile(conflictOld / "only-old.json", "old-only");
  writeFile(conflictNew / "settings.json", "new");
  rancha::migrateLegacyFolders(conflictOld, {}, {}, conflictNew);
  CHECK(readFile(conflictNew / "settings.json") == "new");
  CHECK(readFile(conflictOld / "settings.json") == "old");
  CHECK(fs::exists(conflictNew / "only-old.json"));
  CHECK(!fs::exists(conflictOld / "only-old.json"));

  fs::remove_all(base, ec);
}
