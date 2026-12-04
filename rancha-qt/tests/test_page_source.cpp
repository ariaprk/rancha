// Tests for core/src/page_source.cpp: turning a folder / .cbz / .cbr into a numbered page list,
// including the sortPages/findChapters helpers and chapter-target ("book\x1ffolder") handling.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/file_kinds.h"
#include "rancha/launch.h"
#include "rancha/page_source.h"

using namespace rancha;
namespace fs = std::filesystem;

namespace {

fs::path fixture(const std::string& name) { return fs::path(RANCHA_TEST_FIXTURES_DIR) / name; }

std::string asText(const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

/// A fresh folder under the system temp folder, removed again at the end.
struct TempDir {
  fs::path root;
  TempDir() {
    std::random_device rd;
    root = fs::temp_directory_path() / ("rancha-pagesrc-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  void file(const std::string& relative, const std::string& content) const {
    const fs::path at = root / pathFromUtf8(relative);
    fs::create_directories(at.parent_path());
    std::ofstream(at, std::ios::binary) << content;
  }
  std::string path() const { return utf8Of(root); }
};

// ---- sortPages / findChapters, as free functions ----

void testSortPages() {
  // Keeps only pictures, drops junk/hidden/thumbs, and sorts folder-first then naturally within it.
  const std::vector<std::string> names = {"b/page2.jpg", "notes.txt",       "b/page10.jpg", "a/page1.png",
                                           ".hidden.jpg", "Thumbs.db",       "__MACOSX/x.jpg", "b/page1.jpg"};
  const std::vector<std::string> sorted = sortPages(names);
  const std::vector<std::string> expected = {"a/page1.png", "b/page1.jpg", "b/page2.jpg", "b/page10.jpg"};
  CHECK(sorted == expected);
  CHECK(sortPages({}).empty());
}

void testFindChaptersGroupingAndNaming() {
  // All in one folder (loose pictures at the top): no chapters at all.
  CHECK(findChapters(sortPages({"p1.jpg", "p2.jpg"})).empty());

  // Two folders -> two chapters, named by the part of the path that differs.
  const std::vector<std::string> names =
      sortPages({"Chapter 1/p1.jpg", "Chapter 1/p2.jpg", "Chapter 2/p1.jpg", "Chapter 10/p1.jpg"});
  const std::vector<PageChapter> chapters = findChapters(names);
  CHECK(chapters.size() == 3);
  CHECK(chapters[0].folder == "Chapter 1" && chapters[0].name == "Chapter 1" && chapters[0].start == 0 && chapters[0].count == 2);
  CHECK(chapters[1].folder == "Chapter 2" && chapters[1].start == 2 && chapters[1].count == 1);
  CHECK(chapters[2].folder == "Chapter 10" && chapters[2].start == 3 && chapters[2].count == 1);

  // A mix of loose pictures and one folder: the loose group is named "Loose pages".
  const std::vector<std::string> mixed = sortPages({"cover.jpg", "Extras/bonus.jpg"});
  const std::vector<PageChapter> mixedChapters = findChapters(mixed);
  CHECK(mixedChapters.size() == 2);
  CHECK(mixedChapters[0].name == "Loose pages" && mixedChapters[0].folder.empty());
  CHECK(mixedChapters[1].name == "Extras");
}

// ---- openPageSource: a plain folder of pictures ----

void testFolderPageSource() {
  TempDir dir;
  dir.file("p2.jpg", "PAGE-TWO");
  dir.file("p1.jpg", "PAGE-ONE");
  dir.file("notes.txt", "not a page");

  const auto source = openPageSource(dir.path());
  CHECK(source->pageNames().size() == 2);
  CHECK(source->pageNames()[0] == "p1.jpg" && source->pageNames()[1] == "p2.jpg");
  CHECK(asText(source->readPage(0)) == "PAGE-ONE");
  CHECK(asText(source->readPage(1)) == "PAGE-TWO");

  bool threw = false;
  try {
    source->readPage(99);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);
}

void testFolderPageSourceChapters() {
  TempDir dir;
  dir.file("Chapter 1/p1.jpg", "C1P1");
  dir.file("Chapter 2/p1.jpg", "C2P1");

  const auto whole = openPageSource(dir.path());
  CHECK(whole->pageNames().size() == 2);
  CHECK(whole->chapters().size() == 2);

  // Opening just "Chapter 2" via the chapter-target syntax keeps only that folder's pages.
  const auto chapterOnly = openPageSource(joinChapterTarget(dir.path(), "Chapter 2"));
  CHECK(chapterOnly->pageNames().size() == 1);
  CHECK(chapterOnly->pageNames()[0] == "Chapter 2/p1.jpg");
  CHECK(asText(chapterOnly->readPage(0)) == "C2P1");
  CHECK(chapterOnly->chapters().empty());  // a single chapter view never re-exposes chapters
}

void testFolderPageSourceEmptyThrows() {
  TempDir dir;
  dir.file("notes.txt", "not a page");
  bool threw = false;
  std::string message;
  try {
    openPageSource(dir.path());
  } catch (const std::runtime_error& error) {
    threw = true;
    message = error.what();
  }
  CHECK(threw);
  CHECK(message.find("No pictures") != std::string::npos);
}

// ---- openPageSource: ZIP / CBZ, sniffed by content, not by extension ----

void testZipPageSource() {
  // pages.zip: p1.jpg (top), Chapter 2/p1.jpg + Chapter 2/p2.jpg, notes.txt (not a picture),
  // __MACOSX/._p1.jpg (junk, must be excluded).
  const auto source = openPageSource(fixture("pages.zip").string());
  const auto& names = source->pageNames();
  CHECK(names.size() == 3);  // notes.txt and the __MACOSX junk entry are both excluded
  CHECK(std::find(names.begin(), names.end(), "notes.txt") == names.end());
  CHECK(std::find(names.begin(), names.end(), "__MACOSX/._p1.jpg") == names.end());
  CHECK(names[0] == "p1.jpg");  // loose pictures' folder ("") sorts before "Chapter 2"

  CHECK(source->chapters().size() == 2);  // "Loose pages" + "Chapter 2"
  CHECK(asText(source->readPage(0)) == "\xff\xd8\xff\xe0PAGE1-TOP-LEVEL");
}

void testZipPageSourceChapterTarget() {
  const auto chapter = openPageSource(joinChapterTarget(fixture("pages.zip").string(), "Chapter 2"));
  CHECK(chapter->pageNames().size() == 2);
  CHECK(chapter->pageNames()[0] == "Chapter 2/p1.jpg");
  CHECK(asText(chapter->readPage(0)) == "\xff\xd8\xff\xe0PAGE2-CHAPTER2");
  CHECK(asText(chapter->readPage(1)) == "\xff\xd8\xff\xe0PAGE3-CHAPTER2");
}

// ---- openPageSource: RAR / CBR, sniffed by content, not by extension ----

void testRarPageSource() {
  // pages.rar: p1.jpg, Chapter 2/p1.jpg, Chapter 2/p2.jpg, notes.txt (the folder entry
  // "Chapter 2/" itself is already excluded by RarArchive::open, see test_rar_archive.cpp).
  const auto source = openPageSource(fixture("pages.rar").string());
  const auto& names = source->pageNames();
  CHECK(names.size() == 3);
  CHECK(std::find(names.begin(), names.end(), "notes.txt") == names.end());
  CHECK(names[0] == "p1.jpg");
  CHECK(asText(source->readPage(0)) == "\xff\xd8\xff\xe0PAGE1-TOP-LEVEL");
}

void testRarPageSourceChapterTarget() {
  const auto chapter = openPageSource(joinChapterTarget(fixture("pages.rar").string(), "Chapter 2"));
  CHECK(chapter->pageNames().size() == 2);
  CHECK(asText(chapter->readPage(0)) == "\xff\xd8\xff\xe0PAGE2-CHAPTER2");
}

// ---- sniffing by content, not by file name/extension ----

void testSniffsByContentNotExtension() {
  // sample.zip is really a ZIP; renaming its bytes into a file named ".cbr" must still open it as
  // a ZIP (sniff() looks at the "PK" magic bytes, never the extension). sample.zip has no
  // pictures at all (a.txt, sub/b.txt), so opening it must fail for "no pictures found" -- which
  // only happens after the ZIP table of contents was read successfully. If it had been
  // mis-sniffed as a RAR instead, it would fail with a RAR-open error instead.
  TempDir dir;
  const fs::path zipBytes = fixture("sample.zip");
  const fs::path renamed = dir.root / "renamed.cbr";
  std::error_code ec;
  fs::copy_file(zipBytes, renamed, ec);
  CHECK(!ec);
  bool threw = false;
  std::string message;
  try {
    openPageSource(utf8Of(renamed));
  } catch (const std::runtime_error& error) {
    threw = true;
    message = error.what();
  }
  CHECK(threw);
  CHECK(message.find("No pictures") != std::string::npos);
}

void testOpenPageSourceUnsupportedFile() {
  TempDir dir;
  dir.file("not_an_archive.cbz", "just some random bytes, not PK or Rar!");
  bool threw = false;
  std::string message;
  try {
    openPageSource(dir.path() + "/not_an_archive.cbz");
  } catch (const std::runtime_error& error) {
    threw = true;
    message = error.what();
  }
  CHECK(threw);
  CHECK(message.find("not a comic archive") != std::string::npos);
}

}  // namespace

void testPageSource() {
  testSortPages();
  testFindChaptersGroupingAndNaming();
  testFolderPageSource();
  testFolderPageSourceChapters();
  testFolderPageSourceEmptyThrows();
  testZipPageSource();
  testZipPageSourceChapterTarget();
  testRarPageSource();
  testRarPageSourceChapterTarget();
  testSniffsByContentNotExtension();
  testOpenPageSourceUnsupportedFile();
}
