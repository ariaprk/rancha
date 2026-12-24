# Releasing Rancha (Qt)

The release workflow is `.github/workflows/release.yml`. It builds the app on Windows and Linux, runs `ctest` on both,
creates the GitHub Release and updates the download table in `README.md` (the part between
`<!-- LATEST-RELEASE:START -->` and `<!-- LATEST-RELEASE:END -->`).

## Release files (two, no separate installer)

Every release attaches exactly one build per system; `scripts/update_readme_release.py` checks that there is one
`.AppImage` and one `.zip` and fails otherwise.

- **Windows:** `Rancha-<version>-windows-x86_64.zip` — the portable build with `rancha.exe`,
  `rancha-updater.exe` and `rancha-bundle.json`. The user unzips it and runs `rancha.exe`; on first launch it copies
  itself to `%LOCALAPPDATA%\Programs\Rancha`, keeps a previous installation in
  `%LOCALAPPDATA%\Programs\Rancha-backup`, creates (or updates) the Start Menu shortcut `Rancha.lnk`, and starts the
  installed copy. No installer or admin rights are needed.
- **Linux:** `Rancha-<version>-linux-x86_64.AppImage`. The user makes it executable and runs it; on launch the
  AppImage writes `~/.local/share/applications/rancha.desktop` and the hicolor icons under
  `~/.local/share/icons/hicolor/` (respecting `XDG_DATA_HOME`) so it appears in the application list.

`rancha-bundle.json` in the Windows zip records the version and platform; the portable copy is only allowed to
self-install when this marker is present, and the installed copy keeps it for version comparisons. The Windows
workflow copies `rancha-updater.exe` from the build folder into the zip; `check_windows_deps.ps1` checks its imports
(it uses the static C runtime, no Qt, and only system DLLs).

The Arch package and Inno Setup installer were removed with this workflow. Old releases keep their files on GitHub.

## Version

- The numeric version lives in `CMakeLists.txt`: `project(RanchaQt VERSION 2.1.0)`.
- A normal release is `v2.1.0`; pre-releases are `v2.1.0-beta.1`, `v2.1.0-rc.1`, ... (anything with a `-` suffix).
- The part before `-` must equal the project version; the whole tag (without `v`) is the version the app shows and
  the update check compares against.
- `docs/RELEASE_NOTES_<tag>.md` (for example `docs/RELEASE_NOTES_v2.1.0.md`) becomes the release description if it
  exists.

## Publishing

1. Commit and push `main`; check that the **CI** workflow passes.
2. Tag and push:
   - normal release: `git tag v2.1.0 && git push origin v2.1.0`
   - pre-release: `git tag v2.1.0-beta.1 && git push origin v2.1.0-beta.1`

   The tag is marked as a GitHub pre-release automatically when it has a `-` suffix.
3. Or run **Actions → Build and release → Run workflow** by hand:
   - fill `tag` (for example `v2.1.0` or `v2.1.0-beta.1`) and set `prerelease` (on by default; a tag with a `-`
     suffix is always a pre-release),
   - leave `tag` empty to only build and upload the artifacts without publishing a release.

The README download table is only updated for normal releases, never for pre-releases. The README commit is made by
`github-actions[bot]` on `main`. The workflow needs **Settings → Actions → General → Workflow permissions → Read and
write permissions** so it can create releases and push the README commit.

## Keeping the code private while people download the app

Same as before: set the repository variable `RELEASES_REPO` (a public releases repository) and the secret
`RELEASES_TOKEN` (a fine-grained token with **Contents: Read and write** on that repository). The release files go to
that repository and the README links point there.

## In-app updates and backups

`app/UpdateBridge.cpp` asks `https://api.github.com/repos/ariaprk/rancha/releases?per_page=30` on start and every 24
hours while open (unless **Settings → About → Updates → Check for updates automatically** is off). Only normal
(stable) releases are considered; pre-releases are ignored. **Checks only run in the installed release build**: on
Linux the process must have been started from an AppImage (`APPIMAGE` set and the file exists), and on Windows the
folder must contain `rancha-bundle.json`. A local developer build is left alone and never shows an update popup.

When a newer stable release is found:

1. The asset for this OS is selected (`Rancha-<version>-linux-x86_64.AppImage` or
   `Rancha-<version>-windows-x86_64.zip`; older releases with the portable zip name still match). An automatic check
   starts the download in the background; the popup or **About → Download update** does the same.
2. The file is saved under `<data folder>/updates/<version>/` and checked against the API-reported size and, when
   GitHub supplies it, the `sha256:` asset digest. Linux expects an ELF file; Windows expects a zip. Unsafe links
   (anything other than HTTPS or a local test server) and unsafe file names are rejected.
   `RANCHA_UPDATE_URL` can point the release check at a test server.
3. Linux replaces the AppImage/executable directly (stage a copy next to it, move the old one to `<program>.backup`,
   then move the new one into place). Windows unpacks the zip into `<data folder>/updates/payload`, checks
   `rancha.exe`, `rancha-updater.exe` and the bundle version, and copies the helper to
   `<data folder>/updates/rancha-updater.exe`.
4. Only **one backup** is kept: on Linux `<AppImage path>.backup`; on Windows
   `%LOCALAPPDATA%\Programs\Rancha-backup`. Each update overwrites the previous backup. A Windows backup carries
   `rancha-backup.json`; running a backup copy never self-installs or overwrites the shortcut, and it does not check
   for updates.
5. The popup (and About) says the update is ready and asks **Restart now / Later**, and shows the backup path.
   - **Restart now:** Linux launches the replaced file and quits; Windows starts `rancha-updater.exe --wait-pid
     <pid> ... --launch` and quits. The helper waits for the old process to exit, swaps the staged folder over the
     install folder (keeping the previous folder as the single backup), writes `<data folder>/updates/update-report.json`
     and launches the new `rancha.exe`.
   - **Later:** the app keeps running. On Linux the new file is already in place, so the next launch runs it. On
     Windows the helper is started on `aboutToQuit` without `--launch`; it swaps after exit, and the next launch runs
     the new version. Update checks, the Download button and the auto-check toggle stay paused while an update is
     waiting for a restart.
6. The update state is saved in `<data folder>/updates/state.json` so a crash before restart restores the ready state
   on the next start. When the new version starts it clears the update workspace and keeps the backup. If the helper
   reported an error, the About page / snackbar shows it.

The Windows helper and self-install/shortcut code (`app/rancha_updater.cpp`, `app/AppInstall.cpp`) are Windows-only and
cannot be compiled or run on the Linux development machine; they must be checked on Windows (CI build + a manual
download test) before relying on them.
