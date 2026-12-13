#pragma once
// LINUX GAMING (R10b): the Wine / Proton builds Rancha can download, and the checks around such a download.
//
// The ideas come from the Irori launcher (runtime/src/manager.rs, download.rs and core/src/archive_guard.rs: which
// GitHub releases are offered, how the right file and its checksum are picked, and that an archive may never write or
// link outside its own folder). Irori is GPL-3.0 and Rancha is not, so no code was copied: everything here is written
// from scratch, and some rules are stricter (a checksum file that only names another file never counts).
//
// Pure logic: no network and no disk here (the file system is passed in where it matters), so all of it is tested.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/wine.h"

namespace rancha {

// ---- where builds come from
enum class ToolSource { GeProton, ProtonCachyOs, WineKron4ek };
inline constexpr ToolSource kToolSources[] = {ToolSource::GeProton, ToolSource::ProtonCachyOs, ToolSource::WineKron4ek};

const char* toolSourceId(ToolSource source);    // "ge-proton", "proton-cachyos", "wine-kron4ek"
const char* toolSourceName(ToolSource source);  // "GE-Proton", "Proton-CachyOS", "Wine (Kron4ek)"
const char* toolSourceRepo(ToolSource source);  // "GloriousEggroll/proton-ge-custom"...
std::optional<ToolSource> toolSourceFromId(std::string_view id);
WineKind toolSourceKind(ToolSource source);

inline constexpr int kMaxReleasesListed = 30;
/// GitHub's list of the newest releases of a source (`count` is kept within 1-100).
std::string toolReleasesUrl(ToolSource source, int count = kMaxReleasesListed);
/// A file of that source's own GitHub releases (https://github.com/<repo>/releases/download/...). Nothing else is
/// ever downloaded.
bool isToolDownloadUrl(ToolSource source, std::string_view url);

struct ToolAsset {
  std::string name;
  std::string url;
  std::uint64_t size = 0;
};

struct ToolRelease {
  ToolSource source = ToolSource::GeProton;
  std::string tag;
  std::string folder;    // the build's folder once installed: the file name without ".tar.xz" and "-x86_64"
  std::string fileName;  // the archive
  std::string download;
  std::uint64_t size = 0;
  std::string checksum;  // its checksum file, "" = none published
  std::string date;      // "2026-12-01", "" = unknown
  std::string notes;     // its page on GitHub, "" = unknown
  bool prerelease = false;
  bool operator==(const ToolRelease&) const = default;
};

bool isTarball(std::string_view name);   // .tar.gz, .tar.xz, .tar.zst, .tar.bz2
bool isArmBuild(std::string_view name);  // made for ARM (aarch64 / arm64)
/// The archive of this source for an x86-64 PC, or nullptr.
const ToolAsset* pickToolAsset(ToolSource source, const std::vector<ToolAsset>& assets);
/// The strongest checksum file published next to `assetName` (SHA-512 before SHA-256), "" = none.
std::string pickChecksumUrl(std::string_view assetName, const std::vector<ToolAsset>& assets);
/// A name that can be a folder of Rancha's tools: letters, digits and . _ + - only, not starting with a dot.
bool isSafeToolFolder(std::string_view name);
/// The folder for an archive ("GE-Proton10-25.tar.gz" -> "GE-Proton10-25"), "" when that is not a safe name.
std::string toolFolderName(std::string_view fileName);
/// GitHub's answer turned into releases, newest first. Drafts, releases without a fitting file and anything pointing
/// somewhere else are left out. nullopt when the text is not a list.
std::optional<std::vector<ToolRelease>> parseToolReleases(ToolSource source, std::string_view json);

// ---- checksums
enum class DigestKind { Sha512, Sha256 };
/// From the checksum file's name (".sha512sum", ".sha256sum"); nullopt for any other.
std::optional<DigestKind> digestKindOf(std::string_view checksumName);
std::size_t digestHexLength(DigestKind kind);
/// The digest of `fileName` in a sha512sum / sha256sum file ("<hex>  <name>", "<hex> *<name>", or one digest
/// alone), in lower case. A digest of the wrong length never counts, and neither does one given for another file.
std::optional<std::string> parseChecksumFile(std::string_view text, std::string_view fileName, DigestKind kind);
bool checksumMatches(std::string_view expected, std::string_view actual);

// ---- where builds go
/// <tools folder>/proton or <tools folder>/wine (the folders scanWineBuilds looks in first).
std::string toolKindFolder(const WineHost& host, WineKind kind);
/// The folder is a build of that kind: Proton has its "proton" script, Wine its bin/wine (or bin/wine64).
bool isToolBuild(WineKind kind, const std::string& folder, const WineFs& fs);

// ---- archive paths (an archive is untrusted: nothing in it may land or point outside its folder)
struct EntryPath {
  bool safe = true;
  std::string rel;  // "a/b"; "" = nothing left once the leading folders are dropped (the entry is skipped)
};
/// An entry's path inside the folder, with `strip` leading folders dropped. Unsafe when it is absolute, climbs with
/// "..", or holds a backslash.
EntryPath archiveEntryPath(std::string_view raw, std::size_t strip);

/// What the disk already holds in the folder being unpacked; paths are relative to it ("" = the folder itself).
struct LinkFs {
  std::function<std::optional<std::string>(const std::string& rel)> readLink;  // nullopt = not a link
  std::function<bool(const std::string& rel)> exists;                         // anything, links included
};
inline constexpr int kMaxLinkHops = 40;  // like Linux's ELOOP
/// Where a link in the folder `base` that points at `target` ends, relative to the unpacking folder, or nullopt when
/// it leaves it (absolute targets always do). Links already unpacked are followed, so `self -> .` cannot make
/// `self/..` look inside. ".." after a part that does not exist yet is refused: a later entry could make it a link.
std::optional<std::string> resolveLinkInside(std::string_view base, std::string_view target, const LinkFs& fs);

}  // namespace rancha
