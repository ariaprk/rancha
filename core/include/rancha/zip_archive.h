#pragma once
// ZIP ARCHIVE: a small, dependency-free reader for ZIP files (which is what .cbz comics are).
// It reads only the table of contents at first and then pulls out single pages on demand, so a
// 500 MB comic never has to be loaded into memory. Uses zlib's raw inflate for "deflate" entries;
// "stored" (uncompressed) entries are returned as-is.
//
// Port of the Electron app's src/main/reader/zipReader.ts, with ZIP64 support and CRC checks.
// Not supported (a readable std::runtime_error is thrown instead): encrypted archives and exotic
// compression methods other than stored/deflate.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace rancha {

struct ZipEntry {
  std::string name;
  std::uint16_t method = 0;
  std::uint16_t flags = 0;
  std::uint32_t crc = 0;
  std::uint64_t compressedSize = 0;
  std::uint64_t size = 0;    // uncompressed size
  std::uint64_t offset = 0;  // where this entry's local header starts
};

class ZipArchive {
 public:
  /// Opens `path` and reads its table of contents. Throws std::runtime_error with a readable
  /// message when the file is too small, damaged, encrypted-looking (at the directory level),
  /// ZIP64, or not a ZIP at all.
  static ZipArchive open(const std::filesystem::path& path);

  const std::vector<ZipEntry>& entries() const { return entries_; }

  /// Extracts one entry into memory. Throws std::runtime_error for a password-protected entry,
  /// an unsupported compression method, an oversized page (zip-bomb guard) or a damaged local header.
  std::vector<std::uint8_t> read(const ZipEntry& entry);

  /// Reads only the first `maxBytes` of an entry (enough for an image header). Does not verify
  /// the CRC because the rest of the page is never decompressed.
  std::vector<std::uint8_t> readPrefix(const ZipEntry& entry, std::size_t maxBytes);

 private:
  explicit ZipArchive(std::filesystem::path path) : path_(std::move(path)) {}

  std::filesystem::path path_;
  std::vector<ZipEntry> entries_;
};

}  // namespace rancha
