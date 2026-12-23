#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "rancha/color.h"

namespace rancha {

// The look of the app: two themes (Light, the airy frosted look with an accent halo, and its deep Dark
// counterpart), accent color, corner roundness, frosted-glass strength and how much things move. The core only
// computes the numbers and colors; the window just shows them.
enum class ThemeMode { Dark, Light };
enum class CornerStyle { Sharp, Soft, Round };
enum class GlassLevel { Off, Normal, Strong };
enum class MotionLevel { Full, Subtle, Off };
// Whether the accent (and the tint it feeds elsewhere) is a two-tone gradient or one flat color.
enum class ColorStyle { Gradient, Flat };

struct ThemeSettings {
  ThemeMode mode = ThemeMode::Dark;
  std::string accent = "#6c8cff";
  CornerStyle corners = CornerStyle::Soft;
  GlassLevel glass = GlassLevel::Normal;
  MotionLevel motion = MotionLevel::Full;
  bool ambientGlow = true;
  ColorStyle colorStyle = ColorStyle::Gradient;
};

struct Palette {
  bool isDark = true;
  Rgba bg, surface, surface2, text, textDim, border, glass, glassBorder;
  Rgba sidebar, topBar, card, pill;    // calm frosted surfaces (sidebar, toolbar, cards, small pills)
  Rgba accent, accentFrom, accentTo;   // the accent and its two-tone gradient
  Rgba lightCenter, shadeBottom;       // the soft light and shade drawn behind everything
  double ambientStrength = 0.0;        // the accent-colored glow in the background (0 = none)
  double radius = 12;                  // cards and panels
  double radiusSmall = 8;              // buttons and small things
  double blurK = 1.0;                  // frosted-glass strength factor (0 = no blur)
  int fastMs = 140;                    // short animations
  int medMs = 240;                     // normal animations
  double hoverScale = 1.03;            // how much a card grows under the pointer
};

/// The colors a theme pack's variant brings (see rancha/theme_packs.h). The user's accent (unless the variant fixes
/// one), corners, glass strength, motion and background-glow switch still shape the finished palette.
struct ThemeDesign {
  bool isDark = true;
  Rgba bg, surface, surface2, text, textDim, border;
  Rgba glass, glassOff, glassStrong, glassBorder;
  Rgba sidebar, topBar, card, pill;
  Rgba lightCenter, shadeBottom;
  double ambientStrength = 0.3;
  bool hasAccent = false;              // a fixed accent (e.g. an era-specific theme) instead of the user's color
  Rgba accent, accentFrom, accentTo;
};

Palette makePalette(const ThemeSettings& settings);
Palette makePalette(const ThemeSettings& settings, const ThemeDesign& design);

struct AccentPreset {
  std::string name;
  std::string main;  // what is saved as the accent
  std::string from;  // light start of the gradient
  std::string to;    // deeper end
};
const std::vector<AccentPreset>& accentPresets();

struct AccentGradient {
  Rgba from;
  Rgba to;
};
// The gradient of an accent: a preset's own, or (any other color) lightened for the start and darkened for the end.
AccentGradient accentGradient(std::string_view accent);
// A valid "#rrggbb" in lower case, or the default blue when the text is not a color.
std::string sanitizeAccent(std::string_view accent);

// Names as saved in settings.json ("dark", "soft", ...). Unknown text gives the default. An old saved
// "airy" theme reads as Light, since the airy look is the Light theme now.
ThemeMode themeModeFromString(std::string_view text);
const char* toString(ThemeMode mode);
CornerStyle cornerStyleFromString(std::string_view text);
const char* toString(CornerStyle corners);
GlassLevel glassLevelFromString(std::string_view text);
const char* toString(GlassLevel glass);
MotionLevel motionLevelFromString(std::string_view text);
const char* toString(MotionLevel motion);
ColorStyle colorStyleFromString(std::string_view text);
const char* toString(ColorStyle style);

}  // namespace rancha
