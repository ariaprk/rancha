#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "rancha/app_update.h"

namespace {

namespace fs = std::filesystem;

fs::path makeTempDir() {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path dir = fs::temp_directory_path() / ("rancha-app-update-" + std::to_string(stamp));
  fs::create_directories(dir);
  return dir;
}

void writeText(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

std::string readText(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

}  // namespace

void testAppUpdate() {
  using namespace rancha;

  // Version parsing/comparison.
  CHECK(parseVersion("2.1.0").has_value());
  CHECK(parseVersion("v2.1.0").has_value());
  CHECK(parseVersion("2.2.0-beta.1").has_value());
  CHECK(!parseVersion("").has_value());
  CHECK(!parseVersion("abc").has_value());
  CHECK(!parseVersion("2.1.0-").has_value());
  CHECK(compareVersions("2.1.0", "2.0.2") > 0);
  CHECK(compareVersions("v2.1.0", "2.1.0") == 0);
  CHECK(compareVersions("2.2.0-beta.1", "2.2.0") < 0);
  CHECK(compareVersions("2.2.0-beta.2", "2.2.0-beta.1") > 0);
  CHECK(compareVersions("2.2.0-beta.10", "2.2.0-beta.2") > 0);
  CHECK(compareVersions("2.2.0-alpha", "2.2.0-beta") < 0);
  CHECK(compareVersions("2.1.0+build.7", "2.1.0") == 0);
  CHECK(compareVersions("2.1", "2.1.0") == 0);
  CHECK(isValidVersion("v3.0.0"));
  CHECK(!isValidVersion("3..0"));
  CHECK(normalizedVersion(" v2.1.0 ") == "2.1.0");

  // Asset matching.
  CHECK(isUpdateAssetForPlatform("Rancha-2.1.0-linux-x86_64.AppImage", Platform::Linux));
  CHECK(!isUpdateAssetForPlatform("Rancha-2.1.0-windows-x86_64.zip", Platform::Linux));
  CHECK(isUpdateAssetForPlatform("Rancha-2.1.0-windows-x86_64.zip", Platform::Windows));
  CHECK(isUpdateAssetForPlatform("Rancha-2.1.0-windows-portable.zip", Platform::Windows));
  CHECK(!isUpdateAssetForPlatform("Rancha-2.1.0-windows-setup.exe", Platform::Windows));
  CHECK(!isUpdateAssetForPlatform("rancha-2.1.0-source.zip", Platform::Windows));
  CHECK(!isUpdateAssetForPlatform("../evil.zip", Platform::Windows));
  CHECK(!isSafeAssetFileName("dir/file.zip"));

  const std::vector<UpdateAsset> assets = {
      {.name = "Rancha-2.1.0-source.zip", .url = "https://example.invalid/source"},
      {.name = "Rancha-2.1.0-windows-portable.zip", .url = "https://example.invalid/old"},
      {.name = "Rancha-2.1.0-linux-x86_64.AppImage", .url = "https://example.invalid/linux"},
      {.name = "Rancha-2.1.0-windows-x86_64.zip", .url = "https://example.invalid/windows"},
  };
  const auto linux = selectUpdateAsset(assets, Platform::Linux, "2.1.0");
  CHECK(linux.has_value() && *linux == 2);
  const auto windows = selectUpdateAsset(assets, Platform::Windows, "2.1.0");
  CHECK(windows.has_value() && *windows == 3);
  const auto fallback = selectUpdateAsset(assets, Platform::Linux, "9.9.9");
  CHECK(fallback.has_value() && *fallback == 2);
  const std::vector<UpdateAsset> onlySource = {{.name = "Rancha-2.1.0-source.zip", .url = "u"}};
  CHECK(!selectUpdateAsset(onlySource, Platform::Windows, "2.1.0").has_value());

  // File replacement with a single rolling backup.
  const fs::path root = makeTempDir();
  const fs::path source = root / "download" / "Rancha.AppImage";
  const fs::path target = root / "app" / "rancha";
  const fs::path backup = root / "app" / "rancha.backup";
  writeText(source, "new-1");
  std::string error;
  CHECK(replaceFileWithBackup(source, target, backup, &error));
  CHECK(readText(target) == "new-1");
  CHECK(!fs::exists(backup));
  CHECK(fs::exists(source));
  CHECK(!fs::exists(fs::path(target.string() + ".rancha-new")));

  writeText(target, "old-2");
  writeText(source, "new-2");
  CHECK(replaceFileWithBackup(source, target, backup, &error));
  CHECK(readText(target) == "new-2");
  CHECK(readText(backup) == "old-2");
#ifndef _WIN32
  CHECK((fs::status(target).permissions() & fs::perms::owner_exec) != fs::perms::none);
#endif

  writeText(source, "new-3");
  CHECK(replaceFileWithBackup(source, target, backup, &error));
  CHECK(readText(target) == "new-3");
  CHECK(readText(backup) == "new-2");  // The old backup is overwritten, not kept alongside.

  // Missing source keeps the current target and backup untouched.
  writeText(source, "should-not-be-used");
  CHECK(!replaceFileWithBackup(root / "missing", target, backup, &error));
  CHECK(!error.empty());
  CHECK(readText(target) == "new-3");
  CHECK(readText(backup) == "new-2");

  // Directory replacement with a single rolling backup.
  const fs::path installDir = root / "installed";
  const fs::path backupDir = root / "installed-backup";
  const fs::path stage1 = root / "stage1";
  writeText(installDir / "rancha.exe", "old-exe");
  writeText(installDir / "data" / "lib.dll", "old-dll");
  writeText(stage1 / "rancha.exe", "new-exe");
  writeText(stage1 / "data" / "lib.dll", "new-dll");
  CHECK(replaceDirectoryWithBackup(stage1, installDir, backupDir, &error));
  CHECK(readText(installDir / "rancha.exe") == "new-exe");
  CHECK(readText(installDir / "data" / "lib.dll") == "new-dll");
  CHECK(readText(backupDir / "rancha.exe") == "old-exe");
  CHECK(!fs::exists(stage1));

  const fs::path stage2 = root / "stage2";
  writeText(stage2 / "rancha.exe", "newer-exe");
  CHECK(replaceDirectoryWithBackup(stage2, installDir, backupDir, &error));
  CHECK(readText(installDir / "rancha.exe") == "newer-exe");
  CHECK(readText(backupDir / "rancha.exe") == "new-exe");
  CHECK(!fs::exists(backupDir / "installed"));
  CHECK(!fs::exists(stage2));

  // Fresh directory (no previous version) installs without creating a backup.
  const fs::path freshTarget = root / "fresh";
  const fs::path freshBackup = root / "fresh-backup";
  const fs::path stageFresh = root / "stage-fresh";
  writeText(stageFresh / "rancha.exe", "fresh-exe");
  CHECK(replaceDirectoryWithBackup(stageFresh, freshTarget, freshBackup, &error));
  CHECK(readText(freshTarget / "rancha.exe") == "fresh-exe");
  CHECK(!fs::exists(freshBackup));

  // Missing staging or invalid paths leave the install untouched.
  CHECK(!replaceDirectoryWithBackup(root / "no-stage", freshTarget, freshBackup, &error));
  CHECK(readText(freshTarget / "rancha.exe") == "fresh-exe");
  const fs::path notDir = root / "a-file";
  writeText(notDir, "file");
  CHECK(!replaceDirectoryWithBackup(stageFresh, notDir, backupDir, &error));
  CHECK(readText(notDir) == "file");

  fs::remove_all(root);
}
