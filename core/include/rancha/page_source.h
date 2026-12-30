#pragma once
// PAGE SOURCE: turns "a comic" (a folder of pictures, a .cbz/.zip, a .cbr/.rar) into a numbered
// list of pages that can be read one by one. The kind of archive is decided by looking INSIDE
// the file (its first bytes), not by its name, so a .cbr that is really a ZIP still opens, and
// vice versa.
//
// Port of the Electron app's src/main/reader/pageSources.ts. Chapter targets ("<book
// path>\x1f<folder inside it>") are handled by rancha::splitChapterTarget (launch.h).
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "rancha/item_repository.h"  // Chapter

namespace rancha {

/// One chapter of a comic made of several folders: pages [start, start + count) of the whole book.
struct PageChapter {
  std::string folder;  // where it lives inside the book ('' = loose pictures at the top)
  std::string name;
  int start = 0;
  int count = 0;
};

/// Keeps only picture files (isPageImage) and puts them in natural reading order (folder by
/// folder, then page by page).
std::vector<std::string> sortPages(const std::vector<std::string>& names);

/// A comic made of several folders ("Chapter 1/", "Chapter 2/"...) is a list of chapters. `names`
/// must already be sorted with sortPages. Returns an empty list when all pictures are in one
/// folder (an ordinary comic).
std::vector<PageChapter> findChapters(const std::vector<std::string>& names);

/// An open book's pages: read one at a time, in reading order (chapter after chapter).
class PageSource {
 public:
  virtual ~PageSource() = default;
  virtual const std::vector<std::string>& pageNames() const = 0;
  virtual const std::vector<PageChapter>& chapters() const = 0;
  virtual std::vector<std::uint8_t> readPage(std::size_t index) = 0;
  /// The first `maxBytes` of a page: enough for an image header (size/format) without reading
  /// a whole uncompressed folder picture into memory. The default reads the page and truncates.
  virtual std::vector<std::uint8_t> readHeader(std::size_t index, std::size_t maxBytes);
};

/// Opens a folder of pictures, a ZIP/CBZ or a RAR/CBR as a list of pages.
/// "<book>\x1f<folder>" (see splitChapterTarget) opens just that chapter of a comic made of
/// several folders. Throws std::runtime_error with a readable message on failure, including when
/// no pictures are found at all.
std::unique_ptr<PageSource> openPageSource(const std::string& target);

}  // namespace rancha
