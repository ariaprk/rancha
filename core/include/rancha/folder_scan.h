#pragma once
// FOLDER SCAN: looks through a folder on the PC and builds a preview tree of what could be added to the library:
// programs, videos, comics/PDFs, music, ROMs, and folders of pictures (which become one readable comic each).
// Nothing is changed on disk or in the library by scanning.
//
// Port of the Electron app's src/main/folderScan.ts (and the "Add a folder" preview logic of
// src/renderer/src/lib/scanTree.ts, see scan_tree.h).
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "rancha/file_kinds.h"
#include "rancha/item.h"

namespace rancha {

inline constexpr int kMaxScanNodes = 5000;

struct ScanNode {
  std::string id;  // unique inside one scan (its path)
  std::string name;
  ItemKind kind = ItemKind::Collection;
  std::optional<std::string> target;  // not for collections
  std::vector<ScanNode> children;     // only for collections
  bool duplicate = false;             // already in the library (same location)
  bool suggested = true;              // false = probably not wanted (installers...), unticked at first
  // File-system identity of this node (directory for collections and folder-comics). Filled by scanFolder.
  std::uint64_t device = 0;
  std::uint64_t inode = 0;
  std::int64_t size = 0;
  std::int64_t mtimeNs = 0;
  bool infoValid = false;
};

/// What the user says the folder contains; decides what the scan looks for.
enum class ScanContent { Games, Roms, Videos, Comics, Music, All };
const char* toString(ScanContent content);
ScanContent scanContentFromString(const std::string& text);  // unknown text gives All

/// One directory listing cached by the folder scanner (incremental scans skip readdir when the directory
/// and its mtime/inode did not change). The cache is owned by the caller (the per-source manifest).
struct CachedDirent {
  std::string name;
  bool isFile = false;
  bool isDirectory = false;
  bool isSymlink = false;
};
struct DirCacheEntry {
  std::int64_t mtimeNs = 0;
  std::uint64_t device = 0;
  std::uint64_t inode = 0;
  bool valid = false;
  std::vector<CachedDirent> entries;
};
using DirCache = std::map<std::string, DirCacheEntry>;  // key: relative directory path ("" = root), '/' separators

struct ScanOptions {
  bool subfolders = true;  // look inside sub-folders too
  ScanContent content = ScanContent::All;
  bool allPrograms = false;  // games: every program of a game folder instead of the best guess
  bool gameFolders = false;  // ROMs: every sub-folder is ONE game (Wii U, PS3...)
  // Extra ignore globs for this folder ("*.tmp", "Extras/*", "some-dir"). Built-in system noise is always skipped.
  std::vector<std::string> ignorePatterns;
  // Optional incremental directory listing cache. Updated in place with every directory that had to be read.
  DirCache* dirCache = nullptr;
};

struct FolderScan {
  std::string rootPath;
  std::string rootName;
  std::vector<ScanNode> nodes;
  int ignoredFiles = 0;    // files of unsupported types that were skipped
  int unreadable = 0;      // folders that could not be opened
  bool truncated = false;  // too many things found; the list was cut off
};

/// `rootPath` is UTF-8. Reads the real file system.
FolderScan scanFolder(const std::string& rootPath, const ScanOptions& options, Platform platform = kPlatform);

/// Marks nodes whose location is already in the library (keys made with pathKey).
void markDuplicates(std::vector<ScanNode>& nodes, const std::unordered_set<std::string>& existingKeys,
                    bool windowsPaths);

/// A program found inside a game folder.
struct ScanProgram {
  std::string path;
  std::string stem;
  int depth = 0;
  bool helper = false;  // an uninstaller, redistributable, crash reporter...
};
bool isHelperProgram(const std::string& stem);

/// Built-in noise / system files that a library scan never includes (Thumbs.db, desktop.ini, __MACOSX...).
bool isDefaultIgnoredName(const std::string& name, bool isDirectory);
/// A simple case-insensitive-with-system-rules glob matcher ("*", "?", "**").
bool matchIgnorePattern(const std::string& pattern, const std::string& relativePath, const std::string& name,
                        bool isDirectory);
/// Higher = more likely to be the program that starts the game. `size` in bytes.
double scoreProgram(const ScanProgram& program, const std::string& folderName, double size);

}  // namespace rancha
