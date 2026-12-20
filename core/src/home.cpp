#include "rancha/home.h"

#include <algorithm>
#include <unordered_map>

#include "rancha/launch.h"
#include "rancha/library_view.h"

namespace rancha {
namespace {

int countMediaInside(const std::unordered_map<std::string, std::vector<std::size_t>>& children,
                     const std::vector<Item>& items, const std::string& id) {
  int count = 0;
  const auto found = children.find(id);
  if (found == children.end()) return 0;
  for (const std::size_t child : found->second) {
    if (items[child].kind != ItemKind::Collection) ++count;
    else count += countMediaInside(children, items, items[child].id);
  }
  return count;
}

}  // namespace

HomeFeed buildHomeFeed(const std::vector<Item>& items, const ItemIndex& byId, std::size_t continueLimit,
                       std::size_t addedLimit) {
  HomeFeed feed;

  std::unordered_map<std::string, std::vector<std::size_t>> children;
  for (std::size_t i = 0; i < items.size(); ++i) {
    const Item& item = items[i];
    if (item.kind == ItemKind::Collection) {
      if (item.parentId) children[*item.parentId].push_back(i);
      continue;
    }
    ++feed.total;
    switch (item.kind) {
      case ItemKind::Launchable:
        if (opensGameScreen(items, byId, item)) ++feed.games;
        else ++feed.apps;
        break;
      case ItemKind::Video: ++feed.videos; break;
      case ItemKind::Readable: ++feed.reading; break;
      case ItemKind::Audio: ++feed.music; break;
      case ItemKind::Collection: break;
    }
  }
  // Children of every folder, including folders that contain media directly.
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (items[i].kind != ItemKind::Collection && items[i].parentId) children[*items[i].parentId].push_back(i);
  }

  // Top-level collections in the user's order, with how many media items they hold.
  for (const std::size_t at : childrenOf(items, "", SortMode::Custom)) {
    const Item& item = items[at];
    if (item.kind != ItemKind::Collection) continue;
    HomeSection section;
    section.id = item.id;
    section.name = item.name;
    section.hue = item.hue;
    section.count = countMediaInside(children, items, item.id);
    feed.sections.push_back(std::move(section));
  }

  // Continue: opened, unfinished media, most recently opened first.
  for (std::size_t i = 0; i < items.size(); ++i) {
    const Item& item = items[i];
    if (item.kind == ItemKind::Collection || item.isDone || !item.lastOpenedAt) continue;
    feed.continueItems.push_back(i);
  }
  std::stable_sort(feed.continueItems.begin(), feed.continueItems.end(), [&](std::size_t a, std::size_t b) {
    const auto x = items[a].lastOpenedAt.value_or(0);
    const auto y = items[b].lastOpenedAt.value_or(0);
    if (x != y) return x > y;
    return items[a].id < items[b].id;
  });
  if (feed.continueItems.size() > continueLimit) feed.continueItems.resize(continueLimit);

  // Recently added: newest non-folder items first.
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (items[i].kind == ItemKind::Collection) continue;
    feed.recentlyAdded.push_back(i);
  }
  std::stable_sort(feed.recentlyAdded.begin(), feed.recentlyAdded.end(), [&](std::size_t a, std::size_t b) {
    if (items[a].createdAt != items[b].createdAt) return items[a].createdAt > items[b].createdAt;
    return items[a].id < items[b].id;
  });
  if (feed.recentlyAdded.size() > addedLimit) feed.recentlyAdded.resize(addedLimit);

  return feed;
}

}  // namespace rancha
