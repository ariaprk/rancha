#include <string>
#include <vector>

#include "check.h"
#include "rancha/big_picture.h"
#include "rancha/sample_library.h"

using namespace rancha;

namespace {
std::vector<std::string> names(const std::vector<Item>& items, const std::vector<std::size_t>& indexes) {
  std::vector<std::string> out;
  for (const std::size_t i : indexes) out.push_back(items[i].name);
  return out;
}
std::size_t indexOf(const std::vector<Item>& items, const std::string& id) {
  for (std::size_t i = 0; i < items.size(); ++i)
    if (items[i].id == id) return i;
  return items.size();
}
}  // namespace

void testBigPicture() {
  const std::int64_t now = 1'700'000'000'000;
  const std::vector<Item> items = sampleItems(now);
  const auto categories = buildBigPictureCategories(items);

  // Favorites, Recent, the five sections (in the user's own order), then Desktop.
  CHECK(categories.size() == 8);
  CHECK(categories.front().id == "favorites" && categories.front().kind == BigPictureCategoryKind::Favorites);
  CHECK(categories[1].id == "recent");
  CHECK(categories[2].label == "Games" && categories[2].sectionId == std::optional<std::string>("games"));
  CHECK(categories[6].label == "Music");
  CHECK(categories.back().id == "desktop" && categories.back().kind == BigPictureCategoryKind::Desktop);
  CHECK(std::string(toString(categories[2].kind)) == "section");
  CHECK(bigPictureCategoryKindFromString("recent") == BigPictureCategoryKind::Recent);
  CHECK(bigPictureCategoryKindFromString("nope") == BigPictureCategoryKind::Desktop);
  CHECK(findBigPictureCategory(categories, "games").has_value());
  CHECK(!findBigPictureCategory(categories, "nope").has_value());

  // Favorites: every non-folder favorite, by name (natural order).
  const auto favorites = findBigPictureCategory(categories, "favorites");
  CHECK(favorites.has_value());
  CHECK(names(items, bigPictureList(items, *favorites, std::nullopt)) ==
        (std::vector<std::string>{"Moonlit Vale", "Starfall Chronicles"}));

  // Recent: most recently opened first, folders left out, at most 30.
  const auto recent = findBigPictureCategory(categories, "recent");
  CHECK(recent.has_value());
  CHECK(names(items, bigPictureList(items, *recent, std::nullopt)) ==
        (std::vector<std::string>{"Starfall Chronicles", "Volume 1", "Tidewater", "Episode 1"}));

  // A section without a folder shows the top-level children in the user's order.
  const auto games = findBigPictureCategory(categories, "games");
  CHECK(games.has_value());
  CHECK(names(items, bigPictureList(items, *games, std::nullopt)) ==
        (std::vector<std::string>{"RPG", "Strategy", "Neon Drift", "Puzzle Orchard"}));
  // A folder opened inside the category shows that folder.
  CHECK(names(items, bigPictureList(items, *games, std::string("games-rpg"))) ==
        (std::vector<std::string>{"Starfall Chronicles", "Ember Keep", "Moonlit Vale"}));
  // Desktop itself holds one virtual row, not items.
  const auto desktop = findBigPictureCategory(categories, "desktop");
  CHECK(desktop.has_value());
  CHECK(bigPictureList(items, *desktop, std::nullopt).empty());

  // Progress text: hidden before the start and at the end.
  Item progress = items[indexOf(items, "blade-dawn-1")];
  progress.progress = 0.0;
  CHECK(bigPictureProgressText(progress).empty());
  progress.progress = 0.375;
  CHECK(bigPictureProgressText(progress) == "38%");
  progress.progress = 1.0;
  CHECK(bigPictureProgressText(progress).empty());

  // Kind labels.
  const Item folder = items[indexOf(items, "games-rpg")];
  CHECK(bigPictureKindLabel(folder, 0) == "0 items");
  CHECK(bigPictureKindLabel(folder, 1) == "1 item");
  CHECK(bigPictureKindLabel(folder, 3) == "3 items");
  CHECK(bigPictureKindLabel(items[indexOf(items, "starfall")], 0) == "Game / App");
  CHECK(bigPictureKindLabel(items[indexOf(items, "skyward-s1e1")], 0) == "Video");
  CHECK(bigPictureKindLabel(items[indexOf(items, "blade-dawn-1")], 0) == "Reading");

  // Index helpers.
  CHECK(wrapIndex(0, 0) == 0);
  CHECK(wrapIndex(-1, 5) == 4 && wrapIndex(7, 5) == 2);
  CHECK(clampIndex(-4, 5) == 0 && clampIndex(9, 5) == 4 && clampIndex(2, 0) == 0);

  // Recent is capped.
  std::vector<Item> many;
  for (int i = 0; i < 40; ++i) {
    Item item;
    item.id = "recent-" + std::to_string(i);
    item.kind = ItemKind::Video;
    item.name = "Video " + std::to_string(i);
    item.lastOpenedAt = now - i * 1000;
    many.push_back(std::move(item));
  }
  const auto manyCategories = buildBigPictureCategories(many);
  const auto manyRecent = findBigPictureCategory(manyCategories, "recent");
  CHECK(manyRecent.has_value());
  const auto list = bigPictureList(many, *manyRecent, std::nullopt);
  CHECK(list.size() == kBigPictureRecentLimit);
  CHECK(many[list.front()].id == "recent-0" && many[list.back()].id == "recent-29");
}
