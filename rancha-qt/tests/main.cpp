#include <cstdio>

#include "check.h"

void testNaturalCompare();
void testColorTheme();
void testLibraryView();
void testLibraryQuery();
void testBigPicture();
void testGamepadMath();
void testNavHistory();
void testSelection();
void testCropMath();
void testFileKinds();
void testLaunch();
void testEmulators();
void testWine();
void testGamingSettings();
void testWineDownloads();
void testEmulatorDownloads();
void testRetroArchDownloads();
void testRetroArchSystems();
void testSteamLibrary();
void testGameOptions();
void testToolUnpack();
void testFolderScan();
void testReorderMath();
void testCoverStore();
void testDatabase();
void testDataPaths();
void testSettings();
void testItemRepository();
void testBackup();
void testReaderMath();
void testPdfMath();
void testZipArchive();
void testRarArchive();
void testPageSource();
void testOnlineArt();

int main() {
  testNaturalCompare();
  testColorTheme();
  testLibraryView();
  testLibraryQuery();
  testBigPicture();
  testGamepadMath();
  testNavHistory();
  testSelection();
  testCropMath();
  testFileKinds();
  testLaunch();
  testEmulators();
  testWine();
  testGamingSettings();
  testWineDownloads();
  testEmulatorDownloads();
  testRetroArchDownloads();
  testRetroArchSystems();
  testSteamLibrary();
  testGameOptions();
  testToolUnpack();
  testFolderScan();
  testReorderMath();
  testCoverStore();
  testDatabase();
  testDataPaths();
  testSettings();
  testItemRepository();
  testBackup();
  testReaderMath();
  testPdfMath();
  testZipArchive();
  testRarArchive();
  testPageSource();
  testOnlineArt();
  std::printf("%d checks, %d failed\n", testing::checks(), testing::failures());
  return testing::failures() == 0 ? 0 : 1;
}
