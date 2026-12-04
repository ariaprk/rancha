#include "rancha/pdf_math.h"

#include <algorithm>
#include <cmath>

namespace rancha {
namespace {
constexpr double kMinScale = 0.3;
constexpr double kMaxScale = 4.0;
}  // namespace

double renderScale(double pageWidth, double pageHeight, double boxWidth, double boxHeight, double maxPixels, double maxScale) {
  if (!(pageWidth > 0 && pageHeight > 0)) return 1.0;
  const double wanted = std::max(boxWidth / pageWidth, boxHeight / pageHeight);
  const double limit = std::sqrt(maxPixels / (pageWidth * pageHeight));
  return std::min(maxScale, std::max(kMinScale, std::min(wanted, limit)));
}

double scaleForLongSide(double pageWidth, double pageHeight, double longSide) {
  if (!(pageWidth > 0 && pageHeight > 0)) return 1.0;
  return std::min(kMaxScale, std::max(0.05, longSide / std::max(pageWidth, pageHeight)));
}

}  // namespace rancha
