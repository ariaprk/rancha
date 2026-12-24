#pragma once
// Portable, installer-free setup. A Windows release zip installs itself into the user's profile
// (%LOCALAPPDATA%\Programs\Rancha) and creates a Start Menu shortcut; a Linux AppImage adds a
// desktop entry and icons to the user's application list. Running the kept backup copy never
// overwrites the installed version or the shortcut.
#include <QString>
#include <QStringList>

class AppInstall {
 public:
  /// Runs early at startup. Returns true when the process already launched the installed copy
  /// (a portable Windows exe copied itself and started the installed exe) and main() should exit.
  static bool setupOnLaunch();

  /// True when this process is the kept backup copy; such copies must not self-install or touch
  /// shortcuts, and automatic updates stay off so the backup remains a fallback.
  static bool isBackupCopy();

  /// The executable the running app was started from (the AppImage itself on Linux when present).
  static QString programPath();
  /// Linux: the single backup file of the current AppImage/executable (`<program>.backup`).
  static QString linuxBackupPath();
  /// Windows: target and backup folders used by the helper and self-install.
  static QString windowsInstallDir();
  static QString windowsBackupDir();
  static QString windowsInstalledExe();
  /// Windows: temporary folder used while copying the portable zip into place.
  static QString windowsInstallStagingDir();
  /// Windows: Start Menu shortcut path written by ensureWindowsShortcut().
  static QString windowsShortcutPath();
  /// Linux: desktop entry and icons written by ensureLinuxDesktopEntry().
  static QString linuxDesktopEntryPath();
  static QStringList linuxIconPaths();

  /// Windows: creates/replaces the Start Menu shortcut for `exePath` (in `workDir`).
  static bool ensureWindowsShortcut(const QString& exePath, const QString& workDir, QString* error = nullptr);
  /// Linux: writes the user desktop entry and hicolor icons for the current AppImage.
  static bool ensureLinuxDesktopEntry(QString* error = nullptr);
  /// Linux: removes the running AppImage/executable, its backup and staging file, the desktop
  /// entry/icons, the autostart entry and the temporary update workspace. User data is never
  /// touched. Returns false and fills error when something could not be removed.
  static bool removeLinuxInstall(QString* error = nullptr);
  /// Reads the version from a release zip's `rancha-bundle.json`; empty when missing/invalid.
  static QString readBundleVersion(const QString& markerPath);
  /// Marks a folder as a backup so running its exe never self-installs again.
  static bool writeBackupMarker(const QString& folder, const QString& version, QString* error = nullptr);
};
