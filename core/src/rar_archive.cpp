#include "rancha/rar_archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <mutex>
#include <stdexcept>

namespace rancha {
namespace {

constexpr std::size_t kMaxPageBytes = 200u * 1024 * 1024;  // same zip-bomb guard as ZIP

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

const char* entryName(struct archive_entry* entry) {
  const char* name = archive_entry_pathname_utf8(entry);
  if (!name) name = archive_entry_pathname(entry);
  return name ? name : "";
}

std::string archiveError(struct archive* a, const char* fallback) {
  const char* text = a ? archive_error_string(a) : nullptr;
  return text && *text ? std::string(text) : std::string(fallback);
}

}  // namespace

struct RarArchive::Impl {
  std::mutex mutex;
  ArchiveReader* reader = nullptr;  // persistent handle so sequential reads do not rescan the archive
  std::size_t nextIndex = 0;        // index in entries_ the handle will return next
  std::size_t cursor = 0;           // how many file entries have been walked so far

  ~Impl() { close(); }
  void close() {
    delete reader;
    reader = nullptr;
    nextIndex = 0;
    cursor = 0;
  }
};

RarArchive::RarArchive(std::filesystem::path path) : path_(std::move(path)), impl_(std::make_unique<Impl>()) {}
RarArchive::~RarArchive() = default;
RarArchive::RarArchive(RarArchive&&) noexcept = default;
RarArchive& RarArchive::operator=(RarArchive&&) noexcept = default;

RarArchive RarArchive::open(const std::filesystem::path& path) {
  RarArchive archive(path);
  ArchiveReader reader(path);
  struct archive_entry* entry = nullptr;
  int rc = ARCHIVE_OK;
  while ((rc = archive_read_next_header(reader.a, &entry)) == ARCHIVE_OK) {
    if (archive_entry_filetype(entry) == AE_IFDIR) continue;
    if (archive_entry_is_encrypted(entry) != 0) {
      throw std::runtime_error("This RAR/CBR archive is password-protected, which is not supported.");
    }
    RarEntry e;
    e.name = entryName(entry);
    e.size = archive_entry_size(entry);
    if (e.size > static_cast<std::int64_t>(kMaxPageBytes)) {
      throw std::runtime_error("A file in this RAR/CBR archive is unreasonably large.");
    }
    archive.entries_.push_back(std::move(e));
  }
  if (rc != ARCHIVE_EOF) {
    const std::string message = archiveError(reader.a, "unknown error");
    if (message.find("encrypt") != std::string::npos || message.find("password") != std::string::npos) {
      throw std::runtime_error("This RAR/CBR archive is password-protected, which is not supported.");
    }
    throw std::runtime_error("This RAR/CBR archive is damaged or uses an unsupported RAR feature (" + message + ").");
  }
  return archive;
}

std::vector<std::uint8_t> RarArchive::read(std::size_t index) {
  if (index >= entries_.size()) throw std::runtime_error("A page could not be found in this RAR archive.");
  std::lock_guard<std::mutex> lock(impl_->mutex);
  const std::string wanted = entries_[index].name;

  // Reuse the open handle for a sequential read; otherwise reopen and walk to the entry.
  bool reopened = false;
  if (!impl_->reader || impl_->nextIndex > index) {
    impl_->close();
    impl_->reader = new ArchiveReader(path_);
    impl_->nextIndex = 0;
    impl_->cursor = 0;
    reopened = true;
  }

  struct archive_entry* entry = nullptr;
  int rc = ARCHIVE_OK;
  while (true) {
    if (impl_->cursor > index && !reopened) {
      impl_->close();
      impl_->reader = new ArchiveReader(path_);
      impl_->nextIndex = 0;
      impl_->cursor = 0;
      reopened = true;
    }
    rc = archive_read_next_header(impl_->reader->a, &entry);
    if (rc != ARCHIVE_OK) {
      if (rc != ARCHIVE_EOF && impl_->cursor <= index) {
        const std::string message = archiveError(impl_->reader->a, "unknown error");
        impl_->close();
        throw std::runtime_error("A page could not be read from this RAR archive (" + message + ").");
      }
      impl_->close();
      throw std::runtime_error("A page could not be found in this RAR archive.");
    }
    if (archive_entry_filetype(entry) == AE_IFDIR) continue;
    if (impl_->cursor != index) {
      archive_read_data_skip(impl_->reader->a);
      ++impl_->cursor;
      impl_->nextIndex = impl_->cursor;
      continue;
    }
    // Found the entry at entries_[index]. A folder view or a changed archive could shift names;
    // trust the index but require the name to match so we never extract the wrong picture.
    const std::string name = entryName(entry);
    if (name != wanted) {
      impl_->close();
      throw std::runtime_error("A page could not be found in this RAR archive.");
    }
    if (archive_entry_is_encrypted(entry) != 0) {
      impl_->close();
      throw std::runtime_error("A page in this RAR archive is password-protected, which is not supported.");
    }
    const std::int64_t declared = archive_entry_size(entry);
    if (declared > static_cast<std::int64_t>(kMaxPageBytes)) {
      impl_->close();
      throw std::runtime_error("A page in this RAR archive is unreasonably large.");
    }
    std::vector<std::uint8_t> data;
    if (declared > 0) data.reserve(static_cast<std::size_t>(declared));
    std::uint8_t chunk[64 * 1024];
    while (true) {
      const la_ssize_t got = archive_read_data(impl_->reader->a, chunk, sizeof(chunk));
      if (got < 0) {
        const std::string message = archiveError(impl_->reader->a, "the data is damaged");
        impl_->close();
        if (message.find("encrypt") != std::string::npos || message.find("password") != std::string::npos)
          throw std::runtime_error("A page in this RAR archive is password-protected, which is not supported.");
        throw std::runtime_error("A page could not be extracted from this RAR archive (" + message + ").");
      }
      if (got == 0) break;
      if (data.size() + static_cast<std::size_t>(got) > kMaxPageBytes) {
        impl_->close();
        throw std::runtime_error("A page in this RAR archive is unreasonably large.");
      }
      data.insert(data.end(), chunk, chunk + got);
    }
    if (declared > 0 && data.size() != static_cast<std::size_t>(declared)) {
      impl_->close();
      throw std::runtime_error("A page could not be extracted fully from this RAR archive (it is damaged).");
    }
    if (data.empty() && declared > 0) {
      impl_->close();
      throw std::runtime_error("A page could not be extracted from this RAR archive (it may be damaged).");
    }
    ++impl_->cursor;
    impl_->nextIndex = impl_->cursor;
    return data;
  }
}

}  // namespace rancha
