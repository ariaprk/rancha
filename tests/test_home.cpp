#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/home.h"
#include "rancha/sample_library.h"

using namespace rancha;

namespace {
std::string namesAt(const std::vector<Item>& items, const std::vector<std::size_t>& indexes) {
  std::vector<std::string> out;
  for (const std::size_t i : indexes) out.push_back(items[i].id);
  return out.empty() ? std::string() : [&] {
    std::string joined = out[0];
    for (std::size_t k = 1; k < out.size(); ++k) joined += "," + out[k];
    return joined;
  }();
}
}  // namespace

void testHomeFeed() {
  const std::int64_t now = 1'700'000'000'000;
  const std::vector<Item> items = sampleItems(now);
  const ItemIndex byId = indexById(items);
  const HomeFeed feed = buildHomeFeed(items, byId);

  // Sample media: 7 games, 4 apps, 6 videos, 6 reading items, no music.
  CHECK(feed.total == 23);
  CHECK(feed.games == 7);
  CHECK(feed.apps == 4);
  CHECK(feed.videos == 6);
  CHECK(feed.reading == 6);
  CHECK(feed.music == 0);
  CHECK(feed.sections.size() == 5);
  CHECK(feed.sections[0].id == "games" && feed.sections[0].name == "Games");
  CHECK(feed.sections[0].count == 7);
  CHECK(feed.sections[1].id == "reading" && feed.sections[1].count == 6);
  CHECK(feed.sections[2].id == "video" && feed.sections[2].count == 6);
  CHECK(feed.sections[3].id == "apps" && feed.sections[3].count == 4);
  CHECK(feed.sections[4].id == "music" && feed.sections[4].count == 0);

  // Continue: only the opened, unfinished items; most recent first.
  CHECK(namesAt(items, feed.continueItems) == "starfall,blade-dawn-1,tidewater,skyward-s1e1");

  // Limits and done filtering on a small hand-made library.
  std::vector<Item> custom;
  auto add = [&](const std::string& id, ItemKind kind, std::int64_t created, std::optional<std::int64_t> opened,
                 bool done = false) {
    Item item;
    item.id = id;
    item.kind = kind;
    item.name = id;
    item.createdAt = created;
    item.lastOpenedAt = opened;
    item.isDone = done;
    custom.push_back(std::move(item));
  };
  add("old", ItemKind::Video, 100, std::nullopt);
  add("newest", ItemKind::Audio, 500, now - 1000);
  add("done", ItemKind::Readable, 400, now, true);
  add("game-a", ItemKind::Launchable, 300, std::nullopt);
  add("game-b", ItemKind::Launchable, 200, std::nullopt);
  add("game-c", ItemKind::Launchable, 150, std::nullopt);
  add("app-a", ItemKind::Launchable, 250, std::nullopt);
  // An Applications folder makes its launchables apps; others are games.
  Item apps;
  apps.id = "apps";
  apps.kind = ItemKind::Collection;
  apps.name = "Applications";
  custom.push_back(apps);
  for (Item& item : custom)
    if (item.id == "app-a") item.parentId = "apps";

  const ItemIndex customById = indexById(custom);
  const HomeFeed limited = buildHomeFeed(custom, customById, 2, 3);
  CHECK(limited.total == 7);
  CHECK(limited.games == 3 && limited.apps == 1 && limited.videos == 1 && limited.reading == 1 && limited.music == 1);
  // Continue skips "done" and limits to 2, newest opened first.
  CHECK(namesAt(custom, limited.continueItems) == "newest");
  // Recently added is newest createdAt first, capped at 3.
  CHECK(namesAt(custom, limited.recentlyAdded) == "newest,done,game-a");
}
