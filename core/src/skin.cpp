#include "rancha/skin.h"

namespace rancha {
namespace {

struct RendererDef {
  std::string_view id;
  LookStyle flat;
  LookStyle aero;
};

// One row per renderer. The numbers are the ones the app already drew before the skin engine, so the default look
// does not change: the button gloss 0.45 (RButton), the card gloss 0.40 (AeroGloss), the surface gloss 0.18 (SurfaceGloss).
const RendererDef kRenderers[] = {
    {"button", {"flat", 0.0, false, 0.0}, {"aero", 0.45, true, 0.55}},
    {"card", {"flat", 0.0, false, 0.0}, {"aero", 0.40, true, 0.50}},
    {"surface", {"flat", 0.0, false, 0.0}, {"aero", 0.18, true, 0.50}},
};

}  // namespace

const std::vector<std::string>& rendererIds() {
  static const std::vector<std::string> ids = [] {
    std::vector<std::string> out;
    for (const RendererDef& r : kRenderers) out.emplace_back(r.id);
    return out;
  }();
  return ids;
}

bool validRendererId(std::string_view id) {
  for (const RendererDef& r : kRenderers) {
    if (r.id == id) return true;
  }
  return false;
}

LookStyle rendererLook(std::string_view renderer, std::string_view look) {
  for (const RendererDef& r : kRenderers) {
    if (r.id != renderer) continue;
    return look == "aero" ? r.aero : r.flat;
  }
  return LookStyle{};
}

}  // namespace rancha
