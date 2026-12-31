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
  AppImage copies itself to `$XDG_DATA_HOME/rancha/app/rancha.AppImage` (default
  `~/.local/share/rancha/app/rancha.AppImage`), writes `rancha-bundle.json` beside it, writes
  `~/.local/share/applications/rancha.desktop` (`Categories=Utility;`) and the hicolor icons under
  `~/.local/share/icons/hicolor/` (respecting `XDG_DATA_HOME`), then starts the installed copy. The downloaded
  AppImage is only the installer input and can be deleted afterwards. A same-or-newer installed copy is opened
  instead of reinstalling, and the previous installed file is kept as `rancha.AppImage.backup` on replacement.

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
## Release notes

Write the release notes for a version before tagging it. The same text is used in two places:

- the GitHub Release description (`.github/workflows/release.yml` passes the file as `body_path`), and
- the in-app update popup: `UpdateBridge` reads the release `body` from the GitHub API into `releaseNotes`, and
  `UpdateDialog` shows it as Markdown above the **Download update** button.

Steps for a release (for example **v2.2.4**):

1. Set the version in `CMakeLists.txt` (`project(RanchaQt VERSION 2.2.4)`).
2. Copy `docs/RELEASE_NOTES_TEMPLATE.md` to `docs/RELEASE_NOTES_v2.2.4.md` (the file name must match the tag
   exactly, including `v` and any `-beta.1` suffix for pre-releases).
3. Replace the placeholders with the user-facing changes: new features, fixes and anything users need to know.
   GitHub-flavoured Markdown works (headings, bullet lists, inline code, links).
4. Commit the notes file with the version bump, then tag and push as described below. Keep the file in the repo;
   it is the history of what each release contained.
5. If `docs/RELEASE_NOTES_<tag>.md` is missing, the workflow prints a warning, falls back to GitHub's generated
   release notes, and the in-app popup will show those auto-generated notes (or nothing if the body is empty).
   For a stable release the notes file should always exist before pushing the tag.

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

When a check finds a newer release, its version, tag, name, release notes, page URL and the matching download
asset are saved in `<data folder>/updates/available.json`. If that file exists on the next launch, Rancha remembers
the update and checks GitHub again regardless of the auto-check setting, so the popup can show the newest release
(including one published since the last check) and the newest version is what gets downloaded. If the check fails
(offline, GitHub error) the remembered update stays available and the notice is shown again; the saved file is
cleared when a check says the installed version is up to date, or when a new version actually starts.

When a newer stable release is found:

1. The asset for this OS is selected (`Rancha-<version>-linux-x86_64.AppImage` or
   `Rancha-<version>-windows-x86_64.zip`; older releases with the portable zip name still match). Rancha only
   notifies the user (popup and About); the download starts only when the user clicks **Download update** in the popup
   or **About**.
2. The file is saved under `<data folder>/updates/<version>/` and checked against the API-reported size and, when
   GitHub supplies it, the `sha256:` asset digest. Linux expects an ELF file; Windows expects a zip. Unsafe links
   (anything other than HTTPS or a local test server) and unsafe file names are rejected.
   `RANCHA_UPDATE_URL` can point the release check at a test server.
3. Linux replaces the installed AppImage directly (stage a copy next to it, move the old one to
   `<installed>.backup`, then move the new one into place). Windows unpacks the zip into
   `<data folder>/updates/payload`, checks `rancha.exe`, `rancha-updater.exe` and the bundle version, and copies the
   helper to `<data folder>/updates/rancha-updater.exe`.
4. Only **one backup** is kept: on Linux `~/.local/share/rancha/app/rancha.AppImage.backup`; on Windows
   `%LOCALAPPDATA%\Programs\Rancha-backup`. Each update overwrites the previous backup. A Windows backup carries
   `rancha-backup.json`; on Linux the backup file name ends in `.backup`. Running a backup copy never self-installs
   or overwrites the shortcut, and it does not check for updates.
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
   on the next start (the remembered available release is in `available.json` beside it; both live in the updates
   workspace that `pruneUpdateWorkspace` preserves). When the new version starts it clears the update workspace and
   keeps the backup. If the helper reported an error, the About page / snackbar shows it.

The Windows helper and shortcut code (`app/rancha_updater.cpp`, the `#ifdef Q_OS_WIN` paths in
`app/AppInstall.cpp`) are Windows-only and cannot be compiled or run on the Linux development machine; they must be
checked on Windows (CI build + a manual download test) before relying on them. The Linux self-install uses the same
`app/AppInstall.cpp` file and is built and tested on Linux. A single running instance per user session is enforced by
`app/SingleInstance.cpp` (Unix socket under `XDG_RUNTIME_DIR`, named pipe on Windows); restarting or updating closes
that socket before launching the new copy.

## Uninstall (keeps user data)

**Settings → About → Uninstall → Uninstall Rancha…** removes an installed release only; development builds and backup
copies show the button disabled with an explanation. The confirmation dialog lists the program and backup paths and
states that personal files are kept. `app/UninstallBridge.cpp` runs the removal:

- **Linux (installed AppImage):** deletes `$XDG_DATA_HOME/rancha/app/rancha.AppImage` (default
  `~/.local/share/rancha/app/rancha.AppImage`), `rancha.AppImage.backup`, any `.rancha-new` staging file,
  `rancha-bundle.json`, `$XDG_DATA_HOME/applications/rancha.desktop`, the two Rancha hicolor icons, the XDG autostart
  entry and `<data folder>/updates` (temporary update workspace). It does **not** delete the downloaded AppImage the
  user may still have, the data folder (`~/Rancha/.data`: library database, `settings.json`, `video-progress.json`,
  covers, subtitles, connected stores, backups, installed packs and tools) or any files under `~/Rancha` (`Music`,
  `Video`, `Reading`, `Games`, `Applications`, `Collections`, `.trash`).
- **Windows (installed release):** copies `rancha-updater.exe` to `%TEMP%` as a temporary helper and starts it with
  `--uninstall --wait-pid <pid> --target ... --backup ... --staging ... --shortcut ... --updates ...`; removes the
  autostart Run entry, then closes Rancha. The helper waits for Rancha to exit, deletes
  `%LOCALAPPDATA%\Programs\Rancha`, `%LOCALAPPDATA%\Programs\Rancha-backup`,
  `%LOCALAPPDATA%\Programs\Rancha-installing`, the Start Menu `Rancha.lnk`, and `<data folder>\updates`, then
  schedules deletion of its own temporary copy. The helper only accepts the exact folder/file names Rancha creates
  (so a bad argument cannot point deletion at user folders) and shows a message box if removal fails. The data folder
  under `%USERPROFILE%\Rancha\.data` (library database, settings, covers, saves, store connections, installed packs
  and tools) and all managed media under `%USERPROFILE%\Rancha` are left untouched.
