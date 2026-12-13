#include "rancha/tool_unpack.h"

#include <archive.h>
#include <archive_entry.h>

#include <fstream>
#include <optional>
#include <system_error>
#include <vector>

#include "rancha/wine_downloads.h"

namespace fs = std::filesystem;

namespace rancha {
namespace {

// RAII around a libarchive read handle.
struct Reader {
  struct archive* a = archive_read_new();
  Reader() = default;
  ~Reader() {
    if (a) archive_read_free(a);
  }
  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;
};

std::string errorOf(struct archive* a) {
  const char* text = archive_error_string(a);
  return text ? std::string(text) : std::string("unknown error");
}

std::string pathOf(struct archive_entry* entry) {
  const char* name = archive_entry_pathname_utf8(entry);
  if (!name) name = archive_entry_pathname(entry);
  return name ? std::string(name) : std::string();
}

/// The links already unpacked into `dest`, for resolveLinkInside().
LinkFs diskLinks(const fs::path& dest) {
  LinkFs links;
  links.readLink = [dest](const std::string& rel) -> std::optional<std::string> {
    if (rel.empty()) return std::nullopt;
    std::error_code ec;
    const fs::path path = dest / fs::path(rel);
    if (!fs::is_symlink(fs::symlink_status(path, ec))) return std::nullopt;
    const fs::path target = fs::read_symlink(path, ec);
    if (ec) return std::string("/");  // a link that cannot be read counts as one that leaves
    return target.generic_string();
  };
  links.exists = [dest](const std::string& rel) {
    std::error_code ec;
    return fs::exists(fs::symlink_status(rel.empty() ? dest : dest / fs::path(rel), ec));
  };
  return links;
}

struct Spot {
  std::string folder;  // relative to dest, links on disk already followed; "" = dest itself
  std::string rel;     // folder + the entry's own name
};

/// Where the entry `rel` goes: its folder, with the links already unpacked followed (it must stay inside), then its
/// own name. The name itself is never followed: whatever is there is replaced, not written through.
std::optional<Spot> spotOf(const std::string& rel, const LinkFs& links) {
  const std::size_t slash = rel.rfind('/');
  const std::string name = slash == std::string::npos ? rel : rel.substr(slash + 1);
  Spot spot;
  if (slash != std::string::npos) {
    const std::optional<std::string> folder = resolveLinkInside("", rel.substr(0, slash), links);
    if (!folder) return std::nullopt;
    spot.folder = *folder;
  }
  spot.rel = spot.folder.empty() ? name : spot.folder + "/" + name;
  return spot;
}

fs::perms permsOf(struct archive_entry* entry, unsigned owner) {
  // Only the rwx bits (never setuid/setgid/sticky), and the owner can always use what was unpacked.
  const unsigned bits = (static_cast<unsigned>(archive_entry_perm(entry)) & 0777u) | owner;
  return static_cast<fs::perms>(bits);
}

class Unpacker {
 public:
  Unpacker(const fs::path& dest, std::size_t strip, const std::function<bool(std::uint64_t)>& progress,
           const UnpackLimits& limits)
      : dest_(dest), strip_(strip), progress_(progress), limits_(limits), links_(diskLinks(dest)) {}

  UnpackResult run(const fs::path& archive) {
    Reader reader;
    if (!reader.a) return fail("The archive could not be read.");
    archive_read_support_filter_all(reader.a);
    archive_read_support_format_tar(reader.a);
    if (limits_.zipAnd7z) {
      archive_read_support_format_zip(reader.a);
      archive_read_support_format_7zip(reader.a);
    }
    if (archive_read_open_filename(reader.a, archive.string().c_str(), 65536) != ARCHIVE_OK) {
      return fail("The archive could not be opened (" + errorOf(reader.a) + ").");
    }
    std::size_t entries = 0;
    while (true) {
      struct archive_entry* entry = nullptr;
      const int rc = archive_read_next_header(reader.a, &entry);
      if (rc == ARCHIVE_EOF) break;
      if ((rc != ARCHIVE_OK && rc != ARCHIVE_WARN) || !entry) {
        return fail("The archive is damaged (" + errorOf(reader.a) + ").");
      }
      if (++entries > limits_.maxEntries) return fail("The archive holds too many files.");
      UnpackResult step = unpackEntry(reader.a, entry);
      if (!step.ok) return step;
    }
    if (entries == 0) return fail("The archive is empty or not a tar archive.");
    UnpackResult done;
    done.ok = true;
    return done;
  }

 private:
  static UnpackResult fail(const std::string& error) {
    UnpackResult out;
    out.error = error;
    return out;
  }
  static UnpackResult ok() {
    UnpackResult out;
    out.ok = true;
    return out;
  }
  static UnpackResult unsafe() { return fail("The archive tries to put files outside its own folder, so it was not used."); }

  /// Clears the spot for a new entry: an old file or link there is removed (so nothing is written through a link);
  /// a folder is only kept for a folder entry.
  bool clear(const fs::path& full, bool forFolder) {
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(full, ec);
    if (!fs::exists(status)) return true;
    if (fs::is_directory(status)) return forFolder;
    return fs::remove(full, ec) && !ec;
  }

  bool makeFolder(const std::string& rel) {
    if (rel.empty()) return true;
    std::error_code ec;
    fs::create_directories(dest_ / fs::path(rel), ec);
    return !ec && fs::is_directory(fs::symlink_status(dest_ / fs::path(rel), ec));
  }

  UnpackResult unpackEntry(struct archive* a, struct archive_entry* entry) {
    const EntryPath path = archiveEntryPath(pathOf(entry), strip_);
    if (!path.safe) return unsafe();
    if (path.rel.empty()) {
      archive_read_data_skip(a);
      return ok();
    }
    const std::optional<Spot> spot = spotOf(path.rel, links_);
    if (!spot) return unsafe();
    if (!makeFolder(spot->folder)) return fail("A folder from the archive could not be made.");
    const fs::path full = dest_ / fs::path(spot->rel);
    std::error_code ec;

    const char* hardlink = archive_entry_hardlink_utf8(entry);
    if (hardlink && *hardlink) {
      const EntryPath target = archiveEntryPath(hardlink, strip_);
      if (!target.safe || target.rel.empty()) return unsafe();
      const std::optional<Spot> from = spotOf(target.rel, links_);
      if (!from) return unsafe();
      const fs::path source = dest_ / fs::path(from->rel);
      if (!fs::is_regular_file(fs::symlink_status(source, ec))) return unsafe();
      if (from->rel == spot->rel) {  // a hard link to itself: the file is already there
        archive_read_data_skip(a);
        return ok();
      }
      if (!clear(full, false)) return fail("A file from the archive could not be replaced.");
      fs::create_hard_link(source, full, ec);
      if (ec) return fail("A hard link from the archive could not be made.");
      archive_read_data_skip(a);
      return ok();
    }

    const unsigned type = static_cast<unsigned>(archive_entry_filetype(entry));
    if (type == static_cast<unsigned>(AE_IFDIR)) {
      if (!clear(full, true)) return fail("A folder from the archive could not be made.");
      if (!makeFolder(spot->rel)) return fail("A folder from the archive could not be made.");
      fs::permissions(full, permsOf(entry, 0700u), ec);
      archive_read_data_skip(a);
      return ok();
    }
    if (type == static_cast<unsigned>(AE_IFLNK)) {
      const char* target = archive_entry_symlink_utf8(entry);
      if (!target || !*target) return unsafe();
      if (!resolveLinkInside(spot->folder, target, links_)) return unsafe();
      if (!clear(full, false)) return fail("A link from the archive could not be made.");
      fs::create_symlink(fs::path(target), full, ec);
      if (ec) return fail("A link from the archive could not be made.");
      archive_read_data_skip(a);
      return ok();
    }
    if (type != static_cast<unsigned>(AE_IFREG)) {  // devices, pipes, sockets: never needed
      archive_read_data_skip(a);
      return ok();
    }

    if (!clear(full, false)) return fail("A file from the archive could not be replaced.");
    {
      std::ofstream out(full, std::ios::binary | std::ios::trunc);
      if (!out) return fail("A file from the archive could not be written.");
      std::vector<char> buffer(1 << 16);
      while (true) {
        const la_ssize_t got = archive_read_data(a, buffer.data(), buffer.size());
        if (got < 0) return fail("The archive is damaged (" + errorOf(a) + ").");
        if (got == 0) break;
        written_ += static_cast<std::uint64_t>(got);
        if (written_ > limits_.maxBytes) return fail("The archive unpacks to far more than a Wine or Proton build.");
        out.write(buffer.data(), static_cast<std::streamsize>(got));
        if (!out) return fail("A file from the archive could not be written (is the disk full?).");
        if (progress_ && !progress_(written_)) {
          UnpackResult stopped;
          stopped.cancelled = true;
          return stopped;
        }
      }
    }
    fs::permissions(full, permsOf(entry, 0600u), ec);
    return ok();
  }

  fs::path dest_;
  std::size_t strip_;
  const std::function<bool(std::uint64_t)>& progress_;
  UnpackLimits limits_;
  LinkFs links_;
  std::uint64_t written_ = 0;
};

}  // namespace

UnpackResult unpackToolArchive(const fs::path& archive, const fs::path& dest, std::size_t strip,
                               const std::function<bool(std::uint64_t)>& progress, const UnpackLimits& limits) {
  std::error_code ec;
  if (dest.empty() || fs::exists(fs::symlink_status(dest, ec))) {
    UnpackResult out;
    out.error = "The folder for this build is already there.";
    return out;
  }
  fs::create_directories(dest, ec);
  if (ec) {
    UnpackResult out;
    out.error = "The folder for this build could not be made.";
    return out;
  }
  UnpackResult result = Unpacker(dest, strip, progress, limits).run(archive);
  if (!result.ok) fs::remove_all(dest, ec);  // never follows links, so nothing outside is touched
  return result;
}

}  // namespace rancha
