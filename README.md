# Rancha (Qt)

A native rewrite of Rancha in **C++20 and Qt 6 (Qt Quick / QML)**. It lives next to the Electron app (which keeps working
as it is) and will, step by step, get the same features: library, launcher, readers, music, Big Picture, and a video player
with libmpv inside the window. Windows and Linux are built together from the start.

Status and decisions: `docs/STATUS.md`. Plan and order of the milestones: `docs/MILESTONES.md`.

## Download

<!-- LATEST-RELEASE:START -->
Latest release: **[v2.2.8](https://github.com/ariaprk/rancha/releases/tag/v2.2.8)**

| System | File | Notes |
| --- | --- | --- |
| Linux (x86_64) | [Rancha-2.2.8-linux-x86_64.AppImage](https://github.com/ariaprk/rancha/releases/download/v2.2.8/Rancha-2.2.8-linux-x86_64.AppImage) | `chmod +x` it, then run it. It installs itself, adds a launcher to your applications list and updates itself. |
| Windows 10/11 | [Rancha-2.2.8-windows-x86_64.zip](https://github.com/ariaprk/rancha/releases/download/v2.2.8/Rancha-2.2.8-windows-x86_64.zip) | Unzip it and run `rancha.exe`. It installs itself, adds a Start Menu shortcut and updates itself. |

All releases and older versions: [Releases page](https://github.com/ariaprk/rancha/releases).
<!-- LATEST-RELEASE:END -->

Starting with the next release there is one Windows zip and one Linux AppImage, with no separate installer: the
Windows build installs itself and creates a Start Menu shortcut, the Linux AppImage installs itself and adds an entry to
your applications list, and both let you download and install an update from inside the app while keeping one backup of
the previous version. To uninstall, use **Settings → About → Uninstall Rancha…**; your library, games, manga, music,
videos and settings are kept.

**On Linux,** running the downloaded AppImage once installs a copy to `~/.local/share/rancha/app/rancha.AppImage`
(respecting `XDG_DATA_HOME`), adds the launcher under `~/.local/share/applications` and starts the installed copy. The
downloaded file is only needed for that first install and can be deleted or moved afterwards. In-app updates replace the
installed copy and keep one backup beside it (`rancha.AppImage.backup`). Use **Settings → About → Uninstall Rancha…** to
remove the installed copy and its launcher cleanly (your library and settings are kept).

**On Windows,** the release zip is portable: run `rancha.exe` once and it installs itself into
`%LOCALAPPDATA%\Programs\Rancha` and adds a Start Menu shortcut; in-app updates replace that installed folder while
keeping one backup beside it. Use **Settings → About → Uninstall Rancha…** to remove it cleanly (your library and
settings are kept). There is no separate setup program to run.

**Your data** lives in one folder: `~/Rancha` (Windows: `%USERPROFILE%\Rancha`). Everything Rancha itself saves is
under `.data/` inside it (settings, library database, covers, caches, downloaded theme and sound packs, emulator and
Wine/Proton tools, prefixes and backups), while managed media lives in `Music/`, `Video/`, `Reading/`, `Games/`,
`Applications/` and `Collections/`, and DELETE-ed files wait in `.trash/` for 30 days before they are removed.
Older builds scattered their files under `~/.config/rancha`, `~/.local/share/rancha` and `~/.cache/rancha` (Windows:
`%APPDATA%\rancha` and `%LOCALAPPDATA%\rancha`); Rancha moves them into `~/Rancha/.data` once on first start without
overwriting anything. Only OS integration (the installed AppImage, launcher entries, autostart, runtime socket and
Qt/Windows shader caches) stays in the system folders.

## Layout

- `core/` - everything that does not need Qt (data, scanning, sorting, queues). Plain C++20, tested without a window.
- `app/` - the Qt Quick application (window, QML, bridges to the core).
- `tests/` - the core tests (no outside test library; run by `ctest`).

## Rancha Store (theme and sound packs)

Themes and sounds are packs. Rancha's own Dark and Light looks are the `rancha` theme pack (`app/themes/rancha/`,
compiled into the app); Soft Marimba is the `marimba` sound pack (`app/sounds/marimba/`). Settings → **Store** has
**Themes** and **Sounds** tabs that read `catalog.json` from the separate Rancha Store repository, show each pack with a
preview picture or a sample sound, and let the user download and use it. The Store address is
`https://raw.githubusercontent.com/MrJavadGG/rancha-store/main` (constant `kStoreBaseUrl` in `app/StoreBridge.cpp`;
change it there if the repository owner, name or branch differs). The separate repository is
<https://github.com/MrJavadGG/rancha-store>.

The **`rancha-store/`** folder in this repository is a git submodule of
<https://github.com/MrJavadGG/rancha-store> (branch `main`): it contains `catalog.json`, `themes/rancha/` (Dark and
Light with previews), `sounds/marimba/` (all 24 sounds and `preview.wav`), empty templates in `themes/_template/` and
`sounds/_template/`, and `tools/build_catalog.py`. Its [`README.md`](rancha-store/README.md) has the complete pack
format and rules.

### Store repository workflow

`rancha-store/` is a git submodule, so the main repository records a specific commit of the store repository rather
than storing its files directly. Clone the main repository with its submodules:

    git clone --recurse-submodules git@github.com:ariaprk/rancha.git
    cd rancha

If you already have the main repository cloned without the submodule, run once:

    git submodule update --init --recursive

Make pack changes inside the `rancha-store/` submodule, then commit and push them to the store repository first, and
record the new submodule commit in this repository:

    cd rancha-store
    # ... add or edit a pack folder, then:
    python3 tools/build_catalog.py
    python3 tools/build_catalog.py --check
    git add .
    git commit -m "Add <Pack Name> theme pack"
    git push
    cd ..
    git add rancha-store
    git commit -m "Update Rancha Store packs"

Keep the store branch as `main` and `catalog.json` at the submodule root. The app reads the pushed files straight from
`raw.githubusercontent.com`, so never commit a hand-edited `catalog.json` — always regenerate it with
`tools/build_catalog.py`. To bring an existing checkout up to date later, pull the main repository and run
`git submodule update --init --recursive`; `git submodule update --remote rancha-store` moves the submodule to the
latest store `main` commit (then commit the updated pointer in the main repository). If the store repository URL ever
changes, run `git submodule set-url rancha-store <url>` and update `kStoreBaseUrl` in `app/StoreBridge.cpp` to match.

### Add a theme or sound pack and push it

1. Inside `rancha-store/`, copy `themes/_template/` to `themes/<pack-id>/` for a theme. For a sound pack, copy
   `sounds/_template/` to `sounds/<pack-id>/`. The folder name (`<pack-id>`) is lowercase
   `a-z`, `0-9`, `-`, `_`, up to 64 characters.
2. Edit that folder's `pack.json` (name, author, description and the variants/sounds) and add the files. The complete
   rules are in [`rancha-store/README.md`](rancha-store/README.md) ("Add a theme pack" and "Develop and test a theme
   before publishing"); the short version:
   - themes: a `format` of `2` for a colors-only pack, or `3` when the pack also ships fonts or pictures in `assets`
     (each entry `{ "path", "size", "sha256" }`; `.ttf`/`.otf` fonts are registered at startup so
     `style.fontFamily` can name them, pictures are read by QML through `ThemeBridge.packAssetUrl("…")`), and
     `minRancha` (the oldest Rancha version that has every panel and setting the theme expects; for example `2.2.5`
     for a theme made in 2.2.5; required for every store theme except the built-in `rancha` pack). Variant entries
     need `id`, `name`, `dark` and the required colors (listed in the template README), and may set `preview`,
     `ambientStrength`, `buttonLook`/`cardLook`/`surfaceLook` (`flat` or `aero`), `style` (font, radii, sizes — see
     [`docs/THEME_STYLES.md`](docs/THEME_STYLES.md)) and a fixed accent (`accent`, `accentFrom`, `accentTo`).
     Preview pictures are `.png`, `.jpg`, `.jpeg`, `.webp` or `.svg`; 16:10 looks best. On an older Rancha the Store
     card shows an update-required message with a **Check for updates** button, and the pack is refused; old
     releases that only know format 1 also reject the new pack file;
   - sounds: `.wav` files (plain names; 48 kHz 16-bit mono is ideal, each under 4 MB) and an optional `preview.wav`
     sample made from a few of the sounds. Any sound a pack leaves out comes from Soft Marimba.
3. From the `rancha-store/` submodule root, rebuild the catalog, push to the store repository, then record the new
   submodule commit in the main repository:

       cd rancha-store
       python3 tools/build_catalog.py
       python3 tools/build_catalog.py --check
       git add themes/<pack-id> catalog.json     # or: git add sounds/<pack-id> catalog.json
       git commit -m "Add <Pack Name> theme pack"  # or "... sound pack"
       git push
       cd ..
       git add rancha-store
       git commit -m "Update Rancha Store packs"

`tools/build_catalog.py` skips folders starting with `_`/`.` and refuses to write `catalog.json` if a named preview or
sound file is missing, if a format 3 asset file is missing or does not match its listed `size`/`sha256`, or if a
store theme uses format 1. Never edit `catalog.json` by hand; regenerate it after every pack change and commit it with
the pack. To remove a pack, delete its folder, run the script, and commit both the deletion and `catalog.json` (then
update the submodule pointer in the main repository as above).

### Develop and test a theme pack without publishing

A theme pack is a folder; you can test it in Rancha before committing, before pushing `rancha-store`, and before the
Rancha version in its `minRancha` is released. Packs are read when Rancha starts, so after changing `pack.json`, a
font or a picture, close the app and start it again. Switching between dark and light (or between variants of the
same pack) applies immediately; choosing a different base theme pack offers **Restart now** for its fonts, icons and
other startup pieces. `rancha-store/README.md` has the same steps from the pack author's side.

**Choice 1 — copy the folder into the installed packs folder (any build, no rebuild).** Rancha loads every pack in:

- Linux: `~/Rancha/.data/themes/<pack-id>/`
- Windows: `%USERPROFILE%\Rancha\.data\themes\<pack-id>\`

Copy the whole pack folder there (with its `fonts/`, `icons/` subfolders as listed in `assets`), start Rancha and
pick the pack — and one of its variants — in **Settings → Appearance**. The Store's **Refresh** shows it as
Installed too. This path is the real install path, so `minRancha` is checked: a pack that needs a newer Rancha shows
the "needs Rancha … or newer" error instead. Delete the folder to uninstall.

**Choice 2 — dev build that reads the working tree.** Make a dev build once in its own gitignored folder,
`build/dev_themes` (release builds ignore this option):

    cmake -S . -B build/dev_themes -DRANCHA_DEV_THEME_LOADING=ON
    cmake --build build/dev_themes --target rancha -j2

Check the option (`grep RANCHA_DEV_THEME_LOADING build/dev_themes/CMakeCache.txt` must show `ON`), then start the app
with the folder that holds the packs:

    RANCHA_DEV_THEMES=$PWD/rancha-store/themes ./build/dev_themes/app/rancha

Windows (PowerShell, from the repository folder):

    cmake -S . -B build/dev_themes -DRANCHA_DEV_THEME_LOADING=ON
    cmake --build build/dev_themes --config Release --target rancha -j2
    $env:RANCHA_DEV_THEMES = "$PWD\rancha-store\themes"
    .\build\dev_themes\app\Release\rancha.exe

Choose the pack in **Settings → Appearance**; it is marked with **(dev)** after its name, for example
**Windows 7 (dev)**. Editing a pack only needs an app restart. Notes:

- `minRancha` is not checked for dev packs, so a pack made for an unreleased Rancha still loads.
- A dev pack with the same id as an installed pack is used for that run instead.
- Folders starting with `_` (the template) and the `rancha` folder are skipped.
- The Store page shows only published packs and installed Store packs, not dev packs.

**Choice 3 — point the Store at your local `rancha-store` checkout.** This tests the Store card, **Download**, the
preview and asset checks and **Use** without pushing anything:

    cd rancha-store
    python3 tools/build_catalog.py
    python3 tools/build_catalog.py --check
    cd ..
    RANCHA_STORE_DIR=$PWD/rancha-store ./build/linux/app/rancha

Open **Settings → Store → Refresh**: the pack is listed and installs into the installed packs folder exactly like the
real Store. `RANCHA_STORE_URL` overrides the remote base URL instead (for example a fork or branch). Offline, the
Store still lists the built-in packs and everything already installed; installed theme packs also appear under
Settings → Appearance, installed sound packs under Settings → Size and motion → Sound pack.

## Build (needs Qt 6.8 or newer, CMake 3.21 or newer, a C++20 compiler)

### Core and tests only (no Qt needed)

    cmake --preset core-only
    cmake --build build/core-only
    ctest --test-dir build/core-only --output-on-failure

### Windows (PowerShell)
1. Install **Visual Studio 2022 Build Tools** with the workload "Desktop development with C++" (it includes MSVC and CMake).
2. Install **Qt 6.8 or newer** for "MSVC 2022 64-bit": either the official Qt Online Installer (free Qt account) or
   `pip install aqtinstall` then `aqt install-qt windows desktop 6.8 win64_msvc2022_64 -m qtpdf qtshadertools -O C:\Qt`.
3. Tell CMake where Qt is (change the path to what is really in `C:\Qt`; check with `dir C:\Qt`):

       $env:QT_ROOT_DIR = "C:\Qt\6.8.3\msvc2022_64"
       $env:PATH = "$env:QT_ROOT_DIR\bin;$env:PATH"

4. Get libmpv for the built-in music and video players (needs 7-Zip, which is already on the GitHub Windows runners):

       pwsh -NoProfile -ExecutionPolicy Bypass -File scripts\setup_windows_mpv.ps1

   This downloads the LGPL libmpv build and the Vulkan loader (which `libmpv-2.dll` imports) into `.devtools\mpv`
   (`include\`, `libmpv-2.dll`, `vulkan-1.dll`, `mpv.lib`); CMake uses that folder and copies the DLLs next to
   `rancha.exe`. Without it the app still builds, but music playback and the built-in video player are unavailable.

5. From the repository folder:

       cmake --preset windows
       cmake --build build/windows --config Release
       ctest --test-dir build/windows -C Release --output-on-failure
       .\build\windows\app\Release\rancha.exe

### Linux

- Arch: `sudo pacman -S base-devel cmake ninja qt6-base qt6-declarative qt6-shadertools`
- Fedora: `sudo dnf install cmake ninja-build gcc-c++ qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtshadertools-devel`
- Debian/Ubuntu: their Qt may be older than 6.8; use `aqtinstall` as above (`aqt install-qt linux desktop 6.8 linux_gcc_64 -m qtpdf qtshadertools`)
  and set `QT_ROOT_DIR` to the folder it creates.

The game controller in Big Picture is optional: install **SDL2** (Arch: `sudo pacman -S sdl2`, Fedora: `SDL2-devel`,
Debian/Ubuntu: `libsdl2-dev`) or configure with `-DRANCHA_WITH_GAMEPAD=OFF`. Without SDL2 the app still builds and Big
Picture works with the keyboard and the mouse.

Then, from the repository folder:

    cmake --preset linux
    cmake --build build/linux
    ctest --test-dir build/linux --output-on-failure
    ./build/linux/app/rancha
