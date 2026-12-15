#pragma once
// EMULATOR DOWNLOADS (R10f): the emulators Rancha can download itself, on Linux and on Windows, like the Wine /
// Proton builds of R10b.
//
// The idea comes from the Irori launcher (assets/engines/*.json and engines/src/releases.rs: each emulator names the
// GitHub project it is released on and the shape of its file for every system). Irori is GPL-3.0 and Rancha is not,
// so nothing was copied: the list and the matching below are written from scratch (simple `*` patterns, no regex).
//
// Pure logic: no network and no disk here, so all of it is tested.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rancha {

enum class EmuHost { Linux, Windows };
/// The system Rancha was built for.
EmuHost currentEmuHost();

struct EmulatorDownload {
  const char* id;       // "duckstation"
  const char* name;     // "DuckStation"
  const char* preset;   // the emulator preset (rancha/emulators.h) the downloaded program is set up with
  const char* license;  // shown to the user before downloading
  const char* linuxRepo;       // "" = no Linux build is offered
  const char* linuxAsset;      // the file to download, a pattern where * stands for any text (never a '/')
  const char* linuxProgram;    // the program inside it when the file is an archive; "" = the file is the AppImage
  const char* windowsRepo;     // "" = no Windows build is offered
  const char* windowsAsset;    // the .zip / .7z
  const char* windowsProgram;  // the .exe inside it
};

const std::vector<EmulatorDownload>& emulatorDownloads();
const EmulatorDownload* findEmulatorDownload(std::string_view id);
bool emulatorOffered(const EmulatorDownload& emu, EmuHost host);
std::string emulatorRepo(const EmulatorDownload& emu, EmuHost host);  // "" = not offered there

/// `*` matches any text without a '/'; everything else must be equal (case-sensitive).
bool globMatch(std::string_view pattern, std::string_view name);

inline constexpr int kMaxEmulatorReleases = 20;
/// GitHub's list of the newest releases (`count` kept within 1-100); "" when the emulator is not offered there.
std::string emulatorReleasesUrl(const EmulatorDownload& emu, EmuHost host, int count = kMaxEmulatorReleases);
/// GitHub's newest stable release alone ("" when not offered). Projects with nightly pre-releases (PCSX2) can push
/// every stable release out of the list above; then this one is asked for (the idea comes from Irori).
std::string emulatorLatestReleaseUrl(const EmulatorDownload& emu, EmuHost host);
/// A file of that emulator's own GitHub releases for this system. Nothing else is ever downloaded.
bool isEmulatorDownloadUrl(const EmulatorDownload& emu, EmuHost host, std::string_view url);

enum class EmulatorPackage { AppImage, Zip, SevenZip };
/// From the file name (case does not matter); nullopt for anything Rancha does not install.
std::optional<EmulatorPackage> emulatorPackageOf(std::string_view fileName);

struct EmulatorRelease {
  std::string tag;
  /// What the user sees and what the install folder is named after: the tag without a leading "v" ("2.8.2"), or,
  /// for a rolling tag with no number in it (DuckStation's "latest"), the day its file was built ("2026-11-26").
  std::string version;
  std::string folder;    // "<id>-<tag>", the folder it is installed in; always a safe name
  std::string fileName;  // the AppImage or archive
  std::string download;
  std::uint64_t size = 0;
  std::string checksum;  // its checksum file, "" = none published
  std::string date;      // "2026-12-01", "" = unknown
  std::string notes;     // its page on GitHub, "" = unknown
  bool prerelease = false;
  bool operator==(const EmulatorRelease&) const = default;
};

/// The installed folder's name for a release, "" when the tag cannot make a safe one.
std::string emulatorFolderName(const EmulatorDownload& emu, std::string_view tag);
/// GitHub's answer turned into releases, newest first. Drafts, releases without a fitting file and anything pointing
/// somewhere else are left out. nullopt when the text is not a list.
std::optional<std::vector<EmulatorRelease>> parseEmulatorReleases(const EmulatorDownload& emu, EmuHost host,
                                                                  std::string_view json);
/// The release to install: the newest one that is not a pre-release (the list is newest first). nullopt = none.
std::optional<EmulatorRelease> latestStableEmulatorRelease(const std::vector<EmulatorRelease>& releases);
/// Orders two versions part by part, numbers as numbers ("2.10" > "2.9", "2026-12-12" > "2026-11-26").
/// Negative when `a` is older, 0 when the same, positive when newer.
int compareEmulatorVersions(std::string_view a, std::string_view b);

inline constexpr int kMaxProgramDepth = 2;  // the program may sit in the folder or up to this many folders below
/// The program to start among the installed folder's files ("a/b.exe", relative, '/' between parts): the first whose
/// name fits, the least deep first, then by name. "" = none.
std::string pickEmulatorProgram(const EmulatorDownload& emu, EmuHost host, const std::vector<std::string>& files);

}  // namespace rancha
