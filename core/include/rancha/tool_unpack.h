#pragma once
// LINUX GAMING (R10b): unpacking a downloaded Wine / Proton tarball into Rancha's tools folder, safely.
//
// The archive is untrusted: no entry may be written, or linked, outside the folder being filled. Every path goes
// through archiveEntryPath() and every link (and every folder an entry is written into) through resolveLinkInside()
// (rancha/wine_downloads.h), so links that are already unpacked are followed before anything is written. The idea is
// Irori's (core/src/archive_guard.rs); the code is Rancha's own.
//
// Uses libarchive (like rar_archive.cpp). Only the Linux build downloads tools; the Windows cross-check leaves it out.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace rancha {

struct UnpackLimits {
  std::uint64_t maxBytes = 16ull << 30;  // all the files together (a Proton build is about 1-2 GB unpacked)
  std::size_t maxEntries = 500000;
  bool zipAnd7z = false;  // also .zip and .7z archives (the emulator downloads), not only tarballs
};

struct UnpackResult {
  bool ok = false;
  bool cancelled = false;
  std::string error;  // for the user; "" when ok or cancelled
};

/// Unpacks the tarball `archive` (.tar.gz / .xz / .zst / .bz2) into `dest`, which must not exist yet, with `strip`
/// leading folders dropped from every path. Files, folders, links and hard links inside the folder are kept; device
/// files and the like are skipped; anything pointing or climbing out stops the whole unpacking. When it fails or is
/// cancelled, `dest` is removed again. `progress` gets the bytes written so far and returns false to cancel.
UnpackResult unpackToolArchive(const std::filesystem::path& archive, const std::filesystem::path& dest, std::size_t strip,
                               const std::function<bool(std::uint64_t written)>& progress = {},
                               const UnpackLimits& limits = {});

}  // namespace rancha
