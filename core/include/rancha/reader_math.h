#pragma once
// READER MATH: the page arithmetic of the comic reader, kept free of UI/Qt code so it can be
// tested on its own. Pages are numbered from 0. Port of the Electron app's
// src/renderer/src/lib/readerMath.ts.
#include <cstddef>
#include <functional>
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

/// A page that is wider than it is tall ("wide"): a single scan of a double-page spread. `isWide` is
/// told which pages those are. In two-page mode such a page is shown alone in the middle of the
/// stage, and so is the page that would have been its partner in the pair; the pairing of the
/// other pages does not move. Without `isWide` no page is wide (the Electron app's behaviour).
using PageIsWide = std::function<bool(int page)>;
/// `coverAlone` (default true) keeps the printed-book rule that page 0 is shown alone; false
/// pairs the first two pages like every other pair (useful for webtoon-style double scans).
int spreadStart(int page, ReaderLayout layout, const PageIsWide& isWide, bool coverAlone = true);
std::vector<int> pagesInSpread(int start, int count, ReaderLayout layout, const PageIsWide& isWide,
                               bool coverAlone = true);
int nextStart(int start, int count, ReaderLayout layout, const PageIsWide& isWide, bool coverAlone = true);
int prevStart(int start, ReaderLayout layout, const PageIsWide& isWide, bool coverAlone = true);

/// What the page counter says: "5 / 40" or, for a pair, "5-6 / 40".
std::string pageLabel(const std::vector<int>& shown, int count);

}  // namespace rancha
