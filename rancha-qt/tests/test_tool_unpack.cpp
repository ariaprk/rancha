// Tests for unpacking a downloaded Wine / Proton tarball (core/src/tool_unpack.cpp): a normal build lands with its
// files, links and hard links, and an archive that tries to write or link outside its folder is refused as a whole.
// The tarballs are written at test time with libarchive.
#include <archive.h>
#include <archive_entry.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "check.h"
#include "rancha/tool_unpack.h"

namespace fs = std::filesystem;

namespace {

struct Item {
  std::string path;
  char type = 'f';  // f = file, d = folder, l = link, h = hard link
  std::string data;  // a file's contents, or a link's target
  unsigned perm = 0644;
};

void writeTar(const fs::path& file, const std::vector<Item>& items) {
  struct archive* a = archive_write_new();
  archive_write_add_filter_gzip(a);
  archive_write_set_format_pax_restricted(a);
  archive_write_open_filename(a, file.string().c_str());
  for (const Item& item : items) {
    struct archive_entry* e = archive_entry_new();
    archive_entry_set_pathname(e, item.path.c_str());
    archive_entry_set_perm(e, item.perm);
    if (item.type == 'd') {
      archive_entry_set_filetype(e, AE_IFDIR);
    } else if (item.type == 'l') {
      archive_entry_set_filetype(e, AE_IFLNK);
      archive_entry_set_symlink(e, item.data.c_str());
    } else if (item.type == 'h') {
      archive_entry_set_filetype(e, AE_IFREG);
      archive_entry_set_hardlink(e, item.data.c_str());
      archive_entry_set_size(e, 0);
    } else {
      archive_entry_set_filetype(e, AE_IFREG);
      archive_entry_set_size(e, static_cast<la_int64_t>(item.data.size()));
    }
    archive_write_header(a, e);
    if (item.type == 'f' && !item.data.empty()) archive_write_data(a, item.data.data(), item.data.size());
    archive_entry_free(e);
  }
  archive_write_free(a);
}

std::string readAll(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

bool there(const fs::path& path) {
  std::error_code ec;
  return fs::exists(fs::symlink_status(path, ec));
}

/// Unpacks `items` into a new folder; true when it was refused and nothing is left (inside or outside).
bool refused(const fs::path& root, const std::string& name, const std::vector<Item>& items) {
  const fs::path tar = root / (name + ".tar.gz");
  const fs::path dest = root / ("out-" + name);
  writeTar(tar, items);
  const rancha::UnpackResult result = rancha::unpackToolArchive(tar, dest, 1);
  return !result.ok && !result.cancelled && !result.error.empty() && !there(dest) && !there(root / "evil") &&
         !there(root / "evil.txt");
}

}  // namespace

void testToolUnpack() {
  std::random_device rd;
  const fs::path root = fs::temp_directory_path() / ("rancha-unpack-test-" + std::to_string(rd()) + std::to_string(rd()));
  std::error_code ec;
  fs::create_directories(root, ec);
  CHECK(!ec);

  // A normal build: folders, an executable script, a link and a hard link, one top folder to drop.
  {
    const fs::path tar = root / "GE-Proton10-25.tar.gz";
    writeTar(tar, {
                      {"GE-Proton10-25/", 'd', "", 0755},
                      {"GE-Proton10-25/proton", 'f', "#!/usr/bin/env python3\n", 0755},
                      {"GE-Proton10-25/files/bin/wine", 'f', "wine", 04755},
                      {"GE-Proton10-25/files/lib", 'l', "bin"},
                      {"GE-Proton10-25/files/lib/extra", 'f', "through an inside link"},
                      {"GE-Proton10-25/files/wine-copy", 'h', "GE-Proton10-25/files/bin/wine"},
                      {"GE-Proton10-25/version", 'f', "", 0},
                  });
    const fs::path dest = root / "tools" / "GE-Proton10-25";
    std::uint64_t seen = 0;
    const rancha::UnpackResult result = rancha::unpackToolArchive(tar, dest, 1, [&seen](std::uint64_t written) {
      seen = written;
      return true;
    });
    CHECK(result.ok);
    CHECK(result.error.empty());
    CHECK(readAll(dest / "proton") == "#!/usr/bin/env python3\n");
    CHECK((fs::status(dest / "proton").permissions() & fs::perms::owner_exec) != fs::perms::none);
    CHECK(readAll(dest / "files/bin/wine") == "wine");
    // setuid is never kept.
    CHECK((fs::status(dest / "files/bin/wine").permissions() & fs::perms::set_uid) == fs::perms::none);
    CHECK(fs::is_symlink(dest / "files/lib"));
    CHECK(fs::read_symlink(dest / "files/lib") == fs::path("bin"));
    CHECK(readAll(dest / "files/bin/extra") == "through an inside link");
    CHECK(readAll(dest / "files/wine-copy") == "wine");
    CHECK(fs::hard_link_count(dest / "files/bin/wine") == 2);
    // A file that came with no rights at all can still be read by its owner.
    CHECK((fs::status(dest / "version").permissions() & fs::perms::owner_read) != fs::perms::none);
    CHECK(seen > 0);

    // The same folder again: refused, and the build already there is left alone.
    const rancha::UnpackResult again = rancha::unpackToolArchive(tar, dest, 1);
    CHECK(!again.ok && !again.error.empty());
    CHECK(readAll(dest / "proton") == "#!/usr/bin/env python3\n");
  }

  // Anything that climbs or points out of the folder stops the whole unpacking.
  CHECK(refused(root, "climb", {{"top/ok", 'f', "x"}, {"top/../../evil.txt", 'f', "x"}}));
  CHECK(refused(root, "absolute", {{"top/ok", 'f', "x"}, {"/top/evil.txt", 'f', "x"}}));
  CHECK(refused(root, "link-abs", {{"top/evil", 'l', "/etc"}}));
  CHECK(refused(root, "link-up", {{"top/evil", 'l', "../.."}}));
  CHECK(refused(root, "link-chain", {{"top/self", 'l', "."}, {"top/evil", 'l', "self/../.."}}));
  CHECK(refused(root, "link-new", {{"top/evil", 'l', "later/../.."}}));
  CHECK(refused(root, "hard-out", {{"top/evil", 'h', "../evil.txt"}}));
  CHECK(refused(root, "hard-link", {{"top/l", 'l', "x"}, {"top/x", 'f', "x"}, {"top/evil", 'h', "top/l"}}));
  CHECK(refused(root, "backslash", {{"top/a\\..\\..\\evil.txt", 'f', "x"}}));

  // A link replaced by a file is replaced, never written through.
  {
    const fs::path tar = root / "replace.tar.gz";
    writeTar(tar, {{"top/target", 'f', "keep"}, {"top/x", 'l', "target"}, {"top/x", 'f', "new"}});
    const fs::path dest = root / "out-replace";
    CHECK(rancha::unpackToolArchive(tar, dest, 1).ok);
    CHECK(readAll(dest / "target") == "keep");
    CHECK(!fs::is_symlink(dest / "x"));
    CHECK(readAll(dest / "x") == "new");
  }

  // Cancelled, too big, not an archive: nothing is left behind.
  {
    const fs::path tar = root / "big.tar.gz";
    writeTar(tar, {{"top/a", 'f', std::string(300000, 'a')}});
    const fs::path dest = root / "out-cancel";
    const rancha::UnpackResult cancelled = rancha::unpackToolArchive(tar, dest, 1, [](std::uint64_t) { return false; });
    CHECK(!cancelled.ok && cancelled.cancelled && cancelled.error.empty());
    CHECK(!there(dest));

    // Not "small": windows.h (rpcndr.h) defines small as char.
    rancha::UnpackLimits tight;
    tight.maxBytes = 1000;
    const rancha::UnpackResult tooBig = rancha::unpackToolArchive(tar, dest, 1, {}, tight);
    CHECK(!tooBig.ok && !tooBig.error.empty() && !there(dest));
    tight = {};
    tight.maxEntries = 0;
    CHECK(!rancha::unpackToolArchive(tar, dest, 1, {}, tight).ok && !there(dest));

    const fs::path junk = root / "junk.tar.gz";
    std::ofstream(junk) << "<html>Not Found</html>";
    const rancha::UnpackResult bad = rancha::unpackToolArchive(junk, dest, 1);
    CHECK(!bad.ok && !bad.error.empty() && !there(dest));
    CHECK(!rancha::unpackToolArchive(root / "missing.tar.gz", dest, 1).ok && !there(dest));
    CHECK(!rancha::unpackToolArchive(tar, fs::path(), 1).ok);
  }

  fs::remove_all(root, ec);
}
