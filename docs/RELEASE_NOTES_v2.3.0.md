# Rancha v2.3.0

Rancha now keeps its files in one place, adds real file management with a 30-day Trash and automatic folder sync, and
adds sidebar management plus instant switching between the light and dark variants of a theme pack.

## What's new

### One folder for your data

- Everything Rancha saves now lives under `~/Rancha` (Windows: `%USERPROFILE%\Rancha`):
  - app data and caches are under `.data/` (settings, library database, covers, caches, theme and sound packs,
    emulator and Wine/Proton tools, prefixes and backups),
  - managed media is under `Music/`, `Video/`, `Reading/`, `Games/`, `Applications/` and `Collections/`,
  - deleted files wait in `.trash/` for 30 days before they are removed.
- Existing data from older Rancha folders is moved into `~/Rancha/.data` once on the first start after updating. The
  migration does not overwrite files that already exist in the new location.
- OS integration (the installed app, launcher entries, autostart and the runtime socket) stays in its system folders.

### File management and Trash

- **DELETE** now moves real files to the 30-day Trash. Files can be restored from the Trash tab, and **Empty Trash**
  removes them permanently.
- Rename, move and undo are available for managed files, with activity log entries and sync status shown in the
  **Watched folders** and **Trash** tabs.
- Actions now follow what owns the item:
  - items inside an imported folder only offer **DELETE** (move the real file to Trash), not a library-only Remove;
  - the imported folder root itself keeps both **DELETE** and **Remove**; Remove stops syncing it and detaches its
    source without deleting its files;
  - manually added items keep both **Remove** and **DELETE**.
- Music playlists follow the same rule: songs from imported/folder sources only offer **DELETE**, while manually added
  songs keep **Remove from playlist**.
- Folders added with **Add a folder** stay in sync automatically: new files and folders join the library, removed ones
  are cleaned up, duplicate items are avoided, and ignored paths follow the ignore rules.
- Renamed or moved watched folders are followed automatically, including moving their library targets and collections.
- Missing songs are removed from the library when their files are gone, and folder scans are cached and updated
  incrementally.

### Sidebar management

- Right-click a tab in the sidebar to **Hide from sidebar**.
- **Settings → Manage sidebar** lets you:
  - show or hide the built-in **Games**, **Reading**, **Video**, **Apps** and **Music** tabs,
  - create new collection tabs and delete custom collection tabs,
  - change the tab order with up/down buttons.
- **All items**, **Favorites**, **Recent**, **Video player**, **Big Picture** and **Settings** remain fixed and cannot
  be hidden or moved.
- Hiding a section only removes its tab from the sidebar; the section and its items stay in the library and can be
  shown again at any time. Hidden sections and tab order are remembered between launches.

### Folders, tags and covers

- Added folder tags and group tags:
  - Video and Reading folders have their own group tags, with grouped headers and untagged items last;
  - Games have reorderable group tags, including built-in **Epic Games**, **Steam** and **Added manually** tags plus
    custom tags. Each item has one tag, assignable from the context menu or bulk selection;
  - the Games tag filter is now a **Filters** button with a funnel icon and only applies to the Games section.
- Video and anime collections without a cover now fetch one automatically, using close name matching and remembering
  failed lookups.
- Cover lookups are more resilient: Kitsu is used first for anime metadata and posters, with image fallbacks,
  retries, a retry cooldown and a grace period so slow sources do not block results.
- Cover card font sizes stay fixed, and long item names wrap up to three lines so full titles remain readable.
- Marquee selection works consistently in grid, grouped and list views, survives scrolling, supports tag groups and
  scrolls automatically near the edges.
- Appearance improvements: icon colors follow **White**, **Black** and **Colorful** in dark mode, each Colorful entry
  has its own tone, and the accent swatch is deselected for White/Black/Colorful while the tint is applied to the rest
  of the accent UI.

### Theme packs

- Switching between the light and dark variants of a theme pack — or any variant within the same base pack — now
  applies immediately with no restart dialog.
- The restart dialog only appears when choosing a different base theme pack, because its fonts, icons and other
  startup pieces are loaded when Rancha starts. Switching back to the started pack cancels the pending restart.

## Fixes

- Removed the old top-bar store filter. Tags replaced it, and the filter was showing up in sections where it did not
  belong (such as videos and music).
- Fixed file deletion rejecting some valid targets because of an incorrect protected-target check.
- Fixed renamed watched folders losing track of their library items and collection wrappers.
- Fixed marquee selections breaking when the view scrolled or when tag groups were shown.
- Fixed cover searches being blocked by unreachable metadata sources and failing on the first image error.
- Fixed long card titles and fixed-size card fonts causing clipped or inconsistently sized item names.
- Removed GOG support from Heroic store imports, tests and UI text.

## Notes

- The first launch after updating may take a moment while existing data is moved into `~/Rancha/.data`; files already
  in the new location are kept.
- Items deleted with **DELETE** stay in `.trash/` for 30 days and can be restored from the **Trash** tab before then.
- Hiding a sidebar tab does not delete its library section or items; restore it from **Settings → Manage sidebar**.
- Changing to a different base theme pack still needs a restart for the whole pack to apply; changing light/dark or
  another variant of the same pack does not.
- Update checks and downloads still require an internet connection; installing an update restarts Rancha as before.
