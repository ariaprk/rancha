#pragma once
// PDF MATH: the arithmetic behind drawing PDF pages, kept free of Qt so it can be tested on
// its own. Port of the Electron app's src/renderer/src/lib/pdfMath.ts.
namespace rancha {

/// Scale for a page of `pageWidth` x `pageHeight` (PDF points) that must look sharp in a box
/// of `boxWidth` x `boxHeight` pixels, never drawing more than `maxPixels` pixels in total.
/// Never smaller than 0.3 and never larger than `maxScale` (1 = the PDF's own 72-dpi size).
double renderScale(double pageWidth, double pageHeight, double boxWidth, double boxHeight,
                   double maxPixels = 6000000.0, double maxScale = 4.0);

/// Scale that makes a page's longer side exactly `longSide` pixels (thumbnails, covers).
double scaleForLongSide(double pageWidth, double pageHeight, double longSide);

}  // namespace rancha
