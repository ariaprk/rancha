#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace rancha {

// The skin engine's renderer registry. A renderer is one kind of component the app draws (a button, a card, a
// surface such as a menu or dialog). The app owns the renderers and their numbers; a skin pack only picks a look
// for each one. No pack can add code or arbitrary values: a look name that is unknown gives "flat".

struct LookStyle {
  std::string look = "flat";  // the look that was used ("flat" for an unknown name)
  double sheen = 0.0;         // gloss over the top half, 0 to 1 (0 = none)
  bool edge = false;          // whether a bright border is drawn
  double edgeAlpha = 0.0;     // white alpha of that border, 0 to 1
};

// The renderer ids the app knows, in a fixed order.
const std::vector<std::string>& rendererIds();
bool validRendererId(std::string_view id);
// The style of `look` for `renderer`. An unknown renderer or an unknown look gives the flat style.
LookStyle rendererLook(std::string_view renderer, std::string_view look);

}  // namespace rancha
