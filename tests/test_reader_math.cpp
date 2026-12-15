// Tests for core/src/reader_math.cpp (port of src/renderer/src/lib/readerMath.ts).
#include <vector>

#include "check.h"
#include "rancha/reader_math.h"

using namespace rancha;

namespace {

void testClampPage() {
  CHECK(clampPage(0, 10) == 0);
  CHECK(clampPage(9, 10) == 9);
  CHECK(clampPage(-5, 10) == 0);
  CHECK(clampPage(50, 10) == 9);
  CHECK(clampPage(3, 0) == 0);  // an empty book never throws
}

void testSpreadStart() {
  // Single/Scroll: the page itself is always its own "spread start".
  CHECK(spreadStart(0, ReaderLayout::Single) == 0);
  CHECK(spreadStart(5, ReaderLayout::Single) == 5);
  CHECK(spreadStart(5, ReaderLayout::Scroll) == 5);

  // Double: the cover (0) is alone; afterwards pages pair up as (1,2) (3,4)...
  CHECK(spreadStart(0, ReaderLayout::Double) == 0);
  CHECK(spreadStart(1, ReaderLayout::Double) == 1);
  CHECK(spreadStart(2, ReaderLayout::Double) == 1);
  CHECK(spreadStart(3, ReaderLayout::Double) == 3);
  CHECK(spreadStart(4, ReaderLayout::Double) == 3);
}

void testPagesInSpread() {
  CHECK(pagesInSpread(5, 20, ReaderLayout::Single) == std::vector<int>{5});
  CHECK(pagesInSpread(5, 20, ReaderLayout::Scroll) == std::vector<int>{5});

  // The cover is shown alone even in Double mode.
  CHECK(pagesInSpread(0, 20, ReaderLayout::Double) == std::vector<int>{0});
  // An ordinary pair.
  CHECK((pagesInSpread(1, 20, ReaderLayout::Double) == std::vector<int>{1, 2}));
  // The very last page, alone, when there is no partner left.
  CHECK(pagesInSpread(19, 20, ReaderLayout::Double) == std::vector<int>{19});
}

void testNextPrevStart() {
  // Single steps by one page at a time.
  CHECK(nextStart(0, 10, ReaderLayout::Single) == 1);
  CHECK(nextStart(9, 10, ReaderLayout::Single) == 9);  // already at the end
  CHECK(prevStart(5, ReaderLayout::Single) == 4);
  CHECK(prevStart(0, ReaderLayout::Single) == 0);

  // Double: 0 -> 1 -> 3 -> 5 ...; backwards 5 -> 3 -> 1 -> 0.
  CHECK(nextStart(0, 10, ReaderLayout::Double) == 1);
  CHECK(nextStart(1, 10, ReaderLayout::Double) == 3);
  CHECK(nextStart(9, 10, ReaderLayout::Double) == 9);  // at the end, stays put
  CHECK(prevStart(3, ReaderLayout::Double) == 1);
  CHECK(prevStart(1, ReaderLayout::Double) == 0);
  CHECK(prevStart(0, ReaderLayout::Double) == 0);
}

void testPageLabel() {
  CHECK(pageLabel({4}, 40) == "5 / 40");  // 0-based page 4 -> "5"
  // "5-6 / 40" with an actual en dash, built the same way the code does (avoids a typo in a literal).
  CHECK(pageLabel({4, 5}, 40) == std::string("5") + "\xe2\x80\x93" + "6 / 40");
  CHECK(pageLabel({}, 40) == std::string("\xe2\x80\x93") + " / 40");
}

}  // namespace

void testReaderMath() {
  testClampPage();
  testSpreadStart();
  testPagesInSpread();
  testNextPrevStart();
  testPageLabel();
}
