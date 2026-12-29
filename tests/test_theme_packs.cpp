#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

#include <nlohmann/json.hpp>

#include "check.h"
#include "rancha/color.h"
#include "rancha/theme.h"
#include "rancha/theme_packs.h"

using namespace rancha;
using nlohmann::json;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 0.002; }
bool sameRgb(const Rgba& c, int r, int g, int b) { return c.r == r && c.g == g && c.b == b; }

json colorsJson() {
  return json{{"bg", "#102030"}, {"surface", "#111111"}, {"surface2", "#222222"}, {"text", "#ffffff"},
              {"textDim", "#aaaaaa"}, {"border", "#ffffff33"}, {"glass", "#00000080"},
              {"glassBorder", "#ffffff40"}, {"sidebar", "#000000aa"}, {"topBar", "#00000022"},
              {"card", "#ffffff11"}, {"pill", "#ffffff22"}, {"lightCenter", "#ffffff10"},
              {"shadeBottom", "#00000044"}};
}

json packJson(const json& variants) {
  return json{{"name", "P"}, {"variants", variants}};
}

json darkVariant() {
  return json{{"id", "dark"}, {"dark", true}, {"colors", colorsJson()}};
}

std::string readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

void testThemePacks() {
  // Folder names, variant names and preview file names
  CHECK(validThemePackId("rancha") && validThemePackId("win-xp_98") && validThemePackId(std::string(64, 'a')));
  CHECK(!validThemePackId("") && !validThemePackId("..") && !validThemePackId("a/b") && !validThemePackId("Big"));
  CHECK(!validThemePackId("theme.json") && !validThemePackId(std::string(65, 'a')));
  CHECK(validThemeVariantId("dark") && validThemeVariantId("ios-6_blue") && validThemeVariantId(std::string(32, 'a')));
  CHECK(!validThemeVariantId("") && !validThemeVariantId("Dark") && !validThemeVariantId("../x"));
  CHECK(!validThemeVariantId(std::string(33, 'a')));
  CHECK(validThemePreviewFileName("preview.png") && validThemePreviewFileName("DARK.JPG") &&
        validThemePreviewFileName("a.jpeg") && validThemePreviewFileName("a.webp") && validThemePreviewFileName("a.svg"));
  CHECK(!validThemePreviewFileName(".png") && !validThemePreviewFileName(".hidden.png") &&
        !validThemePreviewFileName("../a.png") && !validThemePreviewFileName("sub/a.png") &&
        !validThemePreviewFileName("C:a.png") && !validThemePreviewFileName("a.gif") &&
        !validThemePreviewFileName("a.web") && !validThemePreviewFileName("a.png "));

  const std::string good = R"({
    "format": 1,
    "name": "Aurora",
    "author": "Aria",
    "description": "A test theme",
    "variants": [
      {
        "id": "night", "name": "Night", "dark": true, "preview": "Preview.PNG",
        "ambientStrength": 2,
        "accent": "#ff0000", "accentFrom": "#00ff00", "accentTo": "#0000ff",
        "colors": {
          "bg": "#102030", "surface": "#111111", "surface2": "#222222",
          "text": "#ffffff", "textDim": "#aaaaaa", "border": "#ffffff33",
          "glass": "#00000080", "glassBorder": "#ffffff40", "sidebar": "#000000aa",
          "topBar": "#00000022", "card": "#ffffff11", "pill": "#ffffff22",
          "lightCenter": "#ffffff10", "shadeBottom": "#00000044"
        }
      },
      {
        "id": "day", "dark": false,
        "colors": {
          "bg": "#ffffff", "surface": "#eeeeee", "surface2": "#dddddd",
          "text": "#000000", "textDim": "#444444", "border": "#00000022",
          "glass": "#ffffffcc", "glassOff": "#fffffff7", "glassStrong": "#ffffff7a",
          "glassBorder": "#ffffffcc", "sidebar": "#ffffffaa", "topBar": "#ffffff88",
          "card": "#ffffff99", "pill": "#00000011", "lightCenter": "#ffffff10",
          "shadeBottom": "#00000022"
        }
      }
    ]
  })";

  // A good pack
  std::string error = "old";
  auto pack = parseThemePack("aurora", good, &error);
  CHECK(pack.has_value() && error.empty());
  if (pack) {
    CHECK(pack->id == "aurora" && pack->name == "Aurora" && pack->author == "Aria" && pack->description == "A test theme");
    CHECK(pack->variants.size() == 2);
    if (pack->variants.size() == 2) {
      const ThemeVariant& night = pack->variants[0];
      CHECK(night.id == "night" && night.name == "Night" && night.isDark && night.preview == "Preview.PNG");
      const ThemeDesign& d = night.design;
      CHECK(d.isDark && sameRgb(d.bg, 0x10, 0x20, 0x30) && sameRgb(d.text, 255, 255, 255) &&
            sameRgb(d.textDim, 0xaa, 0xaa, 0xaa));
      CHECK(near(d.border.a, 0x33 / 255.0) && near(d.glass.a, 0x80 / 255.0) && near(d.sidebar.a, 0xaa / 255.0));
      CHECK(d.ambientStrength == 1.0);  // clamped
      // glassOff / glassStrong come from glass when the pack leaves them out
      CHECK(near(d.glassOff.a, 0.97) && near(d.glassStrong.a, 0x80 / 255.0 * 0.76));
      CHECK(sameRgb(d.glassOff, 0, 0, 0) && sameRgb(d.glassStrong, 0, 0, 0));
      CHECK(d.hasAccent && sameRgb(d.accent, 255, 0, 0) && sameRgb(d.accentFrom, 0, 255, 0) &&
            sameRgb(d.accentTo, 0, 0, 255));

      const ThemeVariant& day = pack->variants[1];
      CHECK(day.id == "day" && day.name == "day" && !day.isDark && day.preview.empty());  // name falls back to id
      CHECK(sameRgb(day.design.bg, 255, 255, 255) && near(day.design.glassOff.a, 0xf7 / 255.0) &&
            near(day.design.glassStrong.a, 0x7a / 255.0));
      CHECK(!day.design.hasAccent && near(day.design.ambientStrength, 0.3));  // default when left out
    }
  }

  // Version-gated packs (format 2): minRancha is required and decides compatibility with the running app
  json gated = packJson(json::array({darkVariant()}));
  gated["format"] = 2;
  gated["minRancha"] = "9.0.0";
  auto future = parseThemePack("aurora", gated.dump(), &error);
  CHECK(future.has_value() && error.empty() && future->minRancha == "9.0.0");
  if (future) {
    CHECK(!themePackCompatible(*future, "2.2.5"));
    CHECK(!themePackCompatible(*future, "8.9.9"));
    CHECK(themePackCompatible(*future, "9.0.0"));
    CHECK(themePackCompatible(*future, "9.1.0"));
  }
  if (pack) CHECK(themePackCompatible(*pack, "0.0.1"));  // legacy format 1 / no minRancha: always usable
  gated["minRancha"] = "v2.2.5";
  auto gatedV = parseThemePack("aurora", gated.dump(), &error);
  CHECK(gatedV.has_value() && gatedV->minRancha == "2.2.5" && themePackCompatible(*gatedV, "2.2.5"));
  gated["minRancha"] = "2.2.5";
  auto gatedOk = parseThemePack("aurora", gated.dump(), &error);
  CHECK(gatedOk.has_value() && gatedOk->minRancha == "2.2.5" && themePackCompatible(*gatedOk, "2.2.5"));
  gated.erase("minRancha");
  CHECK(!parseThemePack("aurora", gated.dump(), &error).has_value() && !error.empty());
  gated["minRancha"] = "not a version";
  CHECK(!parseThemePack("aurora", gated.dump(), &error).has_value());
  gated["minRancha"] = 224;
  CHECK(!parseThemePack("aurora", gated.dump(), &error).has_value());
  // A legacy format 1 pack may still carry minRancha; it is read and checked too
  json legacyMin = packJson(json::array({darkVariant()}));
  legacyMin["minRancha"] = "9.0.0";
  auto legacyFuture = parseThemePack("aurora", legacyMin.dump(), &error);
  CHECK(legacyFuture.has_value() && !themePackCompatible(*legacyFuture, "2.2.5"));

  // Format 3 assets: a font or picture with its size and sha256 (the store checks them before install)
  json asset = {{"path", "fonts/Selawik-Regular.ttf"}, {"size", 1234}, {"sha256", std::string(64, 'a')}};
  json withAssets = packJson(json::array({darkVariant()}));
  withAssets["format"] = 3;
  withAssets["minRancha"] = "2.2.5";
  withAssets["assets"] = json::array({asset});
  auto assetsOk = parseThemePack("aurora", withAssets.dump(), &error);
  CHECK(assetsOk.has_value() && assetsOk->assets.size() == 1 && assetsOk->assets[0].size == 1234);
  auto assetRejected = [&](json a) {
    json p = withAssets;
    p["assets"] = json::array({a});
    return !parseThemePack("aurora", p.dump(), &error).has_value();
  };
  CHECK(assetRejected({{"path", "../evil.ttf"}, {"size", 1}, {"sha256", std::string(64, 'a')}}));
  CHECK(assetRejected({{"path", "fonts/a.exe"}, {"size", 1}, {"sha256", std::string(64, 'a')}}));
  CHECK(assetRejected({{"path", "fonts/a.ttf"}, {"size", 0}, {"sha256", std::string(64, 'a')}}));
  CHECK(assetRejected({{"path", "fonts/a.ttf"}, {"size", 1}, {"sha256", "ABC"}}));
  json noFormat = withAssets;
  noFormat["format"] = 2;
  CHECK(!parseThemePack("aurora", noFormat.dump(), &error).has_value());

  // Bad packs
  CHECK(!parseThemePack("Bad Id", good, &error).has_value() && !error.empty());
  CHECK(!parseThemePack("p", "not json", &error).has_value() && !error.empty());
  CHECK(!parseThemePack("p", "[1, 2]").has_value());
  CHECK(!parseThemePack("p", R"({"format": 4, "name": "P", "variants": []})").has_value());
  CHECK(!parseThemePack("p", R"({"format": "1", "name": "P"})").has_value());
  CHECK(!parseThemePack("p", R"({"format": 0, "name": "P"})").has_value());
  CHECK(!parseThemePack("p", R"({"format": 1, "variants": []})").has_value());  // no name
  CHECK(!parseThemePack("p", R"({"name": "P"})").has_value());
  CHECK(!parseThemePack("p", packJson(json::object()).dump()).has_value());
  CHECK(!parseThemePack("p", packJson(json::array()).dump()).has_value());
  CHECK(!parseThemePack("p", packJson(json::array({1})).dump()).has_value());
  CHECK(parseThemePack("p", packJson(json::array({darkVariant()})).dump()).has_value());

  auto badVariant = [](const json& patch) {
    json v = darkVariant();
    for (auto it = patch.begin(); it != patch.end(); ++it) v[it.key()] = it.value();
    return packJson(json::array({v})).dump();
  };
  CHECK(!parseThemePack("p", badVariant({{"id", "Dark"}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"id", ""}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"preview", "../x.png"}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"preview", "x.gif"}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"ambientStrength", "high"}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"accent", "#ff000080"}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"accent", "red"}})).has_value());
  CHECK(!parseThemePack("p", badVariant({{"accent", "#ff0000"}, {"accentFrom", "bad"}})).has_value());
  CHECK(parseThemePack("p", badVariant({{"ambientStrength", -3}, {"preview", "x.webp"}}))->variants[0].design.ambientStrength == 0.0);

  // Required fields of a variant
  json noDark = darkVariant();
  noDark.erase("dark");
  CHECK(!parseThemePack("p", packJson(json::array({noDark})).dump()).has_value());
  CHECK(!parseThemePack("p", badVariant({{"dark", "yes"}})).has_value());
  json noId = darkVariant();
  noId.erase("id");
  CHECK(!parseThemePack("p", packJson(json::array({noId})).dump()).has_value());

  // Duplicated variant ids
  json twin = darkVariant();
  twin["id"] = "dark";
  CHECK(!parseThemePack("p", packJson(json::array({darkVariant(), twin})).dump()).has_value());
  twin["id"] = "light";
  CHECK(parseThemePack("p", packJson(json::array({darkVariant(), twin})).dump()).has_value());

  // Color fields: all required, valid formats; optional glassOff / glassStrong must be valid when present
  for (const char* key : {"bg", "surface", "surface2", "text", "textDim", "border", "glass", "glassBorder",
                          "sidebar", "topBar", "card", "pill", "lightCenter", "shadeBottom"}) {
    json c = colorsJson();
    c.erase(key);
    json v = darkVariant();
    v["colors"] = c;
    CHECK(!parseThemePack("p", packJson(json::array({v})).dump()).has_value());
    c[key] = "#12345";
    v["colors"] = c;
    CHECK(!parseThemePack("p", packJson(json::array({v})).dump()).has_value());
    c[key] = "#gggggg";
    v["colors"] = c;
    CHECK(!parseThemePack("p", packJson(json::array({v})).dump()).has_value());
  }
  for (const char* key : {"glassOff", "glassStrong"}) {
    json c = colorsJson();
    c[key] = "not-a-color";
    json v = darkVariant();
    v["colors"] = c;
    CHECK(!parseThemePack("p", packJson(json::array({v})).dump()).has_value());
  }

  // Long text is clipped without breaking a UTF-8 character
  std::string longName;
  for (int i = 0; i < 80; ++i) longName += "ب";
  json longPack = packJson(json::array({darkVariant()}));
  longPack["name"] = longName;
  auto cut = parseThemePack("p", longPack.dump());
  CHECK(cut && cut->name.size() <= 100 && cut->name.size() >= 99);

  // makePalette with a pack design: the pack's colors, fixed accent (when set), the user's shape / motion / glow switches
  if (pack && pack->variants.size() == 2) {
    ThemeSettings s;
    s.accent = "#6c8cff";
    s.corners = CornerStyle::Round;
    s.motion = MotionLevel::Off;
    s.glass = GlassLevel::Normal;
    Palette p = makePalette(s, pack->variants[0].design);
    CHECK(p.isDark && sameRgb(p.bg, 0x10, 0x20, 0x30) && sameRgb(p.surface, 0x11, 0x11, 0x11) &&
          sameRgb(p.text, 255, 255, 255) && sameRgb(p.card, 255, 255, 255) && near(p.card.a, 0x11 / 255.0));
    CHECK(sameRgb(p.accent, 255, 0, 0) && sameRgb(p.accentFrom, 0, 255, 0) && sameRgb(p.accentTo, 0, 0, 255));
    CHECK(p.ambientStrength == 1.0 && p.radius == 22 && p.radiusSmall == 14 && p.fastMs == 0 && p.blurK == 1.0);
    s.glass = GlassLevel::Strong;
    CHECK(near(makePalette(s, pack->variants[0].design).glass.a, 0x80 / 255.0 * 0.76));
    s.glass = GlassLevel::Off;
    CHECK(near(makePalette(s, pack->variants[0].design).glass.a, 0.97));
    s.ambientGlow = false;
    CHECK(makePalette(s, pack->variants[0].design).ambientStrength == 0.0);
    // A pack without a fixed accent uses the user's accent and its gradient
    ThemeSettings blue;
    blue.accent = "#6c8cff";
    Palette day = makePalette(blue, pack->variants[1].design);
    CHECK(!day.isDark && sameRgb(day.bg, 255, 255, 255) && sameRgb(day.accent, 0x6c, 0x8c, 0xff) &&
          toHex(day.accentFrom) == "#8fb0ff" && toHex(day.accentTo) == "#5a63ff");
    CHECK(day.radius == 12 && day.radiusSmall == 8 && near(day.ambientStrength, 0.3));
  }

#ifdef RANCHA_PROJECT_SOURCE_DIR
  // Rancha's own pack (the file that is compiled into the app's resources): Dark and Light with their previews.
  const std::string base = std::string(RANCHA_PROJECT_SOURCE_DIR) + "/app/themes/rancha/";
  auto builtin = parseThemePack("rancha", readFile(base + "pack.json"), &error);
  CHECK(builtin.has_value() && error.empty());
  if (builtin) {
    CHECK(builtin->name == "Rancha" && builtin->author == "Rancha" && builtin->variants.size() == 2);
    if (builtin->variants.size() == 2) {
      const ThemeVariant& dark = builtin->variants[0];
      const ThemeVariant& light = builtin->variants[1];
      CHECK(dark.id == "dark" && dark.name == "Dark" && dark.isDark && dark.preview == "preview-dark.png");
      CHECK(light.id == "light" && light.name == "Light" && !light.isDark && light.preview == "preview-light.png");
      CHECK(sameRgb(dark.design.bg, 0x19, 0x19, 0x1c) && sameRgb(dark.design.surface, 0x18, 0x21, 0x36) &&
            sameRgb(dark.design.surface2, 0x20, 0x2c, 0x46) && sameRgb(dark.design.text, 0xe9, 0xee, 0xfb) &&
            sameRgb(dark.design.textDim, 0x98, 0xa7, 0xc9));
      CHECK(sameRgb(light.design.bg, 0xe3, 0xea, 0xf8) && sameRgb(light.design.surface, 255, 255, 255) &&
            sameRgb(light.design.surface2, 0xe9, 0xef, 0xfb) && sameRgb(light.design.text, 0x19, 0x23, 0x3f) &&
            sameRgb(light.design.textDim, 0x5b, 0x68, 0x87));
      CHECK(!dark.design.hasAccent && !light.design.hasAccent);
      CHECK(near(dark.design.ambientStrength, 0.11) && near(light.design.ambientStrength, 0.28));

      // With default settings, Rancha's pack gives the same palette as the built-in Dark/Light themes.
      ThemeSettings def;
      Palette pd = makePalette(def);
      Palette fromPack = makePalette(def, dark.design);
      CHECK(fromPack.isDark == pd.isDark && sameRgb(fromPack.bg, pd.bg.r, pd.bg.g, pd.bg.b) &&
            sameRgb(fromPack.surface, pd.surface.r, pd.surface.g, pd.surface.b) &&
            sameRgb(fromPack.text, pd.text.r, pd.text.g, pd.text.b) &&
            sameRgb(fromPack.accent, pd.accent.r, pd.accent.g, pd.accent.b));
      CHECK(near(fromPack.glass.a, pd.glass.a) && near(fromPack.sidebar.a, pd.sidebar.a) &&
            near(fromPack.card.a, pd.card.a) && near(fromPack.pill.a, pd.pill.a) &&
            near(fromPack.topBar.a, pd.topBar.a) && near(fromPack.border.a, pd.border.a));
      CHECK(near(fromPack.ambientStrength, pd.ambientStrength) && fromPack.radius == pd.radius &&
            fromPack.radiusSmall == pd.radiusSmall);

      ThemeSettings defLight;
      defLight.mode = ThemeMode::Light;
      Palette pl = makePalette(defLight);
      Palette lightPack = makePalette(defLight, light.design);
      CHECK(lightPack.isDark == pl.isDark && sameRgb(lightPack.bg, pl.bg.r, pl.bg.g, pl.bg.b) &&
            sameRgb(lightPack.text, pl.text.r, pl.text.g, pl.text.b));
      CHECK(near(lightPack.glass.a, pl.glass.a) && near(lightPack.sidebar.a, pl.sidebar.a) &&
            near(lightPack.card.a, pl.card.a) && near(lightPack.pill.a, pl.pill.a) &&
            near(lightPack.topBar.a, pl.topBar.a) && near(lightPack.ambientStrength, pl.ambientStrength));

      // The preview pictures named in the manifest are next to it
      CHECK(!readFile(base + dark.preview).empty() && !readFile(base + light.preview).empty());
    }
  }
#endif
}
