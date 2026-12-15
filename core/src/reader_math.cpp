#include "rancha/reader_math.h"

#include <algorithm>

namespace rancha {

int clampPage(int page, int count) {
  if (count < 1) return 0;
  return std::min(count - 1, std::max(0, page));
}

int spreadStart(int page, ReaderLayout layout) {
  if (layout != ReaderLayout::Double) return page;
  if (page <= 0) return 0;
  return page % 2 == 1 ? page : page - 1;
}

std::vector<int> pagesInSpread(int start, int count, ReaderLayout layout) {
  if (layout != ReaderLayout::Double || start == 0 || start >= count - 1) return {start};
  return {start, start + 1};
}

int nextStart(int start, int count, ReaderLayout layout) {
  const int next = start + static_cast<int>(pagesInSpread(start, count, layout).size());
  return next >= count ? start : next;
}

int prevStart(int start, ReaderLayout layout) {
  if (start <= 0) return 0;
  if (layout != ReaderLayout::Double) return start - 1;
  return start <= 2 ? (start == 1 ? 0 : 1) : start - 2;
}

std::string pageLabel(const std::vector<int>& shown, int count) {
  if (shown.empty()) return "\xe2\x80\x93 / " + std::to_string(count);  // "– / N"
  const int first = shown.front() + 1;
  const int last = shown.back() + 1;
  if (first == last) return std::to_string(first) + " / " + std::to_string(count);
  return std::to_string(first) + "\xe2\x80\x93" + std::to_string(last) + " / " + std::to_string(count);  // "first–last / N"
}

}  // namespace rancha
