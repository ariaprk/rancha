#include "check.h"
#include "rancha/theme.h"
#include "rancha/theme_packs.h"

using namespace rancha;

void testThemeTokens() {
  // The new tokens default to today's values, also for a palette made without a pack design.
  ThemeSettings settings;
  const Palette plain = makePalette(settings);
  CHECK(plain.borderWidth == 1.0);
  CHECK(plain.spacing.xs == 4 && plain.spacing.sm == 8 && plain.spacing.md == 12);
  CHECK(plain.spacing.lg == 16 && plain.spacing.xl == 24);

  // A pack design that does not set them keeps the defaults.
  const ThemeDesign empty;
  const Palette fromDesign = makePalette(settings, empty);
  CHECK(fromDesign.borderWidth == plain.borderWidth);
  CHECK(fromDesign.spacing.md == plain.spacing.md);

  // A design that sets them passes them through; shape and motion still come from the user's settings.
  ThemeDesign custom;
  custom.borderWidth = 2.0;
  custom.spacing.md = 16;
  const Palette tuned = makePalette(settings, custom);
  CHECK(tuned.borderWidth == 2.0);
  CHECK(tuned.spacing.md == 16 && tuned.spacing.xs == 4);
  CHECK(tuned.radius == plain.radius && tuned.radiusSmall == plain.radiusSmall);
  CHECK(tuned.fastMs == plain.fastMs && tuned.medMs == plain.medMs);

  // Text sizes and control heights: today's RButton values by default; a design can change them.
  CHECK(plain.type.small == 12 && plain.type.body == 13);
  CHECK(plain.controls.buttonSmall == 28 && plain.controls.button == 34);
  CHECK(fromDesign.type.body == plain.type.body && fromDesign.controls.button == plain.controls.button);
  ThemeDesign sized;
  sized.type.body = 15;
  sized.controls.button = 40;
  const Palette bigger = makePalette(settings, sized);
  CHECK(bigger.type.body == 15 && bigger.type.small == 12);
  CHECK(bigger.controls.button == 40 && bigger.controls.buttonSmall == 28);

  // The button look: flat by default; a design can name aero; an unknown name falls back to flat.
  CHECK(plain.buttonLook == "flat");
  CHECK(fromDesign.buttonLook == "flat");
  ThemeDesign glossy;
  glossy.buttonLook = "aero";
  CHECK(makePalette(settings, glossy).buttonLook == "aero");
  ThemeDesign unknown;
  unknown.buttonLook = "neon";
  CHECK(makePalette(settings, unknown).buttonLook == "flat");

  // Every listed look keeps its own name, and the list has the two looks the app draws.
  bool hasFlat = false, hasAero = false;
  for (const std::string& name : buttonLookNames()) {
    CHECK(sanitizeButtonLook(name) == name);
    hasFlat = hasFlat || name == "flat";
    hasAero = hasAero || name == "aero";
  }
  CHECK(hasFlat && hasAero);
  CHECK(sanitizeButtonLook("") == "flat");

  // pack.json: an optional "buttonLook" on a variant. Missing means flat, a listed name is kept, anything else is refused.
  const auto packWith = [](const std::string& extra) {
    return std::string(R"({"name": "P", "variants": [{"id": "dark", "dark": true)") + extra +
           R"(, "colors": {"bg": "#102030", "surface": "#111111", "surface2": "#222222", "text": "#ffffff",
             "textDim": "#aaaaaa", "border": "#ffffff33", "glass": "#00000080", "glassBorder": "#ffffff40",
             "sidebar": "#000000aa", "topBar": "#00000022", "card": "#ffffff11", "pill": "#ffffff22",
             "lightCenter": "#ffffff10", "shadeBottom": "#00000044"}}]})";
  };
  std::string error;
  const auto none = parseThemePack("p", packWith(""), &error);
  CHECK(none.has_value() && none->variants[0].design.buttonLook == "flat");
  const auto aero = parseThemePack("p", packWith(R"(, "buttonLook": "aero")"), &error);
  CHECK(aero.has_value() && aero->variants[0].design.buttonLook == "aero");
  CHECK(!parseThemePack("p", packWith(R"(, "buttonLook": "neon")"), &error).has_value());
  CHECK(error.find("buttonLook") != std::string::npos);
  CHECK(!parseThemePack("p", packWith(R"(, "buttonLook": 3)"), &error).has_value());

  // pack.json: an optional "cardLook" on a variant (same names as buttonLook).
  const auto cardNone = parseThemePack("p", packWith(""), &error);
  CHECK(cardNone.has_value() && cardNone->variants[0].design.cardLook == "flat");
  const auto cardAero = parseThemePack("p", packWith(R"(, "cardLook": "aero")"), &error);
  CHECK(cardAero.has_value() && cardAero->variants[0].design.cardLook == "aero");
  CHECK(!parseThemePack("p", packWith(R"(, "cardLook": "glass")"), &error).has_value());
  CHECK(error.find("cardLook") != std::string::npos);
  CHECK(!parseThemePack("p", packWith(R"(, "cardLook": 1)"), &error).has_value());

  // pack.json: an optional "surfaceLook" on a variant (same names). A design defaults to flat; an unknown name gives flat.
  const auto surfaceNone = parseThemePack("p", packWith(""), &error);
  CHECK(surfaceNone.has_value() && surfaceNone->variants[0].design.surfaceLook == "flat");
  const auto surfaceAero = parseThemePack("p", packWith(R"(, "surfaceLook": "aero")"), &error);
  CHECK(surfaceAero.has_value() && surfaceAero->variants[0].design.surfaceLook == "aero");
  CHECK(!parseThemePack("p", packWith(R"(, "surfaceLook": "acrylic")"), &error).has_value());
  CHECK(error.find("surfaceLook") != std::string::npos);
  CHECK(!parseThemePack("p", packWith(R"(, "surfaceLook": true)"), &error).has_value());
  ThemeDesign surfaced;
  surfaced.surfaceLook = "aero";
  CHECK(makePalette(settings, surfaced).surfaceLook == "aero");
  ThemeDesign surfaceUnknown;
  surfaceUnknown.surfaceLook = "acrylic";
  CHECK(makePalette(settings, surfaceUnknown).surfaceLook == "flat");

  // pack.json: an optional "style" object on a variant (font family, radii, border width, spacing, text sizes,
  // control heights). Missing keys keep today's values; a wrong type or an unsafe font name rejects the pack.
  {
    ThemeSettings s;
    const auto plainStyle = parseThemePack("p", packWith(""), &error);
    CHECK(plainStyle.has_value() && plainStyle->variants[0].design.fontFamily.empty());
    CHECK(plainStyle.has_value() && !plainStyle->variants[0].design.radius.has_value());
    const auto styled = parseThemePack("p", packWith(R"(, "style": {"fontFamily": "Tahoma", "radius": 0, "radiusSmall": 2, "borderWidth": 1.5, "spacing": {"md": 14}, "text": {"body": 12}, "controls": {"button": 30}})"), &error);
    CHECK(styled.has_value());
    if (styled) {
      const ThemeDesign& d = styled->variants[0].design;
      CHECK(d.fontFamily == "Tahoma");
      CHECK(d.radius.has_value() && *d.radius == 0.0);
      CHECK(d.radiusSmall.has_value() && *d.radiusSmall == 2.0);
      CHECK(d.borderWidth == 1.5);
      CHECK(d.spacing.md == 14.0 && d.spacing.xs == 4.0);
      CHECK(d.type.body == 12.0 && d.type.small == 12.0);
      CHECK(d.controls.button == 30.0 && d.controls.buttonSmall == 28.0);
      const Palette p = makePalette(s, d);
      CHECK(p.fontFamily == "Tahoma");
      CHECK(p.radius == 0.0 && p.radiusSmall == 2.0);
      CHECK(p.borderWidth == 1.5 && p.spacing.md == 14.0);
      CHECK(p.type.body == 12.0 && p.controls.button == 30.0);
    }
    CHECK(!parseThemePack("p", packWith(R"(, "style": {"fontFamily": "Tahoma; drop"})"), &error).has_value());
    CHECK(error.find("fontFamily") != std::string::npos);
    CHECK(!parseThemePack("p", packWith(R"(, "style": {"radius": "big"})"), &error).has_value());
    CHECK(!parseThemePack("p", packWith(R"(, "style": "flat")"), &error).has_value());
    CHECK(!parseThemePack("p", packWith(R"(, "style": {"spacing": 3})"), &error).has_value());
    const auto wide = parseThemePack("p", packWith(R"(, "style": {"borderWidth": 9, "radius": 500})"), &error);
    CHECK(wide.has_value() && wide->variants[0].design.borderWidth == 4.0);
    CHECK(wide.has_value() && wide->variants[0].design.radius.has_value() && *wide->variants[0].design.radius == 32.0);
  }
}
