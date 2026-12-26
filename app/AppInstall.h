#pragma once
// Portable, installer-free setup. A Windows release zip and a Linux AppImage both install
// themselves into the user's profile and create a launcher: on Windows
// (%LOCALAPPDATA%\Programs\Rancha and a Start Menu shortcut), on Linux
// ($XDG_DATA_HOME/rancha/app plus a desktop entry under $XDG_DATA_HOME/applications and hicolor
// icons). The downloaded zip/AppImage is only the installer input and can be deleted afterwards.
// Running the kept backup copy never overwrites the installed version or the launcher.
#include <QString>
#include <QStringList>

class AppInstall {
 public:
  /// Runs early at startup. Returns true when the process already launched the installed copy
  /// (a portable Windows zip or Linux AppImage copied itself and started the installed copy) and
  /// main() should exit.
  static bool setupOnLaunch();

  /// True when this process is the kept backup copy; such copies must not self-install or touch
  /// shortcuts, and automatic updates stay off so the backup remains a fallback.
  static bool isBackupCopy();

  /// The executable the running app was started from (the AppImage itself on Linux when present).
  static QString programPath();
  /// Linux: the single backup file of the installed AppImage (`<installed>.backup`).
  static QString linuxBackupPath();
  /// Linux: folder, installed AppImage and version marker written by the self-install.
  static QString linuxInstallDir();
  static QString linuxInstalledPath();
  static QString linuxBundleMarkerPath();
  /// Linux: true when this process runs the self-installed AppImage (not a downloaded one or a backup).
  static bool isLinuxInstalledCopy();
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

  /// Starts `program` detached with Rancha's own arguments. On Linux, AppImage runtime variables
  /// left by the currently running image are cleaned so the new AppImage mounts fresh.
  static bool launchDetached(const QString& program, const QString& workingDir = {});

  /// Windows: creates/replaces the Start Menu shortcut for `exePath` (in `workDir`).
  static bool ensureWindowsShortcut(const QString& exePath, const QString& workDir, QString* error = nullptr);
  /// Linux: writes the user desktop entry and hicolor icons for the installed copy (or the
  /// running AppImage when installation has not succeeded).
  static bool ensureLinuxDesktopEntry(QString* error = nullptr);
  /// Linux: removes the installed AppImage/executable, its backup and staging file, the version
  /// marker, the desktop entry/icons, the autostart entry and the temporary update workspace.
  /// User data is never touched. Returns false and fills error when something could not be removed.
  static bool removeLinuxInstall(QString* error = nullptr);
  /// Reads the version from a release zip's `rancha-bundle.json`; empty when missing/invalid.
  static QString readBundleVersion(const QString& markerPath);
  /// Marks a folder as a backup so running its exe never self-installs again.
  static bool writeBackupMarker(const QString& folder, const QString& version, QString* error = nullptr);
};
