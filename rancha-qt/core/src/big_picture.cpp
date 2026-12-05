#include "rancha/big_picture.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "rancha/natural_compare.h"

namespace rancha {
namespace {

// The Electron app's folders: the user's own order, then oldest first.
bool folderBefore(const Item& a, const Item& b) {
  if (a.sortOrder != b.sortOrder) return a.sortOrder < b.sortOrder;
  if (a.createdAt != b.createdAt) return a.createdAt < b.createdAt;
  return a.id < b.id;
}

std::vector<std::size_t> childrenInFolder(const std::vector<Item>& items, std::string_view parentId) {
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    const auto& parent = items[i].parentId;
    if (parent && *parent == parentId) out.push_back(i);
  }
  std::stable_sort(out.begin(), out.end(),
                   [&](std::size_t a, std::size_t b) { return folderBefore(items[a], items[b]); });
  return out;
}

}  // namespace

const char* toString(BigPictureCategoryKind kind) {
  switch (kind) {
    case BigPictureCategoryKind::Favorites: return "favorites";
    case BigPictureCategoryKind::Recent: return "recent";
    case BigPictureCategoryKind::Section: return "section";
    case BigPictureCategoryKind::Desktop: return "desktop";
  }
  return "desktop";
}

BigPictureCategoryKind bigPictureCategoryKindFromString(std::string_view text) {
  if (text == "favorites") return BigPictureCategoryKind::Favorites;
  if (text == "recent") return BigPictureCategoryKind::Recent;
  if (text == "section") return BigPictureCategoryKind::Section;
  return BigPictureCategoryKind::Desktop;
}

std::vector<BigPictureCategory> buildBigPictureCategories(const std::vector<Item>& items) {
  std::vector<std::size_t> sections;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (!items[i].parentId && items[i].kind == ItemKind::Collection) sections.push_back(i);
  }
  std::stable_sort(sections.begin(), sections.end(),
                   [&](std::size_t a, std::size_t b) { return folderBefore(items[a], items[b]); });

  std::vector<BigPictureCategory> out;
  out.push_back({"favorites", BigPictureCategoryKind::Favorites, "Favorites", std::nullopt});
  out.push_back({"recent", BigPictureCategoryKind::Recent, "Recent", std::nullopt});
  out.reserve(sections.size() + 3);
  for (std::size_t i : sections) {
    out.push_back({items[i].id, BigPictureCategoryKind::Section, items[i].name, items[i].id});
  }
  out.push_back({"desktop", BigPictureCategoryKind::Desktop, "Desktop", std::nullopt});
  return out;
}

std::optional<BigPictureCategory> findBigPictureCategory(const std::vector<BigPictureCategory>& categories,
                                                         std::string_view id) {
  for (const auto& category : categories)
    if (category.id == id) return category;
  return std::nullopt;
}

std::vector<std::size_t> bigPictureList(const std::vector<Item>& items, const BigPictureCategory& category,
                                        std::optional<std::string> folderId) {
  if (folderId && !folderId->empty()) return childrenInFolder(items, *folderId);

  switch (category.kind) {
    case BigPictureCategoryKind::Favorites: {
      std::vector<std::size_t> out;
      for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].isFavorite && items[i].kind != ItemKind::Collection) out.push_back(i);
      std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) {
        const int c = naturalCompare(items[a].name, items[b].name);
        return c != 0 ? c < 0 : items[a].id < items[b].id;
      });
      return out;
    }
    case BigPictureCategoryKind::Recent: {
      std::vector<std::size_t> out;
      for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].lastOpenedAt && items[i].kind != ItemKind::Collection) out.push_back(i);
      std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) {
        const auto x = items[a].lastOpenedAt.value_or(0);
        const auto y = items[b].lastOpenedAt.value_or(0);
        if (x != y) return x > y;
        return items[a].id < items[b].id;
      });
      if (out.size() > kBigPictureRecentLimit) out.resize(kBigPictureRecentLimit);
      return out;
    }
    case BigPictureCategoryKind::Section:
      if (category.sectionId && !category.sectionId->empty()) return childrenInFolder(items, *category.sectionId);
      return {};
    case BigPictureCategoryKind::Desktop:
      return {};
  }
  return {};
}

std::string bigPictureProgressText(const Item& item) {
  if (!item.progress || *item.progress <= 0.0 || *item.progress >= 1.0) return {};
  const int percent = static_cast<int>(std::lround(*item.progress * 100.0));
  return std::to_string(percent) + "%";
}

std::string bigPictureKindLabel(const Item& item, int childCount) {
  switch (item.kind) {
    case ItemKind::Collection:
      return std::to_string(childCount) + (childCount == 1 ? " item" : " items");
    case ItemKind::Launchable: return "Game / App";
    case ItemKind::Video: return "Video";
    case ItemKind::Readable: return "Reading";
    case ItemKind::Audio: return "Music";
  }
  return {};
}

std::size_t wrapIndex(std::ptrdiff_t index, std::size_t length) {
  if (length == 0) return 0;
  const auto n = static_cast<std::ptrdiff_t>(length);
  return static_cast<std::size_t>(((index % n) + n) % n);
}

std::size_t clampIndex(std::ptrdiff_t index, std::size_t length) {
  if (length == 0) return 0;
  if (index < 0) return 0;
  const auto last = static_cast<std::ptrdiff_t>(length - 1);
  return static_cast<std::size_t>(index > last ? last : index);
}

}  // namespace rancha
