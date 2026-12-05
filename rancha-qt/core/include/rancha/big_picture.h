#pragma once
// BIG PICTURE (R7): the cross menu shown full-screen for a controller or the keyboard.
//
// Port of the Electron app's src/renderer/src/lib/bigPicture.ts. Plain functions over a list
// of items, with no screen code, so the rules (categories, folder lists, favorites, recent,
// labels) can be tested without Qt.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/item.h"

namespace rancha {

enum class BigPictureCategoryKind { Favorites, Recent, Section, Desktop };

const char* toString(BigPictureCategoryKind kind);
BigPictureCategoryKind bigPictureCategoryKindFromString(std::string_view text);  // unknown -> Desktop

struct BigPictureCategory {
  std::string id;    // "favorites" | "recent" | "desktop" | the section item's id
  BigPictureCategoryKind kind = BigPictureCategoryKind::Desktop;
  std::string label;
  std::optional<std::string> sectionId;  // the top-level collection this category shows (sections only)
  bool operator==(const BigPictureCategory&) const = default;
};

/// How many items "Recent" shows.
inline constexpr std::size_t kBigPictureRecentLimit = 30;

/// The category strip: Favorites, Recent, every top-level collection, then Desktop.
std::vector<BigPictureCategory> buildBigPictureCategories(const std::vector<Item>& items);

/// Looks a category up by its id (for a QML call that only knows the id).
std::optional<BigPictureCategory> findBigPictureCategory(const std::vector<BigPictureCategory>& categories,
                                                         std::string_view id);

/// The items of a category (folderId = none) or of a folder opened inside it. Positions in `items`.
std::vector<std::size_t> bigPictureList(const std::vector<Item>& items, const BigPictureCategory& category,
                                        std::optional<std::string> folderId);

/// How far through a comic the reader got, as "37%" (empty when not started or finished).
std::string bigPictureProgressText(const Item& item);

/// The small kind label ("Collection" with its child count, "Game / App", "Video", ...).
std::string bigPictureKindLabel(const Item& item, int childCount);

/// Wraps an index around a list of `length` entries (empty -> 0).
std::size_t wrapIndex(std::ptrdiff_t index, std::size_t length);

/// Keeps an index inside 0 .. length-1 (empty -> 0).
std::size_t clampIndex(std::ptrdiff_t index, std::size_t length);

}  // namespace rancha
