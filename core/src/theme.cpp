#include "rancha/theme.h"

#include <algorithm>
#include <cctype>

namespace rancha {
namespace {

Rgba rgb(int r, int g, int b, double a = 1.0) {
  Rgba c;
  c.r = static_cast<std::uint8_t>(r);
  c.g = static_cast<std::uint8_t>(g);
  c.b = static_cast<std::uint8_t>(b);
  c.a = a;
  return c;
}

Rgba hex(std::string_view text) { return parseHex(text).value_or(Rgba{}); }

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

const std::vector<AccentPreset>& accentPresets() {
  static const std::vector<AccentPreset> presets = {
      {"Blue", "#6c8cff", "#8fb0ff", "#5a63ff"},   {"Purple", "#a855f7", "#d946ef", "#6d7ff0"},
      {"Rose", "#f4577a", "#fb9a85", "#ef3f6f"},   {"Orange", "#fb923c", "#fdc15a", "#f4693a"},
      {"Yellow", "#facc15", "#fde68a", "#f2a20a"}, {"Green", "#34d399", "#7be8a8", "#13a86b"},
      {"Cyan", "#22d3ee", "#6ee7f9", "#2b8be0"}};
  return presets;
}

std::string sanitizeAccent(std::string_view accent) {
  if (parseHex(accent)) return lower(accent);
  return "#6c8cff";
}

AccentGradient accentGradient(std::string_view accent) {
  const std::string key = sanitizeAccent(accent);
  for (const AccentPreset& preset : accentPresets()) {
    if (preset.main == key) return {hex(preset.from), hex(preset.to)};
  }
  const Rgba main = hex(key);
  return {mixColors(main, rgb(255, 255, 255), 0.3), mixColors(main, rgb(0, 0, 0), 0.18)};
}

namespace {

void applyShapeAndMotion(const ThemeSettings& s, Palette& p) {
  switch (s.corners) {
    case CornerStyle::Sharp: p.radius = 4; p.radiusSmall = 3; break;
    case CornerStyle::Soft: p.radius = 12; p.radiusSmall = 8; break;
    case CornerStyle::Round: p.radius = 22; p.radiusSmall = 14; break;
  }
  switch (s.glass) {
    case GlassLevel::Off: p.blurK = 0.0; break;
    case GlassLevel::Normal: p.blurK = 1.0; break;
    case GlassLevel::Strong: p.blurK = 1.8; break;
  }
  switch (s.motion) {
    case MotionLevel::Full: p.fastMs = 140; p.medMs = 240; p.hoverScale = 1.03; break;
    case MotionLevel::Subtle: p.fastMs = 100; p.medMs = 160; p.hoverScale = 1.015; break;
    case MotionLevel::Off: p.fastMs = 0; p.medMs = 0; p.hoverScale = 1.0; break;
  }
}

}  // namespace

Palette makePalette(const ThemeSettings& s) {
  Palette p;
  switch (s.mode) {
    case ThemeMode::Dark:
      // Flat near-black with one soft glow of the accent in the top right (AmbientBackground).
      p.isDark = true;
      p.bg = hex("#19191C");
      p.surface = hex("#182136");
      p.surface2 = hex("#202c46");
      p.text = hex("#e9eefb");
      p.textDim = hex("#98a7c9");
      p.border = rgb(166, 190, 255, 0.15);
      p.glass = s.glass == GlassLevel::Off ? rgb(21, 29, 48, 0.97)
              : s.glass == GlassLevel::Strong ? rgb(15, 22, 39, 0.54)
              : rgb(17, 25, 44, 0.70);
      p.glassBorder = rgb(190, 214, 255, 0.18);
      p.sidebar = rgb(16, 16, 16, 0.0);
      p.topBar = hex("#101010");
      p.card = rgb(255, 255, 255, 0.055);
      p.pill = rgb(255, 255, 255, 0.075);
      p.ambientStrength = 0.11;
      p.lightCenter = rgb(0, 0, 0, 0.0);
      p.shadeBottom = rgb(0, 0, 0, 0.0);
      break;
    case ThemeMode::Light:
      // Airy: a pale periwinkle canvas, frosted white glass, deep blue-gray text, a halo of the accent.
      p.isDark = false;
      p.bg = hex("#e3eaf8");
      p.surface = hex("#ffffff");
      p.surface2 = hex("#e9effb");
      p.text = hex("#19233f");
      p.textDim = hex("#5b6887");
      p.border = rgb(38, 58, 112, 0.12);
      p.glass = s.glass == GlassLevel::Off ? rgb(250, 252, 255, 0.97)
              : s.glass == GlassLevel::Strong ? rgb(255, 255, 255, 0.48)
              : rgb(255, 255, 255, 0.64);
      p.glassBorder = rgb(255, 255, 255, 0.88);
      p.sidebar = rgb(255, 255, 255, 0.66);
      p.topBar = rgb(255, 255, 255, 0.42);
      p.card = rgb(255, 255, 255, 0.68);
      p.pill = rgb(28, 42, 82, 0.07);
      p.ambientStrength = 0.28;
      p.lightCenter = rgb(255, 255, 255, 0.90);
      p.shadeBottom = rgb(86, 106, 166, 0.16);
      break;
  }
  if (!s.ambientGlow) p.ambientStrength = 0.0;

  const std::string accent = sanitizeAccent(s.accent);
  const AccentGradient gradient = accentGradient(accent);
  p.accent = hex(accent);
  p.accentFrom = gradient.from;
  p.accentTo = gradient.to;

  if (s.colorStyle == ColorStyle::Flat) p.accentFrom = p.accentTo = p.accent;

  applyShapeAndMotion(s, p);
  return p;
}

const std::vector<std::string>& buttonLookNames() {
  static const std::vector<std::string> names{"flat", "aero"};
  return names;
}

std::string sanitizeButtonLook(std::string_view look) {
  for (const std::string& name : buttonLookNames()) {
    if (look == name) return name;
  }
  return "flat";
}

const std::vector<std::string>& cardLookNames() {
  static const std::vector<std::string> names{"flat", "aero"};
  return names;
}

std::string sanitizeCardLook(std::string_view look) {
  for (const std::string& name : cardLookNames()) {
    if (look == name) return name;
  }
  return "flat";
}

const std::vector<std::string>& surfaceLookNames() {
  static const std::vector<std::string> names{"flat", "aero"};
  return names;
}

std::string sanitizeSurfaceLook(std::string_view look) {
  for (const std::string& name : surfaceLookNames()) {
    if (look == name) return name;
  }
  return "flat";
}

Palette makePalette(const ThemeSettings& s, const ThemeDesign& design) {
  Palette p;
  p.isDark = design.isDark;
  p.bg = design.bg;
  p.surface = design.surface;
  p.surface2 = design.surface2;
  p.text = design.text;
  p.textDim = design.textDim;
  p.border = design.border;
  p.glass = s.glass == GlassLevel::Off ? design.glassOff
          : s.glass == GlassLevel::Strong ? design.glassStrong
          : design.glass;
  p.glassBorder = design.glassBorder;
  p.sidebar = design.sidebar;
  p.topBar = design.topBar;
  p.card = design.card;
  p.pill = design.pill;
  p.lightCenter = design.lightCenter;
  p.shadeBottom = design.shadeBottom;
  p.borderWidth = design.borderWidth;
  p.spacing = design.spacing;
  p.type = design.type;
  p.controls = design.controls;
  p.buttonLook = sanitizeButtonLook(design.buttonLook);
  p.cardLook = sanitizeCardLook(design.cardLook);
  p.surfaceLook = sanitizeSurfaceLook(design.surfaceLook);
  p.ambientStrength = s.ambientGlow ? design.ambientStrength : 0.0;
  if (design.hasAccent) {
    p.accent = design.accent;
    p.accentFrom = design.accentFrom;
    p.accentTo = design.accentTo;
  } else {
    const std::string accent = sanitizeAccent(s.accent);
    const AccentGradient gradient = accentGradient(accent);
    p.accent = hex(accent);
    p.accentFrom = gradient.from;
    p.accentTo = gradient.to;
  }
  if (s.colorStyle == ColorStyle::Flat) p.accentFrom = p.accentTo = p.accent;
  applyShapeAndMotion(s, p);
  // A pack may set its own radii (a theme with square corners, for example). They win over the corners setting.
  if (design.radius) p.radius = *design.radius;
  if (design.radiusSmall) p.radiusSmall = *design.radiusSmall;
  p.fontFamily = design.fontFamily;
  return p;
}

ThemeMode themeModeFromString(std::string_view t) {
  if (t == "light" || t == "airy") return ThemeMode::Light;  // "airy" was renamed to the new Light
  return ThemeMode::Dark;
}
const char* toString(ThemeMode m) { return m == ThemeMode::Light ? "light" : "dark"; }
CornerStyle cornerStyleFromString(std::string_view t) {
  if (t == "sharp") return CornerStyle::Sharp;
  if (t == "round") return CornerStyle::Round;
  return CornerStyle::Soft;
}
const char* toString(CornerStyle c) { return c == CornerStyle::Sharp ? "sharp" : c == CornerStyle::Round ? "round" : "soft"; }
GlassLevel glassLevelFromString(std::string_view t) {
  if (t == "off") return GlassLevel::Off;
  if (t == "strong") return GlassLevel::Strong;
  return GlassLevel::Normal;
}
const char* toString(GlassLevel g) { return g == GlassLevel::Off ? "off" : g == GlassLevel::Strong ? "strong" : "normal"; }
MotionLevel motionLevelFromString(std::string_view t) {
  if (t == "subtle") return MotionLevel::Subtle;
  if (t == "off") return MotionLevel::Off;
  return MotionLevel::Full;
}
const char* toString(MotionLevel m) { return m == MotionLevel::Subtle ? "subtle" : m == MotionLevel::Off ? "off" : "full"; }
ColorStyle colorStyleFromString(std::string_view t) { return t == "flat" ? ColorStyle::Flat : ColorStyle::Gradient; }
const char* toString(ColorStyle c) { return c == ColorStyle::Flat ? "flat" : "gradient"; }

}  // namespace rancha
