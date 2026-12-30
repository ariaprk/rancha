#pragma once
// RAR ARCHIVE: a thin libarchive wrapper for .rar/.cbr comics. RAR's format is far more complex
// than ZIP (solid archives, multiple compression generations, recovery records...), so unlike
// zip_archive.h this does not re-implement the format: it drives libarchive, which already
// supports it, the same way the app's RAR/CBR entry in pageSources.ts drove the optional
// "node-unrar-js" package. Still exposes the entries-first-then-read-on-demand shape used
// everywhere else in the reader.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace rancha {

struct RarEntry {
  std::string name;
  std::int64_t size = 0;
};

class RarArchive {
 public:
  /// Opens `path` and lists its entries. Throws std::runtime_error with a readable message when
  /// the file cannot be opened, is encrypted, or is not a valid RAR archive.
  static RarArchive open(const std::filesystem::path& path);
  ~RarArchive();

  const std::vector<RarEntry>& entries() const { return entries_; }

  /// Extracts one entry into memory, by its index in entries(). Throws std::runtime_error when
  /// the entry cannot be found or extracted (e.g. it is itself password-protected).
  std::vector<std::uint8_t> read(std::size_t index);

 private:
  struct Impl;
  explicit RarArchive(std::filesystem::path path);
  RarArchive(RarArchive&&) noexcept;
  RarArchive& operator=(RarArchive&&) noexcept;
  RarArchive(const RarArchive&) = delete;
  RarArchive& operator=(const RarArchive&) = delete;

  std::filesystem::path path_;
  std::vector<RarEntry> entries_;
  std::unique_ptr<Impl> impl_;
};

}  // namespace rancha
