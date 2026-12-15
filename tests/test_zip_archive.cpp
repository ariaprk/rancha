// Tests for core/src/zip_archive.cpp: the hand-rolled ZIP/CBZ reader.
// Fixtures live in tests/fixtures/*.zip (built once, not generated at test time), at the path
// baked in by RANCHA_TEST_FIXTURES_DIR (see tests/CMakeLists.txt).
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/zip_archive.h"

using namespace rancha;
namespace fs = std::filesystem;

namespace {

fs::path fixture(const std::string& name) { return fs::path(RANCHA_TEST_FIXTURES_DIR) / name; }

std::string asText(const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

const ZipEntry* findEntry(const ZipArchive& archive, const std::string& name) {
  for (const auto& entry : archive.entries()) {
    if (entry.name == name) return &entry;
  }
  return nullptr;
}

/// A fresh file under the system temp folder, removed again at the end.
struct TempFile {
  fs::path path;
  explicit TempFile(const std::string& suffix) {
    path = fs::temp_directory_path() / ("rancha-zip-test-" + std::to_string(std::random_device{}()) + suffix);
  }
  ~TempFile() {
    std::error_code ec;
    fs::remove(path, ec);
  }
};

void testOpenAndEntries() {
  // sample.zip: a.txt stored (uncompressed), sub/b.txt deflated.
  const ZipArchive archive = ZipArchive::open(fixture("sample.zip"));
  CHECK(archive.entries().size() == 2);
  const ZipEntry* a = findEntry(archive, "a.txt");
  const ZipEntry* b = findEntry(archive, "sub/b.txt");
  CHECK(a != nullptr && b != nullptr);
}

void testReadStoredAndDeflated() {
  ZipArchive archive = ZipArchive::open(fixture("sample.zip"));
  const ZipEntry* a = findEntry(archive, "a.txt");
  const ZipEntry* b = findEntry(archive, "sub/b.txt");
  CHECK(a != nullptr && b != nullptr);
  CHECK(asText(archive.read(*a)) == "hello from a.txt");       // stored
  CHECK(asText(archive.read(*b)) == "nested page content");    // deflated
}

void testPagesFixtureNamesAndJunk() {
  // pages.zip: p1.jpg (stored), Chapter 2/p1.jpg + Chapter 2/p2.jpg (deflated), notes.txt
  // (not a picture), __MACOSX/._p1.jpg (junk Apple metadata entry) — this file just checks the
  // archive layer reads every entry's bytes correctly; filtering junk/non-pictures is
  // page_source's job (see test_page_source.cpp), not the archive's.
  ZipArchive archive = ZipArchive::open(fixture("pages.zip"));
  CHECK(archive.entries().size() == 5);
  const ZipEntry* top = findEntry(archive, "p1.jpg");
  const ZipEntry* ch2p1 = findEntry(archive, "Chapter 2/p1.jpg");
  const ZipEntry* ch2p2 = findEntry(archive, "Chapter 2/p2.jpg");
  const ZipEntry* notes = findEntry(archive, "notes.txt");
  const ZipEntry* junk = findEntry(archive, "__MACOSX/._p1.jpg");
  CHECK(top && ch2p1 && ch2p2 && notes && junk);
  CHECK(asText(archive.read(*top)) == "\xff\xd8\xff\xe0PAGE1-TOP-LEVEL");
  CHECK(asText(archive.read(*ch2p1)) == "\xff\xd8\xff\xe0PAGE2-CHAPTER2");
  CHECK(asText(archive.read(*ch2p2)) == "\xff\xd8\xff\xe0PAGE3-CHAPTER2");
  CHECK(asText(archive.read(*notes)) == "not a page");
}

void testOpenErrors() {
  bool threw = false;
  try {
    ZipArchive::open(fixture("does-not-exist.zip"));
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);

  // Too small to even hold an "end of central directory" record.
  TempFile tiny(".zip");
  {
    std::ofstream out(tiny.path, std::ios::binary);
    out << "hi";
  }
  threw = false;
  try {
    ZipArchive::open(tiny.path);
  } catch (const std::runtime_error& error) {
    threw = true;
    CHECK(std::string(error.what()).find("too small") != std::string::npos);
  }
  CHECK(threw);

  // Big enough, but not a ZIP at all (no EOCD signature anywhere).
  TempFile notZip(".zip");
  {
    std::ofstream out(notZip.path, std::ios::binary);
    out << std::string(100, 'x');
  }
  threw = false;
  try {
    ZipArchive::open(notZip.path);
  } catch (const std::runtime_error& error) {
    threw = true;
    CHECK(std::string(error.what()).find("not a valid ZIP") != std::string::npos);
  }
  CHECK(threw);
}

}  // namespace

void testZipArchive() {
  testOpenAndEntries();
  testReadStoredAndDeflated();
  testPagesFixtureNamesAndJunk();
  testOpenErrors();
}
