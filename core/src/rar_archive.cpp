#include "rancha/rar_archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <stdexcept>

namespace rancha {
namespace {

// RAII around a libarchive read handle, open for the whole archive's lifetime of this call.
struct ArchiveReader {
  struct archive* a = nullptr;
  explicit ArchiveReader(const std::filesystem::path& path) {
    a = archive_read_new();
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    const int rc = archive_read_open_filename(a, path.string().c_str(), 10240);
    if (rc != ARCHIVE_OK) {
      const std::string message = archive_error_string(a) ? archive_error_string(a) : "unknown error";
      archive_read_free(a);
      a = nullptr;
      throw std::runtime_error("This RAR/CBR archive could not be opened (" + message + ").");
    }
  }
  ~ArchiveReader() {
    if (a) archive_read_free(a);
  }
  ArchiveReader(const ArchiveReader&) = delete;
  ArchiveReader& operator=(const ArchiveReader&) = delete;
};

}  // namespace

RarArchive RarArchive::open(const std::filesystem::path& path) {
  RarArchive archive(path);
  ArchiveReader reader(path);
  struct archive_entry* entry = nullptr;
  while (archive_read_next_header(reader.a, &entry) == ARCHIVE_OK) {
    if (archive_entry_filetype(entry) == AE_IFDIR) continue;
    const char* name = archive_entry_pathname_utf8(entry);
    if (!name) name = archive_entry_pathname(entry);
    RarEntry e;
    e.name = name ? name : "";
    e.size = archive_entry_size(entry);
    archive.entries_.push_back(std::move(e));
  }
  return archive;
}

std::vector<std::uint8_t> RarArchive::read(std::size_t index) {
  if (index >= entries_.size()) throw std::runtime_error("A page could not be found in this RAR archive.");
  const std::string wanted = entries_[index].name;

  ArchiveReader reader(path_);
  struct archive_entry* entry = nullptr;
  while (archive_read_next_header(reader.a, &entry) == ARCHIVE_OK) {
    if (archive_entry_filetype(entry) == AE_IFDIR) continue;
    const char* name = archive_entry_pathname_utf8(entry);
    if (!name) name = archive_entry_pathname(entry);
    if (!name || wanted != name) {
      archive_read_data_skip(reader.a);
      continue;
    }
    const std::int64_t size = archive_entry_size(entry);
    std::vector<std::uint8_t> data(size > 0 ? static_cast<std::size_t>(size) : 0);
    std::size_t at = 0;
    while (at < data.size()) {
      // la_ssize_t (libarchive's signed size): MSVC has no POSIX ssize_t.
      const la_ssize_t got = archive_read_data(reader.a, data.data() + at, data.size() - at);
      if (got < 0) throw std::runtime_error("A page could not be extracted from this RAR archive (it may be damaged or encrypted).");
      if (got == 0) break;
      at += static_cast<std::size_t>(got);
    }
    data.resize(at);
    return data;
  }
  throw std::runtime_error("A page could not be found in this RAR archive.");
}

}  // namespace rancha
