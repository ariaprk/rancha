#pragma once
// READER MATH: the page arithmetic of the comic reader, kept free of UI/Qt code so it can be
// tested on its own. Pages are numbered from 0. Port of the Electron app's
// src/renderer/src/lib/readerMath.ts.
#include <cstddef>
#include <string>
#include <vector>

namespace rancha {

enum class ReaderLayout { Single, Double, Scroll };  // one page, two pages side by side, or a long strip

/// Keeps a page number inside 0 .. count-1.
int clampPage(int page, int count);

/// In two-page mode the cover (page 0) is shown alone and the rest are paired (1+2, 3+4...), like
/// a printed book. Returns the first page of the spread that contains `page`.
int spreadStart(int page, ReaderLayout layout);

/// The pages shown together, in ascending order.
std::vector<int> pagesInSpread(int start, int count, ReaderLayout layout);

int nextStart(int start, int count, ReaderLayout layout);
int prevStart(int start, ReaderLayout layout);

/// What the page counter says: "5 / 40" or, for a pair, "5-6 / 40".
std::string pageLabel(const std::vector<int>& shown, int count);

}  // namespace rancha
