#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "rancha/item.h"
#include "rancha/library_query.h"

namespace rancha {

// One top-level collection as the Home page sees it: its name and how many media items live inside it
// (collections themselves are not counted).
struct HomeSection {
  std::string id;
  std::string name;
  int hue = 0;
  int count = 0;
};

// Everything the Spotlight Home page needs, built from the library on each refresh:
//  - continueItems: non-folder items that were opened and are not marked done, newest first
//  - recentlyAdded: the newest non-folder items (by createdAt), newest first
//  - counts: media totals split by what the user calls them (games, apps, videos, reading, music)
struct HomeFeed {
  std::vector<HomeSection> sections;
  std::vector<std::size_t> continueItems;
  std::vector<std::size_t> recentlyAdded;
  int total = 0;  // non-folder items in the whole library
  int games = 0;
  int apps = 0;
  int videos = 0;
  int reading = 0;
  int music = 0;
};

HomeFeed buildHomeFeed(const std::vector<Item>& items, const ItemIndex& byId, std::size_t continueLimit = 8,
                       std::size_t addedLimit = 12);

}  // namespace rancha
