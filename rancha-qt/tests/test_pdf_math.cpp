// Tests for core/src/pdf_math.cpp (port of src/renderer/src/lib/pdfMath.ts).
#include <cmath>

#include "check.h"
#include "rancha/pdf_math.h"

using namespace rancha;

namespace {
bool near(double a, double b, double epsilon = 1e-9) { return std::abs(a - b) <= epsilon; }

void testRenderScale() {
  // A 600x800 pt page in a 600x800 px box needs no scaling.
  CHECK(near(renderScale(600, 800, 600, 800), 1.0));
  // Fit width: the box is wider than the page.
  CHECK(near(renderScale(600, 800, 1200, 800), 2.0));
  // Fit page: the taller box wins (height must fit).
  CHECK(near(renderScale(600, 800, 600, 1600), 2.0));
  // Never below the minimum.
  CHECK(near(renderScale(600, 800, 60, 80), 0.3));
  // Never above the given maximum.
  CHECK(near(renderScale(600, 800, 6000, 8000, 6000000, 3.0), 3.0));
  // A huge page is limited by the pixel budget, not by the box.
  const double limited = renderScale(6000, 8000, 6000, 8000, 6000000);
  CHECK(near(limited, std::sqrt(6000000.0 / (6000.0 * 8000.0))));
  // Bad input falls back to 1.
  CHECK(near(renderScale(0, 0, 600, 800), 1.0));
  CHECK(near(renderScale(-1, 800, 600, 800), 1.0));
}

void testScaleForLongSide() {
  CHECK(near(scaleForLongSide(600, 800, 400), 0.5));   // longer side 800 -> 400
  CHECK(near(scaleForLongSide(800, 600, 400), 0.5));
  CHECK(near(scaleForLongSide(60, 80, 400), 4.0));     // capped at 4
  CHECK(near(scaleForLongSide(6000, 8000, 100), 0.05));  // never below 0.05
  CHECK(near(scaleForLongSide(0, 0, 400), 1.0));
}

}  // namespace

void testPdfMath() {
  testRenderScale();
  testScaleForLongSide();
}
