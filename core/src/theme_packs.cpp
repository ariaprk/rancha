#include "rancha/theme_packs.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>

#include <nlohmann/json.hpp>

#include "rancha/app_update.h"

namespace rancha {
namespace {

using json = nlohmann::json;

std::string clip(std::string text, std::size_t max) {
  if (text.size() <= max) return text;
  std::size_t n = max;
  while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
  text.resize(n);
  return text;
}

std::string textOf(const json& object, const char* key, std::size_t max) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_string()) return {};
  return clip(it->get<std::string>(), max);
}

// An asset path inside the pack: relative, no "..", no backslash or drive colon, no hidden name, and a picture or font extension.
bool validThemeAssetPath(const std::string& p) {
  if (p.empty() || p.size() > 128 || p.front() == '/' || p.front() == '.') return false;
  for (const char c : p) {
    if (c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20) return false;
  }
  if (p.find("..") != std::string::npos) return false;
  for (const char* ext : {".ttf", ".otf", ".png", ".jpg", ".jpeg", ".webp", ".svg"}) {
    const std::string e(ext);
    if (p.size() <= e.size()) continue;
    bool same = true;
    for (std::size_t i = 0; i < e.size() && same; ++i) {
      const std::size_t at = p.size() - e.size() + i;
      same = std::tolower(static_cast<unsigned char>(p[at])) == e[i];
    }
    if (same) return true;
  }
  return false;
}

bool validSha256(const std::string& text) {
  return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
  });
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::optional<Rgba> parseColor(std::string_view text) {
  if (text.size() != 7 && text.size() != 9) return std::nullopt;
  if (text.front() != '#') return std::nullopt;
  int v[8];
  for (std::size_t i = 1; i < text.size(); ++i) {
    v[i - 1] = hexDigit(text[i]);
    if (v[i - 1] < 0) return std::nullopt;
  }
  Rgba c;
  c.r = static_cast<std::uint8_t>(v[0] * 16 + v[1]);
  c.g = static_cast<std::uint8_t>(v[2] * 16 + v[3]);
  c.b = static_cast<std::uint8_t>(v[4] * 16 + v[5]);
  c.a = text.size() == 9 ? double(v[6] * 16 + v[7]) / 255.0 : 1.0;
  return c;
}

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool readColor(const json& colors, const char* key, Rgba& out, std::string& error) {
  const auto it = colors.find(key);
  if (it == colors.end() || !it->is_string()) {
    error = std::string("\"colors\" has no \"") + key + "\".";
    return false;
  }
  const auto parsed = parseColor(it->get_ref<const std::string&>());
  if (!parsed) {
    error = std::string("\"colors.") + key + "\" must be a color like #rrggbb or #rrggbbaa.";
    return false;
  }
  out = *parsed;
  return true;
}

Rgba withAlpha(const Rgba& c, double alpha) {
  Rgba out = c;
  out.a = alpha;
  return out;
}

// Reads the optional "style" object of a variant: font family, radii, border width, spacing, text sizes and
// control heights. Values are clamped to sane ranges. Returns the reason when a value is wrong, or "" when all is fine.
std::string readStyle(const json& style, ThemeDesign& d) {
  const auto number = [](const json& object, const char* key, double low, double high, double& out) -> std::string {
    const auto it = object.find(key);
    if (it == object.end()) return {};
    if (!it->is_number() || !std::isfinite(it->get<double>())) return std::string(key) + " must be a number.";
    out = std::clamp(it->get<double>(), low, high);
    return {};
  };
  const auto optionalNumber = [&number](const json& object, const char* key, double low, double high,
                                        std::optional<double>& out) -> std::string {
    double v = 0;
    const std::string why = number(object, key, low, high, v);
    if (!why.empty()) return why;
    if (object.find(key) != object.end()) out = v;
    return {};
  };

  const auto font = style.find("fontFamily");
  if (font != style.end()) {
    if (!font->is_string()) return "fontFamily must be the name of an installed font, as text.";
    const std::string name = font->get<std::string>();
    const bool ok = !name.empty() && name.size() <= 64 && std::all_of(name.begin(), name.end(), [](char c) {
      const auto u = static_cast<unsigned char>(c);
      return std::isalnum(u) || u >= 0x80 || c == ' ' || c == '-' || c == '_' || c == '.';
    });
    if (!ok) return "fontFamily can only use letters, digits, spaces and - _ . (up to 64 characters).";
    d.fontFamily = name;
  }
  if (auto w = optionalNumber(style, "radius", 0, 32, d.radius); !w.empty()) return w;
  if (auto w = optionalNumber(style, "radiusSmall", 0, 32, d.radiusSmall); !w.empty()) return w;
  if (auto w = number(style, "borderWidth", 0, 4, d.borderWidth); !w.empty()) return w;

  const auto spacing = style.find("spacing");
  if (spacing != style.end()) {
    if (!spacing->is_object()) return "spacing must be an object (xs, sm, md, lg, xl).";
    if (auto w = number(*spacing, "xs", 0, 64, d.spacing.xs); !w.empty()) return w;
    if (auto w = number(*spacing, "sm", 0, 64, d.spacing.sm); !w.empty()) return w;
    if (auto w = number(*spacing, "md", 0, 64, d.spacing.md); !w.empty()) return w;
    if (auto w = number(*spacing, "lg", 0, 64, d.spacing.lg); !w.empty()) return w;
    if (auto w = number(*spacing, "xl", 0, 64, d.spacing.xl); !w.empty()) return w;
  }
  const auto text = style.find("text");
  if (text != style.end()) {
    if (!text->is_object()) return "text must be an object (small, body).";
    if (auto w = number(*text, "small", 6, 40, d.type.small); !w.empty()) return w;
    if (auto w = number(*text, "body", 6, 40, d.type.body); !w.empty()) return w;
  }
  const auto controls = style.find("controls");
  if (controls != style.end()) {
    if (!controls->is_object()) return "controls must be an object (buttonSmall, button).";
    if (auto w = number(*controls, "buttonSmall", 16, 80, d.controls.buttonSmall); !w.empty()) return w;
    if (auto w = number(*controls, "button", 16, 80, d.controls.button); !w.empty()) return w;
  }
  return {};
}

}  // namespace

bool validThemePackId(std::string_view id) {
  if (id.empty() || id.size() > 64) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

bool validThemeVariantId(std::string_view id) {
  if (id.empty() || id.size() > 32) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

bool validThemePreviewFileName(std::string_view name) {
  if (name.size() < 5 || name.size() > 128 || name.front() == '.') return false;
  for (const char c : name) {
    if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20) return false;
  }
  const std::string end = lower(name.substr(name.size() - 5));
  const std::string end4 = lower(name.substr(name.size() - 4));
  return end4 == ".png" || end4 == ".jpg" || end4 == ".svg" || end == ".jpeg" || end == ".webp";
}

std::optional<ThemePack> parseThemePack(std::string_view id, std::string_view text, std::string* error) {
  const auto fail = [error](std::string why) -> std::optional<ThemePack> {
    if (error) *error = std::move(why);
    return std::nullopt;
  };
  if (!validThemePackId(id)) return fail("The folder name can only have a-z, 0-9, - and _.");
  const json doc = json::parse(text.begin(), text.end(), nullptr, false);
  if (!doc.is_object()) return fail("pack.json is not a JSON object.");

  const auto format = doc.find("format");
  if (format != doc.end() && (!format->is_number_integer() || format->get<long long>() < 1))
    return fail("\"format\" must be a whole number.");
  if (format != doc.end() && format->get<long long>() > kThemePackFormat)
    return fail("This theme pack is for a newer Rancha.");
  const bool versionGated = format != doc.end() && format->get<long long>() >= 2;

  ThemePack pack;
  pack.id = std::string(id);
  pack.name = textOf(doc, "name", 100);
  pack.author = textOf(doc, "author", 100);
  pack.description = textOf(doc, "description", 400);
  if (pack.name.empty()) return fail("pack.json has no \"name\".");

  const auto minRancha = doc.find("minRancha");
  if (minRancha != doc.end()) {
    if (!minRancha->is_string() || !isValidVersion(minRancha->get_ref<const std::string&>()))
      return fail("\"minRancha\" must be a Rancha version like 2.2.4.");
    pack.minRancha = normalizedVersion(minRancha->get_ref<const std::string&>());
  }
  if (versionGated && pack.minRancha.empty())
    return fail("Format 2 packs need \"minRancha\": the oldest Rancha version that can use this theme.");

  const auto variants = doc.find("variants");
  if (variants == doc.end() || !variants->is_array() || variants->empty())
    return fail("pack.json has no \"variants\".");

  for (const auto& value : *variants) {
    if (!value.is_object()) return fail("A variant in \"variants\" is not an object.");
    ThemeVariant variant;
    const auto vid = value.find("id");
    if (vid == value.end() || !vid->is_string() || !validThemeVariantId(vid->get_ref<const std::string&>()))
      return fail("A variant has no valid \"id\" (a-z, 0-9, - and _).");
    variant.id = vid->get<std::string>();
    for (const ThemeVariant& other : pack.variants)
      if (other.id == variant.id) return fail("Two variants have the same id \"" + variant.id + "\".");
    variant.name = textOf(value, "name", 60);
    if (variant.name.empty()) variant.name = variant.id;
    const auto dark = value.find("dark");
    if (dark == value.end() || !dark->is_boolean())
      return fail("Variant \"" + variant.id + "\" has no \"dark\" (true or false).");
    variant.isDark = dark->get<bool>();
    const auto preview = value.find("preview");
    if (preview != value.end() && preview->is_string()) {
      const std::string file = preview->get<std::string>();
      if (!validThemePreviewFileName(file))
        return fail("Variant \"" + variant.id + "\" has a preview file name that cannot be used.");
      variant.preview = file;
    }

    const auto colors = value.find("colors");
    if (colors == value.end() || !colors->is_object())
      return fail("Variant \"" + variant.id + "\" has no \"colors\".");
    ThemeDesign& d = variant.design;
    d.isDark = variant.isDark;
    std::string why;
    if (!readColor(*colors, "bg", d.bg, why) || !readColor(*colors, "surface", d.surface, why) ||
        !readColor(*colors, "surface2", d.surface2, why) || !readColor(*colors, "text", d.text, why) ||
        !readColor(*colors, "textDim", d.textDim, why) || !readColor(*colors, "border", d.border, why) ||
        !readColor(*colors, "glass", d.glass, why) || !readColor(*colors, "glassBorder", d.glassBorder, why) ||
        !readColor(*colors, "sidebar", d.sidebar, why) || !readColor(*colors, "topBar", d.topBar, why) ||
        !readColor(*colors, "card", d.card, why) || !readColor(*colors, "pill", d.pill, why) ||
        !readColor(*colors, "lightCenter", d.lightCenter, why) ||
        !readColor(*colors, "shadeBottom", d.shadeBottom, why)) {
      return fail("Variant \"" + variant.id + "\": " + why);
    }
    const auto glassOff = colors->find("glassOff");
    if (glassOff != colors->end()) {
      if (!readColor(*colors, "glassOff", d.glassOff, why))
        return fail("Variant \"" + variant.id + "\": " + why);
    } else {
      d.glassOff = withAlpha(d.glass, 0.97);
    }
    const auto glassStrong = colors->find("glassStrong");
    if (glassStrong != colors->end()) {
      if (!readColor(*colors, "glassStrong", d.glassStrong, why))
        return fail("Variant \"" + variant.id + "\": " + why);
    } else {
      d.glassStrong = withAlpha(d.glass, std::clamp(d.glass.a * 0.76, 0.30, 0.80));
    }

    const auto ambient = value.find("ambientStrength");
    if (ambient != value.end()) {
      if (!ambient->is_number() || !std::isfinite(ambient->get<double>()))
        return fail("Variant \"" + variant.id + "\": \"ambientStrength\" must be a number.");
      d.ambientStrength = std::clamp(ambient->get<double>(), 0.0, 1.0);
    }

    const auto look = value.find("buttonLook");
    if (look != value.end()) {
      std::string names;
      for (const std::string& known : buttonLookNames()) names += (names.empty() ? "" : ", ") + known;
      if (!look->is_string()) return fail("Variant \"" + variant.id + "\": \"buttonLook\" must be one of " + names + ".");
      const std::string name = look->get<std::string>();
      if (sanitizeButtonLook(name) != name)
        return fail("Variant \"" + variant.id + "\": \"buttonLook\" must be one of " + names + ".");
      d.buttonLook = name;
    }

    const auto cardLook = value.find("cardLook");
    if (cardLook != value.end()) {
      std::string names;
      for (const std::string& known : cardLookNames()) names += (names.empty() ? "" : ", ") + known;
      if (!cardLook->is_string()) return fail("Variant \"" + variant.id + "\": \"cardLook\" must be one of " + names + ".");
      const std::string name = cardLook->get<std::string>();
      if (sanitizeCardLook(name) != name)
        return fail("Variant \"" + variant.id + "\": \"cardLook\" must be one of " + names + ".");
      d.cardLook = name;
    }

    const auto surfaceLook = value.find("surfaceLook");
    if (surfaceLook != value.end()) {
      std::string names;
      for (const std::string& known : surfaceLookNames()) names += (names.empty() ? "" : ", ") + known;
      if (!surfaceLook->is_string()) return fail("Variant \"" + variant.id + "\": \"surfaceLook\" must be one of " + names + ".");
      const std::string name = surfaceLook->get<std::string>();
      if (sanitizeSurfaceLook(name) != name)
        return fail("Variant \"" + variant.id + "\": \"surfaceLook\" must be one of " + names + ".");
      d.surfaceLook = name;
    }

    const auto accent = value.find("accent");
    if (accent != value.end()) {
      if (!accent->is_string() || accent->get_ref<const std::string&>().size() != 7)
        return fail("Variant \"" + variant.id + "\": \"accent\" must be #rrggbb.");
      const auto parsed = parseColor(accent->get_ref<const std::string&>());
      if (!parsed) return fail("Variant \"" + variant.id + "\": \"accent\" must be #rrggbb.");
      d.hasAccent = true;
      d.accent = *parsed;
      const AccentGradient gradient = accentGradient(toHex(*parsed));
      d.accentFrom = gradient.from;
      d.accentTo = gradient.to;
      for (const char* key : {"accentFrom", "accentTo"}) {
        const auto item = value.find(key);
        if (item == value.end()) continue;
        if (!item->is_string()) return fail("Variant \"" + variant.id + "\": \"" + key + "\" must be a color.");
        const auto c = parseColor(item->get_ref<const std::string&>());
        if (!c) return fail("Variant \"" + variant.id + "\": \"" + key + "\" must be #rrggbb or #rrggbbaa.");
        if (std::string(key) == "accentFrom") d.accentFrom = *c; else d.accentTo = *c;
      }
    }
    const auto style = value.find("style");
    if (style != value.end()) {
      if (!style->is_object()) return fail("Variant " + variant.id + ": style must be an object.");
      const std::string styleWhy = readStyle(*style, d);
      if (!styleWhy.empty()) return fail("Variant " + variant.id + ": " + styleWhy);
    }
    pack.variants.push_back(std::move(variant));
  }
  const auto assets = doc.find("assets");
  if (assets != doc.end()) {
    if (format == doc.end() || format->get<long long>() < 3) return fail("\"assets\" needs \"format\": 3.");
    if (!assets->is_array()) return fail("\"assets\" must be a list.");
    for (const auto& item : *assets) {
      if (!item.is_object()) return fail("An asset in \"assets\" is not an object.");
      ThemeAsset asset;
      const auto path = item.find("path");
      if (path == item.end() || !path->is_string() || !validThemeAssetPath(path->get_ref<const std::string&>()))
        return fail("An asset has no valid \"path\" (a file in the pack folder: .ttf, .otf, .png, .jpg, .webp or .svg).");
      asset.path = path->get<std::string>();
      const auto size = item.find("size");
      if (size == item.end() || !size->is_number_unsigned() || size->get<unsigned long long>() == 0 ||
          size->get<unsigned long long>() > kThemeAssetLimit)
        return fail("Asset \"" + asset.path + "\" needs a \"size\" in bytes (1 to 8 MB).");
      asset.size = size->get<unsigned long long>();
      const auto sha = item.find("sha256");
      if (sha == item.end() || !sha->is_string() || !validSha256(sha->get_ref<const std::string&>()))
        return fail("Asset \"" + asset.path + "\" needs a \"sha256\" (64 lowercase hex digits).");
      asset.sha256 = sha->get<std::string>();
      for (const ThemeAsset& other : pack.assets)
        if (other.path == asset.path) return fail("Two assets have the same path.");
      pack.assets.push_back(std::move(asset));
    }
  }
  if (error) error->clear();
  return pack;
}

bool themePackCompatible(const ThemePack& pack, std::string_view appVersion) {
  if (pack.minRancha.empty()) return true;
  return compareVersions(pack.minRancha, appVersion) <= 0;
}

}  // namespace rancha
