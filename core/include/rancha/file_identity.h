#pragma once
// FILE IDENTITY: what a path looks like to the file system (device, inode/file id, size, mtime, volume).
// Used by the folder scanner's incremental cache and by the per-source manifests (rename / move detection).
#include <cstdint>
#include <filesystem>
#include <string>

namespace rancha {

struct PathInfo {
  bool exists = false;
  bool isDirectory = false;
  bool isSymlink = false;
  bool readable = true;
  std::uint64_t device = 0;
  std::uint64_t inode = 0;
  std::uint64_t volume = 0;
  std::int64_t size = 0;
  std::int64_t mtimeNs = 0;
};

/// Follows symlinks unless `follow` is false. Never throws; a missing/unreadable path gives exists=false.
PathInfo pathInfo(const std::filesystem::path& path, bool follow = true);
PathInfo pathInfoUtf8(const std::string& path, bool follow = true);

/// SHA-1 of the first and last `bytes` of a file and its size (deterministic, cheap partial content hash).
/// Empty when the file cannot be read (or is a directory).
std::string partialFileHash(const std::filesystem::path& path, std::size_t bytes = 64 * 1024);
std::string partialFileHashUtf8(const std::string& path, std::size_t bytes = 64 * 1024);

/// A stable id for the volume a path is on. Linux: /dev/disk/by-uuid when known, otherwise major:minor/source;
/// Windows: drive serial number; other systems: the device number. Empty when the path does not exist.
std::string volumeIdentity(const std::filesystem::path& path);
std::string volumeIdentityUtf8(const std::string& path);

/// True when `path` is the same as `root` or lies below it (lexical, case-insensitive on Windows).
bool pathIsUnder(const std::filesystem::path& path, const std::filesystem::path& root);
bool pathIsUnderUtf8(const std::string& path, const std::string& root);

/// Relative path from `root` to `path` with '/' separators; empty when it is not below `root`.
std::string relativeTo(const std::filesystem::path& path, const std::filesystem::path& root);
std::string relativeToUtf8(const std::string& path, const std::string& root);

/// Normalised comparison key (slashes, and lower case on Windows).
std::string normalizedPathKey(const std::string& path);

}  // namespace rancha
