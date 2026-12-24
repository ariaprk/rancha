#pragma once
// Self-update helpers shared by the Qt app and the tiny Windows updater helper.
// Everything here is plain C++20 (no Qt) so the helper can be a small standalone executable.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/file_kinds.h"

namespace rancha {

/// A parsed version string ("2.1.0", "v2.1.0", "2.2.0-beta.1"). Build metadata ("+...") is ignored.
struct Version {
  std::vector<int> core;
  std::vector<std::string> pre;
  bool hasPre = false;
  bool valid = false;
};

std::optional<Version> parseVersion(std::string_view text);
int compareVersions(std::string_view a, std::string_view b);
bool isValidVersion(std::string_view text);
std::string normalizedVersion(std::string_view text);

/// One downloadable GitHub release asset.
struct UpdateAsset {
  std::string name;
  std::string url;
  std::uint64_t size = 0;
  std::string digest;  // GitHub's "sha256:<hex>" when present, otherwise empty.
};

/// True when the asset name is a safe single file name (no directory parts).
bool isSafeAssetFileName(std::string_view name);
/// True when this release asset belongs to the given platform's Rancha download.
bool isUpdateAssetForPlatform(std::string_view name, Platform platform);
/// Picks the best asset for `platform`; prefers the exact new naming scheme for `version`.
std::optional<std::size_t> selectUpdateAsset(const std::vector<UpdateAsset>& assets,
                                             Platform platform, std::string_view version);

/// Replaces `target` with `source`, keeping the previous target at `backup` (overwriting any older
/// backup, so only one backup exists). The copy is staged next to the target and renamed into
/// place, and the target is restored if the final rename fails. Linux can do this while the old
/// executable is still running.
bool replaceFileWithBackup(const std::filesystem::path& source, const std::filesystem::path& target,
                           const std::filesystem::path& backup, std::string* error = nullptr);

/// Recursively copies a directory's contents (permissions included) into `dest`. `dest` must not
/// exist yet. Returns false and sets `error` on failure.
bool copyDirectoryRecursive(const std::filesystem::path& source, const std::filesystem::path& dest,
                            std::string* error = nullptr);

/// Moves `staging` over `target`, keeping the previous target at `backup` (overwriting any older
/// backup). If the final move fails the previous target is restored from the backup. Used by the
/// Windows updater after the old process exits, because Windows cannot replace running executables.
bool replaceDirectoryWithBackup(const std::filesystem::path& staging, const std::filesystem::path& target,
                                const std::filesystem::path& backup, std::string* error = nullptr);

/// Removes a file or directory if it exists; returns true when nothing remains.
bool removePathRecursive(const std::filesystem::path& path, std::string* error = nullptr);

}  // namespace rancha
