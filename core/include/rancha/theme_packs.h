#pragma once

// Theme packs: a folder with a pack.json describing one or more looks and the preview pictures the Store shows.
//
//   {
//     "format": 1,
//     "name": "Rancha",
//     "author": "Rancha",
//     "description": "...",
//     "variants": [
//       {
//         "id": "dark", "name": "Dark", "dark": true, "preview": "preview-dark.png",
//         "ambientStrength": 0.36,
//         "colors": {
//           "bg": "#0f1524", "surface": "#182136", "surface2": "#202c46",
//           "text": "#e9eefb", "textDim": "#98a7c9", "border": "#a6beff26",
//           "glass": "#11192cb3", "glassOff": "#151d30f7", "glassStrong": "#0f16278a",
//           "glassBorder": "#bed6ff2e", "sidebar": "#0e1524d6", "topBar": "#ffffff0a",
//           "card": "#ffffff0e", "pill": "#ffffff13",
//           "lightCenter": "#6882c42b", "shadeBottom": "#02050e75"
//         }
//       }
//     ]
//   }
//
// Colors are "#rrggbb" (opaque) or "#rrggbbaa" (with alpha). "glassOff" and "glassStrong" may be left out; they
// are derived from "glass". An optional "accent": "#rrggbb" fixes the accent (and optional "accentFrom"/"accentTo"
// fix its gradient); without it the user's accent color is used. Preview pictures are plain file names in the pack's
// own folder (.png, .jpg, .jpeg, .webp or .svg).
// An optional "buttonLook" in a variant (next to "ambientStrength") picks the look of buttons: "flat" (the default)
// or "aero". Any other name makes the pack invalid. An optional "cardLook" (same names) picks the look of cards and
// covers, and "surfaceLook" picks the look of dialogs, menus and panels. See docs/THEME_STYLES.md.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/theme.h"

namespace rancha {

inline constexpr const char* kDefaultThemePack = "rancha";
inline constexpr const char* kDefaultThemeVariant = "dark";
inline constexpr int kThemePackFormat = 3;
inline constexpr unsigned long long kThemeAssetLimit = 8ULL * 1024 * 1024;  // one font or picture of a pack, at most 8 MB
inline constexpr unsigned long long kThemePackJsonLimit = 64ULL * 1024;
inline constexpr unsigned long long kThemePreviewLimit = 4ULL * 1024 * 1024;

// A pack's folder name: 1-64 of a-z 0-9 - _ (the same rule as sound packs; safe in every path).
bool validThemePackId(std::string_view id);
// A variant name: 1-32 of a-z 0-9 - _.
bool validThemeVariantId(std::string_view id);
// A preview picture a pack may use: no folders, not hidden, an image extension.
bool validThemePreviewFileName(std::string_view name);

struct ThemeVariant {
  std::string id;
  std::string name;
  bool isDark = true;
  std::string preview;  // file name in the pack's folder; may be empty
  ThemeDesign design;
};

struct ThemeAsset {
  std::string path;  // relative path inside the pack folder, for example "fonts/Selawik-Regular.ttf"
  unsigned long long size = 0;  // bytes, as listed in the store catalog
  std::string sha256;  // 64 lowercase hex digits
};

struct ThemePack {
  std::string id;  // the folder name
  std::string name;
  std::string author;
  std::string description;
  std::string minRancha;  // oldest Rancha version that can use this pack; empty for legacy packs
  std::vector<ThemeAsset> assets;  // format 3: fonts and pictures the pack ships with (each checked by sha256)
  std::vector<ThemeVariant> variants;
};

// Reads a pack.json. `error` (if given) says why when nothing is returned.
// Format 2 packs carry "minRancha" (the oldest Rancha release that has every panel/setting the theme expects);
// older Rancha builds reject format 2 with "This theme pack is for a newer Rancha.", so they cannot install a
// theme made for a newer version. Legacy format 1 packs (Rancha's own pack, or an already-installed pack) are
// still accepted and have no minimum version.
std::optional<ThemePack> parseThemePack(std::string_view id, std::string_view json, std::string* error = nullptr);

// True when `appVersion` is at least the pack's minRancha (or the pack has no minimum).
bool themePackCompatible(const ThemePack& pack, std::string_view appVersion);

}  // namespace rancha
