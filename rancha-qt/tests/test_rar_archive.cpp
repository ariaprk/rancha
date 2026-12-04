// Tests for core/src/rar_archive.cpp: the libarchive-backed RAR/CBR reader.
// Fixtures live in tests/fixtures/*.rar (built once, not generated at test time), at the path
// baked in by RANCHA_TEST_FIXTURES_DIR (see tests/CMakeLists.txt).
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/rar_archive.h"

using namespace rancha;
namespace fs = std::filesystem;

namespace {

fs::path fixture(const std::string& name) { return fs::path(RANCHA_TEST_FIXTURES_DIR) / name; }

std::string asText(const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

std::optional<std::size_t> indexOf(const RarArchive& archive, const std::string& name) {
  const auto& entries = archive.entries();
  for (std::size_t i = 0; i < entries.size(); ++i) {
    if (entries[i].name == name) return i;
  }
  return std::nullopt;
}

void testOpenAndEntries() {
  // sample.rar: a.txt and sub/b.txt, both plain files, no folder entries of their own.
  const RarArchive archive = RarArchive::open(fixture("sample.rar"));
  CHECK(archive.entries().size() == 2);
  const auto a = indexOf(archive, "a.txt");
  const auto b = indexOf(archive, "sub/b.txt");
  CHECK(a.has_value() && b.has_value());
  CHECK(archive.entries()[*a].size == 16);
  CHECK(archive.entries()[*b].size == 19);
}

void testReadByIndex() {
  RarArchive archive = RarArchive::open(fixture("sample.rar"));
  const auto a = indexOf(archive, "a.txt");
  const auto b = indexOf(archive, "sub/b.txt");
  CHECK(a.has_value() && b.has_value());
  CHECK(asText(archive.read(*a)) == "hello from a.txt");
  CHECK(asText(archive.read(*b)) == "nested page content");
}

void testPagesFixtureNamesAndFolderEntrySkipped() {
  // pages.rar: p1.jpg, Chapter 2/p1.jpg, Chapter 2/p2.jpg, notes.txt, plus a "Chapter 2/" folder
  // entry which open() must skip (only files are listed, like the Electron app's reader).
  RarArchive archive = RarArchive::open(fixture("pages.rar"));
  CHECK(archive.entries().size() == 4);
  const auto top = indexOf(archive, "p1.jpg");
  const auto ch2p1 = indexOf(archive, "Chapter 2/p1.jpg");
  const auto ch2p2 = indexOf(archive, "Chapter 2/p2.jpg");
  const auto notes = indexOf(archive, "notes.txt");
  CHECK(top && ch2p1 && ch2p2 && notes);
  CHECK(asText(archive.read(*top)) == "\xff\xd8\xff\xe0PAGE1-TOP-LEVEL");
  CHECK(asText(archive.read(*ch2p1)) == "\xff\xd8\xff\xe0PAGE2-CHAPTER2");
  CHECK(asText(archive.read(*ch2p2)) == "\xff\xd8\xff\xe0PAGE3-CHAPTER2");
  CHECK(asText(archive.read(*notes)) == "not a page");
}

void testOpenAndReadErrors() {
  bool threw = false;
  try {
    RarArchive::open(fixture("does-not-exist.rar"));
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);

  // A valid-ish file that is not actually a RAR (reuse the ZIP fixture: wrong magic bytes).
  threw = false;
  try {
    RarArchive::open(fixture("sample.zip"));
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);

  // An out-of-range index into an archive that *did* open successfully.
  RarArchive archive = RarArchive::open(fixture("sample.rar"));
  threw = false;
  try {
    archive.read(archive.entries().size() + 5);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);
}

}  // namespace

void testRarArchive() {
  testOpenAndEntries();
  testReadByIndex();
  testPagesFixtureNamesAndFolderEntrySkipped();
  testOpenAndReadErrors();
}
