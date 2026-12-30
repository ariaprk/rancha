#include "rancha/reader_math.h"

#include <algorithm>

namespace rancha {

int clampPage(int page, int count) {
  if (count < 1) return 0;
  return std::min(count - 1, std::max(0, page));
}

namespace {

bool neverWide(int) { return false; }

}  // namespace

int spreadStart(int page, ReaderLayout layout) { return spreadStart(page, layout, neverWide); }

int spreadStart(int page, ReaderLayout layout, const PageIsWide& isWide, bool coverAlone) {
  if (layout != ReaderLayout::Double) return page;
  if (page <= 0) return 0;
  if (isWide(page)) return page;                 // a wide page stands alone
  const int firstParity = coverAlone ? 1 : 0;
  if (page % 2 == firstParity) return page;      // the first page of a pair
  return isWide(page - 1) ? page : page - 1;     // a wide partner leaves this page alone too
}

std::vector<int> pagesInSpread(int start, int count, ReaderLayout layout) {
  return pagesInSpread(start, count, layout, neverWide);
}

std::vector<int> pagesInSpread(int start, int count, ReaderLayout layout, const PageIsWide& isWide,
                               bool coverAlone) {
  if (layout != ReaderLayout::Double || start >= count - 1) return {start};
  if (coverAlone && start == 0) return {start};
  const int firstParity = coverAlone ? 1 : 0;
  if (start % 2 != firstParity) return {start};  // only valid as the lone half of a split pair or the cover
  if (isWide(start) || isWide(start + 1)) return {start};
  return {start, start + 1};
}

int nextStart(int start, int count, ReaderLayout layout) { return nextStart(start, count, layout, neverWide); }

int nextStart(int start, int count, ReaderLayout layout, const PageIsWide& isWide, bool coverAlone) {
  const int next = start + static_cast<int>(pagesInSpread(start, count, layout, isWide, coverAlone).size());
  return next >= count ? start : next;
}

int prevStart(int start, ReaderLayout layout) { return prevStart(start, layout, neverWide); }

int prevStart(int start, ReaderLayout layout, const PageIsWide& isWide, bool coverAlone) {
  if (start <= 0) return 0;
  if (layout != ReaderLayout::Double) return start - 1;
  const int firstParity = coverAlone ? 1 : 0;
  if (start % 2 != firstParity) return start - 1;  // the second page of a pair that was split (or page 2 after a wide page 1)
  if (coverAlone && start == 1) return 0;
  if (!coverAlone && start == 1) return 0;
  return (isWide(start - 1) || isWide(start - 2)) ? start - 1 : start - 2;
}

std::string pageLabel(const std::vector<int>& shown, int count) {
  if (shown.empty()) return "\xe2\x80\x93 / " + std::to_string(count);  // "– / N"
  const int first = shown.front() + 1;
  const int last = shown.back() + 1;
  if (first == last) return std::to_string(first) + " / " + std::to_string(count);
  return std::to_string(first) + "\xe2\x80\x93" + std::to_string(last) + " / " + std::to_string(count);  // "first–last / N"
}

}  // namespace rancha
