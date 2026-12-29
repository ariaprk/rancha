#include "check.h"
#include "rancha/skin.h"

using namespace rancha;

void testSkin() {
  // The three renderers the app draws with a skin.
  CHECK(rendererIds().size() == 3);
  CHECK(validRendererId("button") && validRendererId("card") && validRendererId("surface"));
  CHECK(!validRendererId("shell") && !validRendererId(""));

  // The aero look keeps the numbers the app drew before (the default look must not change).
  const LookStyle button = rendererLook("button", "aero");
  CHECK(button.look == "aero" && button.sheen == 0.45 && button.edge && button.edgeAlpha == 0.55);
  CHECK(rendererLook("surface", "aero").sheen == 0.18);
  CHECK(rendererLook("card", "aero").sheen == 0.40);

  // The flat look draws nothing extra.
  const LookStyle flat = rendererLook("button", "flat");
  CHECK(flat.look == "flat" && flat.sheen == 0.0 && !flat.edge);

  // An unknown look or renderer falls back to flat, so a pack cannot pick anything else.
  CHECK(rendererLook("button", "chrome").look == "flat");
  CHECK(rendererLook("unknown", "aero").look == "flat" && rendererLook("unknown", "aero").sheen == 0.0);
}
