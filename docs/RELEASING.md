# Releasing Rancha (Qt)

The release workflow is `.github/workflows/release.yml`. It builds the app on Windows and Linux, runs `ctest` on both,
packs `Rancha-<version>-windows-setup.exe` (Inno Setup installer, `packaging/windows/rancha.iss`),
`Rancha-<version>-windows-portable.zip`, `Rancha-<version>-linux-x86_64.AppImage` and
`Rancha-<version>-linux-x86_64.pkg.tar.zst` (Arch package: `sudo pacman -U Rancha-*.pkg.tar.zst`), creates the GitHub
Release and updates the download table in `README.md` (the part between `<!-- LATEST-RELEASE:START -->` and
`<!-- LATEST-RELEASE:END -->`). The Windows installer is per-user (no admin prompt) and can change the install folder,
like the Electron NSIS installer used to.

## Version

- The numeric version lives in `CMakeLists.txt`: `project(RanchaQt VERSION 2.0.0)`.
- A normal release is `v2.0.0`; pre-releases are `v2.0.0-beta.1`, `v2.0.0-rc.1`, ... (anything with a `-` suffix).
- The part before `-` must equal the project version; the whole tag (without `v`) is the version the app shows and
  the update check compares against.
- `docs/RELEASE_NOTES_<tag>.md` (for example `docs/RELEASE_NOTES_v2.0.0.md`) becomes the release description if it
  exists.

## Publishing

1. Commit and push `main`; check that the **CI** workflow passes.
2. Tag and push:
   - normal release: `git tag v2.0.0 && git push origin v2.0.0`
   - pre-release: `git tag v2.0.0-beta.1 && git push origin v2.0.0-beta.1`

   The tag is marked as a GitHub pre-release automatically when it has a `-` suffix.
3. Or run **Actions → Build and release → Run workflow** by hand:
   - fill `tag` (for example `v2.0.0` or `v2.0.0-beta.1`) and set `prerelease` (on by default; a tag with a `-`
     suffix is always a pre-release),
   - leave `tag` empty to only build and upload the artifacts without publishing a release.

The README download table is only updated for normal releases, never for pre-releases. The README commit is made by `github-actions[bot]` on `main`. The workflow needs **Settings → Actions → General →
Workflow permissions → Read and write permissions** so it can create releases and push the README commit.

## Keeping the code private while people download the app

Same as before: set the repository variable `RELEASES_REPO` (a public releases repository) and the secret
`RELEASES_TOKEN` (a fine-grained token with **Contents: Read and write** on that repository). The release files go to
that repository and the README links point there.

## In-app update check

The app (`app/UpdateBridge.cpp`) asks `https://api.github.com/repos/ariaprk/rancha/releases?per_page=30` on start and
every 24 hours while open (unless **Settings → About → Updates → Check for updates automatically** is off). Only
normal (stable) releases are considered; pre-releases are ignored (even by pre-release builds). If the newest stable
release is newer than the app version, the big **Update available** popup opens; if the request fails, Settings shows
**Update check failed** in red. Change the repository in `UpdateBridge.cpp` if releases move.
