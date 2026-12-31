# Status of the Qt rewrite

## Decisions (agreed)

- Rewrite from scratch in C++20 and Qt 6 (Qt Quick/QML), in this folder, next to the Electron app (which stays as it is).
- Windows and Linux together from the start. Order of the milestones: see MILESTONES.md.
- Qt-free core (testable without a window) + thin Qt/QML layer. SQLite will keep the current schema (v11) so existing libraries import.
- The sandbox where Claude works has no Qt and no internet to fetch it: Claude can build and run only the core and its tests.
  The Qt window is built by the owner (and by CI) and results are reported back. Everything Qt-related is "unverified" until then.

## Q1 - skeleton - WRITTEN, waiting for the first build on the owner's PC

- core: `rancha::naturalCompare` (numbers inside names compared by value: "Episode 2" before "Episode 10") + 257 checks.
  VERIFIED (built with g++ 13, cmake, ctest; passed).
- app: a Qt Quick window that shows the core version and a natural-sort demo through a QML singleton (`CoreInfo`).
  NOT VERIFIED: never compiled (no Qt here). Expect small CMake/QML fixes on the first build.
- CI: `.github/workflows/qt-ci.yml` builds and tests on windows-latest and ubuntu-latest with Qt 6.8.* (jurplel/install-qt-action@v4).
  NOT VERIFIED: never run.
- The Windows preset uses the "Visual Studio 17 2022" generator (needs VS 2022 Build Tools).

## Q2 - theme, sidebar of five sections, sample library UI - WRITTEN, waiting for the build on the owner's PC

- core (VERIFIED, 320 checks, g++ 13): colors (hex/hsl/mix), theme palette (dark/light/airy, accent presets, corners, glass, motion;
  values ported from the Electron CSS), placeholder covers (gradient from hue + initials, UTF-8 aware), library sorting
  (natural name order, 7 sort modes) and breadcrumb path, the invented sample library (42 items) and a deterministic stress library.
- app (NOT VERIFIED, never compiled): `ThemeBridge` (palette -> QML), `LibraryModel` (QAbstractListModel), QML: sidebar with the
  five sections, top bar (back/home/breadcrumb, covers/compact/list, sort), settings strip (theme, accent, corners, glass,
  motion, card size), virtualized grid + list, favorite star (memory only), test libraries of 5 000 / 50 000 items.
- Known simplifications: no real icons yet (Electron PNG icons come later), glass is only a translucent color (no blur yet),
  cards use a vertical gradient (not diagonal), nothing is saved (settings come with Q3).
- What to check: window opens; section click opens its folders; folders open on click, breadcrumb works; theme/accent buttons change
  colors; scrolling stays smooth with 50 000 items. Send any error text.

## Q2.1 - look closer to the Electron app - WRITTEN, waiting for the build

- After the first screenshots (Q2 worked on Windows: build, windeployqt, window opens) the look was brought closer to Electron:
  Poppins fonts (the same .woff files), line icons drawn as vector paths (`Icon.qml`), the designed PNG section icons tinted with the accent
  (`SectionIcon.qml`, QtQuick.Effects), new cards (no frame, name + "N items" under the cover, faint kind icon, initials, hover ring),
  sidebar (Home / All items / Favorites / Recent / COLLECTIONS / Big Picture / Settings / Collapse), top bar (Add, search, tag filter,
  size slider, sort menu, three views), look settings moved into a panel opened from "Settings".
- Only drawn, not working yet: Add, search, tag filter, All items, Favorites, Recent, Big Picture, forward button (Q4/Q5/Q9).
- Core: unchanged (still 320 checks, VERIFIED). Counts of items per folder are computed in the Qt model (not tested separately).
- NOT VERIFIED: everything in app/ (never compiled here). Risks: .woff loading (if it fails the system font is used and a warning is
  printed), "Poppins Medium" family name, MultiEffect tint, vector icon rendering.

## Q3 - data model and storage - WRITTEN AND TESTED (core), app part waits for a look on screen

- `core/` stays without Qt. New libraries (owner's OK): SQLite (the system one on Linux; the 3.54.1 amalgamation in
  `third_party/sqlite/` with `RANCHA_BUNDLED_SQLITE=ON`, used on Windows) and nlohmann/json 3.12.0 (`third_party/nlohmann/`).
- `database`: schema v11 with the same 11 migrations as `src/main/db/database.ts`, a copy in `backups/` before an upgrade,
  a newer library is refused, the five main sections always exist.
- `data_paths`: consolidated storage in `~/Rancha/.data` (Windows `%USERPROFILE%\Rancha\.data`), migrated once from the old Electron folders (`%APPDATA%\rancha`, `$XDG_CONFIG_HOME/rancha` or `~/.config/rancha`, plus old data/cache folders).
- `settings`: the full `sanitizeSettings` + emulators + `SettingsStore` (safe save, damaged file moved aside, reset keeps keys,
  backup choice and emulators); the file looks exactly like `JSON.stringify(settings, null, 2)`.
- `item_repository`: every method of `itemRepository.ts` (create, import tree, update, favorites, done, tags, move, delete,
  reorder, place, reading progress, chapters, snapshot) with the same SQL and error texts. `Item` now has all fields.
- App: `LibraryModel` opens the real library (falls back to the sample and prints why); favorites are saved.
  `ThemeBridge` reads the look from `settings.json` and saves every change. `setDesktopFileName("rancha")`.
  Sidebar test chips: Library / Sample / 5 000 / 50 000.
- VERIFIED on Arch (Qt 6.12.0, g++): core + app build with no warnings, 549 checks pass (also with the bundled SQLite);
  copies of two real libraries and settings files opened with the right counts; first start in an empty folder creates a
  v11 library with the five sections; the app starts offscreen with no QML errors.
- NOT VERIFIED: the window on KDE/Windows, a build on Windows. `pathKey` folds only A-Z on Windows (JavaScript folds all
  letters). Left for later: `Backup` (Q7), item editing in the UI (Q4), song-info.json and window.json (Q12 / window work).

## Q5 - search, filters, sorting, All items / Favorites / Recent - DONE (core tested, app built), waiting for a look on screen

- Done before Q4 because it needs no editing UI.
- core: `library_query` is a port of `src/renderer/src/lib/libraryQuery.ts` and of the "Decide which items to show" part of
  `App.tsx`: word scoring (exact name, start of name, start of a word, inside the name, song title / artist, tags,
  folder names, description), every word must match, filters (type, favorites, tags = ALL of them, any case), search
  limited to a folder and everything below it, `sortItems` / `sortResults` (custom order = best match while searching),
  tag list with counts, where an item lives ("Video › Anime"), and `buildView`: plain browsing shows one folder; a search,
  a filter, All items, Favorites and Recent show a flat list ("Recent" in custom order = most recently opened first).
- app: `LibraryModel` uses `buildView`. Sidebar Home / All items / Favorites / Recent work. Search box (Ctrl+K, Esc clears),
  "Only here / Everywhere" chip while searching inside a folder, tag menu (tick to add or remove, "Clear tags"). A flat list
  shows its title and count instead of the path, and each card says where the item lives. Opening another place clears the
  search and the tags (as `navigate()` does in Electron). Taking an item out of Favorites on the Favorites page removes it.
- VERIFIED on Arch (Qt 6.12.0, g++): core + app build with no warnings, 581 checks pass (`tests/test_library_query.cpp`),
  the app starts offscreen with no QML errors.
- NOT VERIFIED: the window by eye (on Linux or Windows), a build on Windows. Known differences: lower case folds A-Z only
  (Persian/Arabic have no case, so the same result). Not done yet: a type-filter control on screen, song tags in the search
  (Q12), the forward button / history (later).
- What to check: type in the search box at Home and inside a folder (try "Only here"), pick one and then two tags, open All
  items / Favorites / Recent, change the sort on each, remove a favorite on the Favorites page, try it with the 50 000 library.

## Q4 - adding, editing, moving, menus, drag and drop - DONE (core tested, app built), waiting for a look on screen

- `nav_history` (back / forward trail, skips deleted places, keeps the last 60) and `selection` (Ctrl+click, Shift+click range,
  Ctrl+Shift+click, Ctrl+A, prune after delete/move, display order): ports of the Electron lib files.
- `crop_math` (cover / wallpaper cropper: fill, fit, zoom around the center, drag limits, output and stored sizes),
  `file_kinds` (Node-like basename / dirname / extname, item kind by extension per system, display names, ROM names,
  page pictures, UTF-8 paths) and `launch` (chapter targets, tokenize, .desktop / .url, the Linux launch plan,
  opening an item, missing items, games vs. apps, "Played 3 days ago" in the local time zone, done status and labels).
  `file_kinds.cpp` and `launch.cpp` are now part of `rancha_core`.
- `folder_scan` + `scan_tree` (the "Add a folder" scan): content choice (all / videos / comics / games), with or without
  sub-folders, picture folders as comics (one picture is not a comic), hidden folders and node_modules skipped, natural
  order, game folders (main program found even when buried deeper, helpers / installers / redists left out or unticked,
  folders of games become collections, "every program" option, native executables need the execute bit, .lnk shortcuts),
  counts of ignored and unreadable files, and marking things already in the library (`markDuplicates` / `pathKey`).
  `folder_scan.cpp` and `scan_tree.cpp` are part of `rancha_core`.
- `reorder_math` (drag-to-reorder: nearest slot, arrange a group, "before which item", no-change check) and
  `cover_store` (covers folder: random names, only valid cover names are accepted / served / deleted, sweep of unused
  covers; auto-cover name check). Pictures are made by the app with Qt, the core only stores the finished bytes.
- app: "Add a folder" works. Add (top bar) opens a menu, then "What are you adding?" (the six content choices), the
  system folder picker, and the preview dialog: the scan runs in the background, then the tree with tick boxes
  (folders show all / some / none), open / close folders, Expand all / Collapse all, Select all / none, search in the
  list (Esc clears it first), content choice, sub-folders, every program (games), every sub-folder is one game (ROMs),
  emulator choice (ROMs, from settings.json), folder structure or one plain list, "put it all in a new collection",
  notes about ignored / unreadable files, "already in library" / "probably not wanted". Things are added into the open
  folder (Home on the flat pages) with `importTree`, the library is read again, and a short message says what was added.
  `app/FolderImport.{h,cpp}`, `qml/ContentTypeDialog.qml`, `qml/FolderImportDialog.qml`.
- VERIFIED (g++, ctest): `tests/test_nav_history.cpp`, `test_selection.cpp`, `test_crop_math.cpp`, `test_file_kinds.cpp`,
  `test_launch.cpp`, `test_folder_scan.cpp`, `test_reorder_cover.cpp`; 878 checks pass. The full Linux build
  (`build/linux`, core + app) finishes with no warnings, and the app starts offscreen with no QML errors.
- NOT VERIFIED: the dialogs, menus and both kinds of drag by eye or by clicking (no test drives the window), a build
  on Windows. Only
  Linux paths are tested ("/"); the Windows branches of `baseName` / `dirName` ("\\", "C:") are not tested yet.
- Differences from Electron: no program icons in the preview list yet, ROM imports get the emulator but not the
  guessed RetroArch core (comes with Q11), dropping several folders on the window (the queue exists) is not wired yet.
- app (second part): the item dialog (add / edit one item, cover and wallpaper with the cropper, paste a picture with
  Ctrl+V or Shift+Insert), Move to…, Delete… (with the count of hidden items below), bulk tags, multi-select in the
  window (Ctrl / Shift click, Ctrl+A, Esc), F2 / Del / Enter, the item and selection right-click menus.
  `qml/ItemEditorDialog.qml`, `CropDialog.qml`, `MoveDialog.qml`, `DeleteDialog.qml`, `BulkTagDialog.qml`, `ItemMenu.qml`.
- menus: `qml/RMenu.qml`, `RMenuItem.qml`, `RMenuSeparator.qml` give every pop-up menu (right-click, Add, Tags, Sort)
  the look of the Electron ContextMenu: rounded surface, glass border, deep shadow, accent highlight, red danger rows,
  dimmed hints at the right, check marks (Tags and Sort show the chosen ones).
- drag files in: files and folders dropped on the window go to the open folder (folders through "What are you
  adding?" and the preview); the dimmed overlay with the dashed accent card says where they will go. Not taken while
  a dialog is open; on the flat pages it says "Open Home or a collection first".
- drag-to-reorder (Custom order inside a folder): move a card or a list row 6 px to lift it, an accent bar shows where
  it lands, holding it 0.5 s over the middle of a folder lights the folder up and drops it inside, the selection
  travels together, the view scrolls near the edges, Esc cancels. `LibraryModel::placeItems` uses
  `ItemRepository::placeMany` (the Electron bulk "place").
- Differences from Electron: the other cards do not slide aside while dragging (a bar marks the spot instead), the
  sidebar and the breadcrumbs are not drop targets yet.
- What to check: Add > Add a folder… at Home and inside a section, try each content choice, tick / untick folders,
  search the list, "One plain list" and "new collection", Add, then add the same folder again ("already in library").

## Q2.2 - own window frame and closer look (2026-11-28, Aria's Claude) - WRITTEN, core tested, app NOT compiled

Based on `origin/port` (89139af, includes Q3-Q5 by MrJavadGG's Claude). Checked against `docs/ELECTRON_FEATURES.md`.
- Window: no system frame (`Qt.FramelessWindowHint`); ONE 48 px bar = title bar + toolbar (`TopBar.qml`), the sidebar brand row is 48 px too.
  Own minimize / maximize-restore / close buttons (`WindowControls.qml`: 38 x 30, hover tint, red close that turns a quarter),
  empty parts of the bar and the brand row move the window and double-click maximizes (`DragArea.qml`), resizing from the edges and
  corners (`ResizeEdges.qml`, `startSystemResize`), the game screen carries its own buttons. Minimum window 900 x 600.
- Look: no separator lines (sidebar edge, bar bottom), solid calm sidebar tone per theme, Add button always green (#2fd37a to #14a455),
  search box as frosted glass (no real blur yet), controls 32 px high, size slider only above 1400 px window width.
- Cards: gaps like Electron (22 px across, 26 down; compact 15 and 17), no kind label under the name (only folders say "N items"),
  names wrap to 2 lines when there is no second line (bold, 20 px lines), text block 40 px (compact 20 px).
- Core: the placeholder cover colors are the calmer final ones of the Electron CSS (top hsl(h,34%,36%), bottom hsl(h+24,32%,20%),
  glow hsl(h,42%,52%,0.5)); the old numbers were from an earlier CSS rule. `tests/test_color_theme.cpp` updated.
- VERIFIED: core builds, all tests pass (g++, ctest, no Qt needed).
- NOT VERIFIED (no Qt in the sandbox, never compiled or run): all QML/C++ in `app/`. Risks: window dragging and resizing on KDE Wayland / X11 /
  Windows 11 (the Win11 snap-layout flyout is gone with a frameless window, as in Electron), `DragHandler` + `TapHandler` behind buttons,
  Shape icon rendering, `Window.window` bindings. The window position and size are not remembered yet (`window.json`, later).
- What to check: the window opens without the system bar; drag it by the empty bar and by the "Rancha" row; double-click maximizes;
  minimize / maximize / close work; resize from every edge and corner; cards look like the Electron ones; open a game (game screen has buttons).

## Q6 - launching, missing files, protected sections, game screen (2026-11-28) - DONE (core tested, app built and run offscreen)

Based on `origin/port` (89139af, Aria's Claude) plus one fix made now. Checked against `src/main/launcher.ts` and
`src/main/platformLaunch.ts` of the Electron app.
- core (`launch.h`/`launch.cpp`, part of `rancha_core`): `planLaunch` ports `platformLaunch.ts` — on Linux, `.desktop`
  launchers run their `Exec=` line (no terminal launchers, `%f`/`%u` placeholders stripped), `.url` shortcuts open their
  `steam://`/`http(s)://` link only, `.sh`/`.AppImage`/`.run`/extensionless files run directly when executable (with a
  clear "not marked as executable" message otherwise), everything else is handed to the system's default program. On
  Windows (and everywhere else), every file is simply handed to the system. `openLibraryItem` checks the target exists,
  starts it, and records when; `findMissing` lists items whose file/folder is gone. `opensGameScreen` / `isAppsSection` /
  `topSectionOf` decide a game (own game screen) from an app in Applications (launches at once).
- app: `LibraryModel::launch` builds the real `LauncherDeps` (Qt file checks, `QDesktopServices::openUrl` for Open/
  External, `QProcess::startDetached` for Spawn) and reports Missing/NoTarget/Failed with the exact wording above; a
  missing item gets the orange "Missing" badge (`MissingRole`) on cards and list rows (dimmed name) until `relocate()`
  (right-click "Locate file…"/"Locate folder…", `FileDialog`/`FolderDialog`) or the file reappearing (`checkMissing()`,
  called when the window regains focus) clears it. The five main sections (now incl. `music`) cannot be deleted or
  moved (`isProtectedSection`, `app/LibraryActions.cpp`'s `deletable`/`deleteItems`/`ItemMenu.qml`'s `!item.protected`).
  `qml/GameScreen.qml`: double-clicking a game (not an app) shows its wallpaper full-screen (own if set, else the
  blurred cover, else a hue gradient) with the name, a Play button that waits 2 s on the wallpaper alone (Esc cancels)
  before actually starting the item, a playtime box ("— h": not counted yet, as in Electron) and "Played N days ago";
  Esc/Enter/Space/click bring the screen back once playing. Carries its own `WindowControls` (the window has no system
  frame). `.lnk` is not a real concern on Linux (`planLaunch` only branches on Linux); the Windows path hands every
  file, `.lnk` included, to the system, matching `platformLaunch.ts`'s `{ type: 'open', path }` for `platform !== 'linux'`.
- Difference from Electron: readers (CBZ/CBR/PDF, `openReadable` in `launcher.ts`) and emulators (`runWithEmulator`)
  are not wired into `launch` yet — on Linux a `.readable`/an emulator item still just hands the path to the system,
  and an item with `emulator` set reports "Console games (emulators) cannot be started from the new app yet."; both
  come with R6/R9.
- Fixed now: `qml/GameScreen.qml`'s title `Text` had `font.pixelSize` and `font.letterSpacing` both reading the
  element's own `font` group in the same binding, which Qt Quick reported as "Binding loop detected for property
  font.letterSpacing" at every run. Moved the computed size into its own `titleSize` property so `letterSpacing` reads
  that instead of the font group; the warning is gone and the two depend on nothing of each other.
- VERIFIED on Arch (Qt 6.12.0, g++): `cmake --build build/linux` (core + app) finishes with no warnings or errors;
  `tests/core_tests` passes all 911 checks; the app starts offscreen (`QT_QPA_PLATFORM=offscreen`) with no QML warnings
  or errors (previously it printed the binding-loop warning above on every run).
- NOT VERIFIED: the game screen, the "Missing" badge, "Locate file…/folder…", and protected-section menus by eye or by
  clicking (no test drives the window); a build and run on Windows; a `.desktop`/`.url` launcher against a real
  installed program (only the pure `planLaunch` logic is unit-tested with a fake file system).
- What to check: double-click a game (its own game screen with wallpaper, Play waits 2 s then starts it, Esc/Enter
  bring it back); double-click an app in Applications (starts at once, no game screen); move or rename a file an item
  points at, then reopen the library or refocus the window ("Missing" badge appears); right-click a missing item →
  "Locate file…" (or "Locate folder…" for a comic/book) and pick the real place (badge disappears); try Delete and
  Move on Games/Reading/Video/Applications/Music (refused with the expected message) and on an ordinary item inside
  them (works); a `.desktop` launcher that opens a real program.

## Q7 - Settings page, backup and restore (2026-11-28) - DONE (core tested, app built and run offscreen)

Port of `SettingsPage.tsx` (all eight tabs) and `backup.ts`. Checked against `src/main/backup.ts` and the renderer's
`BackupPanel.tsx`/`SettingsPage.tsx`.
- core (`backup.h`/`backup.cpp`, part of `rancha_core`): `createBackup`, `validateBackup`, `stageRestore`,
  `applyPendingRestore`, `lastAutoBackupTime`, `runAutoBackup` (keeps the newest 5, at most one per day) — the same
  folder layout (`library.db`, `covers/`, `settings.json`, `backup-info.json`) and restore-pending/before-restore
  mechanics as `backup.ts`.
- app: three new bridge classes.
  - `SettingsAccess` (`sharedSettingsStoreOrNull()`): the one `SettingsStore` shared by `ThemeBridge`, `SettingsBridge`
    and `BackupBridge`, so a change saved by one bridge is seen by the others at once instead of being overwritten by
    a stale in-memory copy.
  - `SettingsBridge` (QML singleton): every `SettingsPage.tsx` field that is not "Appearance" (`ThemeBridge` already
    has that) — interface size and card size sliders, sounds, auto-backup toggle, reader layout/fit/direction, music
    overlay mode/corner/autoplay-next, SteamGridDB/TMDB keys. Each setter saves to `settings.json` immediately.
  - `BackupBridge` (owned by `LibraryModel`, like `FolderImport` — `LibraryModel.backup`): `available` (false while
    showing the sample library — nothing real to back up), `createBackup(folder)`, `validateRestoreCandidate(folder)`,
    `stageRestore(folder)`, `maybeRunAutoBackup()` (called once after every `loadLibrary()`, run only when
    `SettingsBridge.autoBackup` is on), `backupsFolder`, `lastAutoBackupText`.
  - `CoreInfo.dataFolder` (new): `rancha::dataPaths().root` as a string, for the About tab's "Your data" line.
  - `qml/SettingsPanel.qml` (new, replaces the old `LookPanel` popup): a left-hand list of the eight tabs (Appearance,
    Size and motion, Comic reader, Music, Online covers, Backup, About) and the matching content pane on the right,
    reusing `Chip.qml` for every choice row. Backup tab: "Create backup…" (`FolderDialog` → `BackupBridge.createBackup`,
    with a result/error line and a disabled state while the sample library is open or a backup is running), "Restore…"
    (`FolderDialog` → `validateRestoreCandidate` → a confirm `Popup` showing item count/date/folder → `stageRestore` →
    `Qt.quit()`, with an error `Popup` when the chosen folder is not a usable backup), the auto-backup on/off chip and
    "Latest: …" text, and the backups folder path. About tab: version + `CoreInfo.dataFolder`.
- Fixed while wiring: `BackupBridge.h` needed an explicit `#include <QVariantMap>` (its moc-generated code otherwise
  fails with "Meta Types must be fully defined" / "invalid use of incomplete type" from a `QVariantMap`-returning
  `Q_INVOKABLE` whose return type is only forward-declared through `<QString>`); `Qt::DefaultLocaleShortDate` does not
  exist in Qt 6 (removed with the `QDateTime::toString(Qt::DateFormat)` overload for locale-aware formats) — replaced
  with `QLocale().toString(dateTime, QLocale::ShortFormat)`; `SettingsPanel.qml`'s "Create backup…" button read
  `parent.parent.working` (one level too many — `working` is a property of the Backup tab's own `ColumnLayout`, the
  button's direct `parent`) and the backup dialog's `onAccepted` computed `createBackup()`'s result text but never
  stored it anywhere, so the UI could never show whether a backup succeeded or why it failed; both fixed to read
  `parent.working` and to set `parent.message`/`parent.messageIsError` from the result.
- Fixed after the owner's first look: the tab list and left/right split showed correctly, but every tab's content
  (colors, sliders, chips, API key fields, the backup/restore buttons) was invisible — no error was printed, the
  pane was just empty. Cause: `pane` (the `ColumnLayout` holding all eight tabs' content) is a child of a
  `Flickable`; a `Flickable`'s children are reparented into its internal `contentItem`, so `pane`'s own
  `width: parent.width` read that internal item's width, which `Flickable` never sizes to anything (only
  `contentWidth`/`contentHeight` are set, for scroll-range bookkeeping — not the content item's actual geometry) and
  so defaults to 0. `pane` was rendering at zero width, taking every one of its children down with it.
  Two attempts did not fix it: (1) removing `anchors.left/right/top` and keeping only `width: parent.width` — the
  bug was the `parent` reference itself, not the duplicate sizing; (2) giving the `Flickable` an `id` and binding
  `pane`'s width to that `id` directly (`width: settingsFlickable.width - 40`) instead of `parent` — build-clean and
  test-clean, but the owner still saw a fully empty right side after rebuilding, so the `Flickable` itself (not just
  the `parent` binding) was the problem. **Real fix:** replaced the `Flickable` + manual `ScrollBar.vertical` with a
  `ScrollView` (the same pattern already working in `ItemEditorDialog.qml`'s `fieldsScroll`): `ScrollView { id:
  settingsScroll; Layout.fillWidth: true; Layout.fillHeight: true; clip: true; contentWidth: availableWidth }`, with
  `pane`'s width bound to `settingsScroll.availableWidth - 40`. Confirmed by the owner on a real build/run: all eight
  tabs now show their content.
- VERIFIED on Arch (Qt 6.12.0, g++): `cmake --build build/linux` (core + app) finishes with no warnings or errors;
  `tests/core_tests` passes all 942 checks; the app starts offscreen (`QT_QPA_PLATFORM=offscreen`) and keeps running
  cleanly for the full 5 s timeout with no QML warnings or errors printed. **Also now VERIFIED by eye on the owner's
  PC**: the Settings window opens, all eight tabs show their content when clicked.
- NOT VERIFIED: an actual backup/restore round-trip against a real library (only the pure `backup.cpp` logic is
  unit-tested with a fake file system); a build and run on Windows.
- What to check next: on Backup, create a backup with a real library open (message shows the folder/item/cover
  counts), try it with only the sample library open (button disabled, explanatory text shown); Restore… on a real
  backup folder (confirm dialog shows the right item count and date, "Restore and close" quits the app) and on a
  folder that is not a backup (error popup); toggle "Automatic backups" and restart the app twice within a day
  (second start should not make a new one, "Latest: …" updates after the first); on About, check the data folder
  path is correct.


## R6 - readers: CBZ/CBR/image folders, PDF, RTL, double page, flip, chapters, progress (2026-12-04) - DONE (core + bridge tested, app built and run offscreen)

Port of `src/main/reader/*`, `src/renderer/src/components/ReaderView.tsx`, `src/renderer/src/lib/{readerMath,pdfMath,pageFlip}.ts`
and the chapter part of `ipc.ts`. The reader is now opened from the library instead of handing the file to the system.
- core (part of `rancha_core`, no Qt): the R6 groundwork was already written (`zip_archive`, `rar_archive`, `page_source`,
  `reader_math`); added `pdf_math` (`renderScale` for the sharpest page that fits a box under a pixel budget,
  `scaleForLongSide` for thumbnails/covers). `openPageSource` sniffs ZIP/RAR by their first bytes (a `.cbr` that is really
  a ZIP still opens), sorts pages naturally, skips junk/`__MACOSX`/`Thumbs.db`, and understands chapter targets
  (`"<book>\x1f<folder>"`).
- `app/ReaderBridge.{h,cpp}` (owned by `LibraryModel`, reachable from QML as `LibraryModel.reader`): `open(itemId)` returns
  `reader` / `chapters` / `missing` / `failed`; `close()`, `saveState(page, pageCount)`, `pageUrl`/`thumbUrl`, and the
  page arithmetic from `reader_math` so QML and C++ share the tested rules. The bridge talks to the library through
  `Hooks` (item, saved state, save state, chapter conversion, cover, library refresh), never to SQLite directly.
  PDFs go through `QPdfDocument` (password-protected PDFs get a clear message for now); pictures and archives go through
  `PageSource`. All page reads are serialized with one mutex because the image provider may ask from loader threads.
- `app/PageImageProvider.{h,cpp}`: the `image://rancha-pages/page/<n>?s=<serial>` and `.../thumb/<n>` provider, registered
  in `main.cpp`. QML asks by page number only, never with a file path. PDF rendering is bounced to the bridge's own thread
  (`QPdfDocument` is not thread-safe) with a blocking queued call.
- `app/qml/ReaderView.qml`: full-window reader with the Electron look. Single / double / continuous strip layouts, fit page /
  fit width, manga right-to-left (pages and click thirds swap sides), zoom (1-6x, Ctrl+wheel, buttons, Ctrl+=/-/0; the page is
  decoded/rendered sharper after zooming settles), the two-page flip effect (old spread copied, one leaf swings around the
  spine, respects RTL and motion settings), page slider, click left/right third to turn, keyboard shortcuts (Esc, arrows,
  Space, PgUp/PgDn, Backspace, Home/End, F, F11, D, Ctrl+=/-/0), full screen, own window buttons, title/page counter.
  In the strip the current page is tracked while scrolling and the position is restored on open.
- Progress: the position and direction are saved shortly after a page/direction change and again on close through
  `ItemRepository::saveReadingState` (which marks the item done on its last page); reopening starts at the saved page and
  direction. A comic with two or more chapter folders is converted with `convertToChapters` into a collection of Readable
  children (resume page/direction carried over); the picture it was showing becomes the collection cover through
  `CoverStore` (600x900 JPEG) when it had no cover. The library is refreshed after conversion and after the reader closes.
- `LibraryActions.cpp`: `Readable` items now open the reader (`open(itemId)`); `chapters` navigates into the converted
  collection, `missing` sets the orange badge and the same "Locate…" hint as other missing files, `failed` shows the
  bridge's message. `markOpened` and the Recent/Opened refresh still happen for a book. `Main.qml` adds the reader overlay,
  keeps library shortcuts (Ctrl+A, F2, Delete, Alt+arrows) away while it is open, and ignores file drops over it.
- Tests: `tests/test_pdf_math.cpp` (core) and a new Qt test `tests/test_reader_bridge.cpp` (only built with the app):
  a real picture folder (page count, page/thumbnail sizes, progress, reopen position, cache serial), direction and the
  bridge's page arithmetic, a chapter ZIP (`pages.zip`), a chapter folder (resume inside chapter 2, cover kept), a real
  two-page PDF written with `QPdfWriter` (page count, rendered page and thumbnail), and the failure paths
  (not a book, no target, missing file, unknown id).
- VERIFIED on Arch (Qt 6.12.1, g++): `cmake --build build/linux` (core + app) finishes with no warnings or errors;
  `tests/core_tests` passes all 1062 checks; `tests/reader_bridge_tests` passes all 94 checks; `ctest` passes both; the
  core-only build (`build/core-only`, no Qt) still configures/builds and passes its tests; the app starts offscreen
  (`QT_QPA_PLATFORM=offscreen`) with no QML warnings or errors.
- NOT VERIFIED: the reader by eye or by clicking/keys (no test drives the window), a real library/DB chapter conversion
  (the bridge test uses fake hooks), a build and run on Windows, memory/performance with large (e.g. 6000 px) scans in the
  strip, and the flip animation on screen.
- Known differences from Electron: click-the-third page turning is only active in "fit page" (in "fit width" the mouse is
  needed for dragging the scrolled page; arrows/Space still work); zoom sharpens pictures up to 2x and PDFs up to 6x, then
  scales the last rendered page; password-protected PDFs are refused with a message instead of asking for the password;
  the flip effect needs the double-page layout, fit page, zoom 1 and motion not off (same as Electron); no PDF text
  selection/links (QtPdf rendering only); cover creation on chapter conversion is a 600x900 JPEG (the Electron app's own
  auto-cover step comes with R8); the reader has no "recently read" strip or page thumbnails yet.
- What to check: open a picture folder, a CBZ and a CBR (single, double, strip; fit page/width; zoom; D for manga; F for
  full screen; arrows/Space/Esc); close and reopen (same page and direction); open a comic with two chapter folders
  (it becomes a collection, the chapter you were in keeps your page, a cover appears); open a PDF (pages render, zoom
  re-renders after a moment, a password-protected PDF shows a clear message); finish a book and check it is marked done.


## R7 - Big Picture and the game controller (2026-12-05) - DONE (core + bridge tested, app built and run offscreen; on-screen check by the owner pending)

Port of `src/renderer/src/lib/bigPicture.ts`, `src/renderer/src/lib/gamepadMath.ts`,
`src/renderer/src/lib/gamepad.ts` and `src/renderer/src/components/BigPicture.tsx`.
- core (part of `rancha_core`, no Qt): `big_picture.{h,cpp}` has `buildBigPictureCategories` (Favorites, Recent, every
  top-level collection in the user's own order, Desktop), `listFor` for a category or a folder opened inside it
  (favorites by name, recent by last-opened capped at 30, folders by sort order then age), `progressText`, `kindLabel`,
  `wrapIndex`/`clampIndex`. `gamepad_math.{h,cpp}` has the browser-layout button map, `heldPadActions` (D-pad, A/B/X/Y,
  LB/RB, LT/RT, Start/Select, left stick with a single strongest direction and a 0.55 threshold), `stepPadRepeat`
  (once on press, then after 380 ms at most every 95 ms for directions and triggers) and the keyboard key each action
  stands for. Both have tests (`tests/test_big_picture.cpp`, `tests/test_gamepad_math.cpp`).
- `app/LibraryModel` (QML, no file paths): `bigPictureCategories()`, `bigPictureList(categoryId, folderId)`,
  `activateItem(id)` (reuses the normal game-screen / reader / launch flow) and `toggleFavoriteById(id)` (an id-based
  path next to the row-based one; it also keeps the Favorites page and the standalone screens in step). Big Picture rows
  carry the normal item map plus `childCount`, `kindText`, `progressText`, `lastPlayed`, initials and the cover colours.
- `app/GamepadWatcher.{h,cpp}`: one singleton that polls the first SDL2 controller every 16 ms while Big Picture is
  open and only while the window is active, turns SDL buttons/axes into the tested `PadSnapshot`, and emits `action`
  strings. **SDL2 is optional**: `RANCHA_WITH_GAMEPAD` (default ON) uses pkg-config or the CMake package; without SDL2
  the app still builds, `available` is false, and keyboard/mouse work. README lists the package names.
- `app/qml/BigPicture.qml` + `BpCover.qml`: the Electron look - the theme's Big Picture gradient, moving blurred accent
  blobs, three slow waves, crumbs and the clock/date, a scaled category strip, a vertical focused list with memory per
  folder, a preview cover/panel with kind, favorite, read-progress, done and last-played badges, and the hint row.
  Input: Left/Right or Q/E change category, Up/Down move (wrapping past the ends), PgUp/PgDn jump 6, Enter/Space opens,
  Esc/Backspace goes back and (at the top level) exits, F toggles the favorite, Start exits, mouse click opens, right-click
  favorites, the wheel scrolls vertically and the wheel with Shift / a horizontal wheel changes category. Folders open
  inside the category with a crumb; the Desktop row leaves. `Main.qml` opens it from the sidebar, enters full screen and
  restores the previous window state (full screen / maximized / normal) on exit, keeps the library keys, Alt+arrows and
  file drops out while it is open, and lets the game screen (1100) and reader (1200) stay above it (1050).
- One bug found while checking the first build and fixed: `window.dialogOpen` contained `bigPicture.opened`, so opening
  the screen switched **its own** shortcuts, wheel and gamepad off (a self-reference). Drops now check
  `bigPicture.opened` directly, `dialogOpen` stays about real dialogs, and the screen's own `overlayOpen` is only true
  for a game screen, the reader or a dialog. The temporary auto-open timer used for testing was removed before the final
  build (the build the owner first opened still had it, which is why Big Picture opened by itself).
- VERIFIED on Arch (Qt 6.12.1, g++): `cmake --build build/linux` (core + app) clean; `tests/core_tests` passes 1129
  checks; `ctest` passes core_tests and reader_bridge_tests; the core-only build still configures/builds and passes
  1129 checks; the app starts offscreen and stays running with **no QML warnings**; a temporary offscreen harness opened
  Big Picture and reported `opened: true`, `overlayOpen: false`, 8 categories, 208 rows in Music, Down moving the focus
  0 -> 1, Right changing the category to Desktop, and a clean close; the final build no longer opens it by itself.
- NOT VERIFIED: the screen by eye (layout, blur cost, wave animation, full-screen on KDE/Wayland), real keyboard/mouse
  input in a window, a real controller (none was connected; SDL mapping and repeat are only unit-tested), the game
  screen/reader staying above Big Picture on screen, and a build/run on Windows.
- Known differences from Electron: the music panel (now playing / queue) inside Big Picture waits for the music player
  (R11) and the mini player is not shown over Big Picture yet; the gamepad mapper uses the first standard-layout
  controller and only maps the buttons listed above; `X`/`F` does nothing on folders (as in Electron).
- What to check: click **Big Picture** in the sidebar (it should not open by itself), move with arrows/Q/E and the
  wheel, open a folder and come back with Esc, favorite with F, open a game/book and return, leave with Desktop or
  Start; then plug a controller and repeat with A/B/X, D-pad/stick, LB/RB, LT/RT and Start.


## R8 - Online artwork and automatic covers (2026-12-12) - DONE (core tested, app built and run offscreen; on-screen and live-key check by the owner pending)

Port of `src/main/onlineArt.ts`, `src/main/steamGridDb.ts`, `src/main/autoCovers.ts`, the online IPC handlers and
`src/renderer/src/components/OnlineArtDialog.tsx`.
- core (part of `rancha_core`, no Qt): `online_art.{h,cpp}` builds every request of the four databases (SteamGridDB,
  TMDB, AniList, TVmaze), reads their answers, recommends providers per item kind, checks the API-key patterns
  (TMDB `[A-Za-z0-9._-]{0,600}`, SteamGridDB `[A-Za-z0-9]{0,80}`), cleans the search term (120 UTF-16 units) and only
  allows picture downloads from each provider's own hosts. `sha1.{h,cpp}` is a small SHA-1 (`sha1Hex`).
  `auto_covers.{h,cpp}` names a cached cover `<sha1(itemId)>-<floor(mtimeMs)>-<size>.jpg` like Electron, and
  `AutoCoverStore` keeps them in the data folder's `cover-cache`, with `sweep` removing covers of items that no longer
  exist. Tests: `tests/test_online_art.cpp` (requests, answers, hosts, SHA-1, cover names and the sweep).
- `app/OnlineArtBridge.{h,cpp}` (QML singleton): moves bytes with QNetworkAccessManager; every call returns a ticket and
  answers with a signal carrying it, so stale answers are ignored. Keys are read from Settings at request time (the
  SteamGridDB and TMDB fields were already in the Settings page).
- `app/qml/OnlineArtDialog.qml`: pick a provider, search, first click selects a result, a second click or double click
  uses the picture, errors on one line. The item editor has **Find online...** next to the cover and the wallpaper
  pickers; the picked picture goes to the normal crop step, like a chosen file.
- `app/AutoCoverProvider.{h,cpp}` (`image://rancha-autocover/<name>/<base64url target>`): a comic, manga or PDF without
  a chosen cover shows its first page, scaled to at most 600x900, saved once as JPEG (quality 85) in `cover-cache` and
  made again only when the book file changes; a book whose first page cannot be read is not tried again until restart.
  Pictures load on Qt's image threads. The `coverUrl` role and the Big Picture map fall back to it; the item editor
  still shows "no image" (the map carries it apart as `autoCoverUrl`). Stale covers are swept when the library opens.
- Also fixed: the user-cover folder (`covers_`) was never opened in `loadLibrary`, so saving a chosen cover always
  failed; it is now opened there and closed in `closeLibrary`.
- VERIFIED on Arch (Qt 6.12.1, g++): `cmake --build build/linux` (core + app) clean; `tests/core_tests` passes 1254
  checks; `ctest` passes core_tests and reader_bridge_tests; the app starts offscreen and stays running with no QML
  warnings. TVmaze and AniList answer shapes were checked against the live servers.
- NOT VERIFIED: the dialog and the automatic covers by eye, real SteamGridDB/TMDB searches (they need the owner's
  keys), and a build/run on Windows.
- What to check: put the SteamGridDB and TMDB keys in Settings; edit a game, click **Find online...**, search, pick a
  cover and a wallpaper and crop them; try a movie (TMDB/TVmaze) and an anime/manga (AniList); add a CBZ, a picture
  folder and a PDF without a cover and check their first page shows on the card and in Big Picture; remove the item and
  restart, its file in `cover-cache` should be gone.

## R9 - Emulators and ROM folders (2026-12-13) - DONE (core tested on Linux and under Wine, app built and run offscreen; on-screen check with real emulators by the owner pending)

Port of `src/shared/emulators.ts`, `src/main/emulatorLaunch.ts`, `runWithEmulator` and the cores handlers of
`src/main/ipc.ts`, `src/renderer/src/components/EmulatorsPanel.tsx` and the core picker of `ItemDialog.tsx`.
Windows first; Linux gaming (Wine/Proton, Steam, Epic) is its own milestone, R10 in `docs/QT6_MIGRATION.md`.
- core (part of `rancha_core`, no Qt): `emulators.{h,cpp}` has the presets of `EMULATOR_PRESETS` (RetroArch, Dolphin,
  PCSX2, DuckStation, PPSSPP, RPCS3, Cemu, Ryujinx, melonDS...; their arguments are from memory, as in Electron),
  `newProfile` (free ids `retroarch`, `retroarch-2`...), `buildLaunch` with the tokens `{rom}` `{core}` `{romdir}`
  `{romname}` `{entry}`, `resolveEntry` (relative pattern with `*`, case-insensitive, `..` refused), the RetroArch
  core folders (the `cores` folder next to the program; on Linux also the places from Electron, not verified), the
  likely-core hints (a star; filled in by itself only for unambiguous types, never for .iso .cue .chd .m3u .pbp .ciso)
  and `runWithEmulator` with Electron's messages (emulator removed, program not set or not found, core not chosen or
  not found, main file not found in the game folder). The program is started WITHOUT a shell, with the arguments as a
  list and the emulator's folder as working folder; a program given by name only (`retroarch`, `flatpak`) is looked
  up through PATH. Tests: `tests/test_emulators.cpp`.
- `app/SettingsBridge`: `emulators`, `emulatorPresets`, `maxEmulators`, `addEmulator`, `changeEmulator`,
  `removeEmulator`. A change is checked with `sanitizeEmulators` before it is saved, so a typo (empty name, line break,
  `..` in the main file) shows an error instead of silently dropping the profile.
- `app/qml/SettingsPanel.qml`, new **Emulators** tab: a preset list + **+ Add** (opens the program dialog), one card per
  emulator (name, program, Choose program... / Change..., remove), and under **Advanced** the name, the command-line
  arguments and the main file inside a game folder.
- `LibraryModel::emulatorCores` + `ItemEditorDialog.qml`: the core is now a list of the installed cores (likely ones
  first with a star); the game's own core stays in the list as "(not found)" when it is not installed; changing the
  emulator or the file fills in the likely core when none is chosen; with no cores the dialog says where to download
  them (RetroArch: Online Updater > Core Downloader). Emulator and core stay required, as before.
- `LibraryModel::launch`: a console game now starts with its emulator profile (`QProcess::startDetached`) instead of
  "Console games (emulators) cannot be started from the new app yet."
- `FolderImport`: a ROM import with RetroArch also gets the likely installed core per game (Electron did this too).
- VERIFIED on Arch: Qt 6.12.1 build (`build/linux`, core + app) clean apart from the known GuiPrivate CMake note;
  `tests/core_tests` passes 1335 checks; `ctest` passes core_tests and reader_bridge_tests; the app starts offscreen and
  stays running with no QML warnings. Qt 6.8.3 build (the CI version, in `.devtools/`) and its `ctest` pass too.
  Windows: the core tests were cross-built with MinGW and run under Wine, 1256 checks, 0 failed (without the
  ZIP/RAR/page-source parts, which need zlib/libarchive).
- NOT VERIFIED: real emulators and the preset command lines, the Linux core folders and Flatpak, the panel and the
  editor by eye, and the app itself on Windows (only the CI builds it).
- Not ported (Electron's own "not yet" list): RetroArch playlist import, hash matching, ScreenScraper, going back to the
  library when the emulator closes, Wine/Proton profiles (these go to R10).
- What to check: Settings > Emulators, add RetroArch and choose its program; download a core in RetroArch; add a game
  with Add > Console game (.sfc or .gba: the core should fill in by itself with a star; .iso or .chd: you choose);
  start it; then remove the core file and start again (message "core not found"); add Dolphin or PCSX2 the same way;
  try Advanced (arguments, a Cemu/RPCS3 folder game); import a ROM folder with RetroArch and check the cores.

## R10a - Linux gaming: Wine/Proton core, launch and settings (2026-12-13) - DONE (core tested on Linux and under Wine, app built and run offscreen; on-screen check and real games by the owner pending)

First step of R10 in `docs/QT6_MIGRATION.md`. The ideas come from the Irori launcher (`runtime/src/discovery.rs`,
`env.rs`, `prefix.rs`, `runtimes.rs`); Irori is GPL-3.0 and Rancha is not, so no code was copied, everything is new.
- core `wine.{h,cpp}` (no Qt, file system passed in): finds Wine/Proton builds in Rancha's own folder
  (`~/Rancha/.data/tools/{proton,wine}`), Heroic (native + Flatpak), every Steam
  `compatibilitytools.d` (native, Flatpak, Snap, `STEAM_EXTRA_COMPAT_TOOLS_PATHS`, the system folders), Valve's own
  Proton only when turned on, Lutris, Bottles, programs added by hand, and the distribution's `wine`
  (`wine --version`). Broken builds (no program, Wine without wineserver) and `UMU-Latest*` are skipped, one build
  reached twice is listed once; sorted Proton first, then by source, newest first (version-aware: GE-Proton10-2 >
  GE-Proton9-27). Recommended build: GE/CachyOS Proton, else any Proton, else Wine. A game whose chosen build is gone
  gets a message instead of silently switching.
- umu-run: used for Proton when it is installed (PATH, Rancha's `tools/umu`, Heroic's copy), and NEVER required:
  `gaming.useUmu` (all games) and each game's `options.useUmu` turn it off; then Proton runs directly
  (`proton waitforexitandrun`, prefix in `<prefix>/pfx`).
- Launch variables: `WINEPREFIX`, Proton's `STEAM_COMPAT_*`/`PROTONPATH`/`PROTON_VERB`, `GAMEID=umu-0` with umu,
  esync/fsync/ntsync (on by default), FSR + strength, FPS HUD (`DXVK_HUD=fps`), plain Wine always keeps
  `winemenubuilder.exe=d`; the user's own variables come last and win. Extra game arguments are split like a command
  line. Started WITHOUT a shell.
- Prefixes: one per game, `~/Rancha/.data/prefixes/<safe name>-<first 8 of the item id>`, remembered once made
  (renaming the game does not move it).
- core `gaming_settings.{h,cpp}`: the choices live in their own `gaming.json` in the data folder (Qt app only, so
  `settings.json` stays as Electron knows it). Checked on read like settings.json (clamped numbers, valid variable
  names only, limits), saved safely (`.tmp` then rename), a damaged file is moved to `gaming.json.damaged`.
  Tests: `tests/test_wine.cpp`, `tests/test_gaming_settings.cpp`.
- `LibraryModel::launch` (Linux only): a `.exe` game now starts through Wine/Proton (`QProcess` with the launch
  variables) instead of being handed to the system. Windows is unchanged.
- VERIFIED on Arch: `build/linux` (core + app) builds with no warnings; `core_tests` passes 1523 checks; `ctest`
  passes; the app starts offscreen and stays running with no QML warnings. Windows: core tests cross-built with MinGW
  and run under Wine, 1444 checks, 0 failed.
- NOT VERIFIED: how the new Settings screen and the editor's Wine section look and behave on screen (owner to check);
  starting a real game with Wine, GE-Proton and umu-run; Flatpak/Snap Steam paths.
- One app-wide `GamingStore` (`app/GamingAccess.{h,cpp}`) is shared by the settings screen and the launch, so a
  prefix remembered at a game's first start is never overwritten by an open screen.
- `GamingBridge` (QML singleton): the builds found (scanned once, "Look again" rescans), recommended and default
  build, umu on/off, Valve's Proton on/off, prefixes folder, builds added by hand, the options for new games, and one
  game's own choices (`game` / `saveGame`; an empty prefix never clears a remembered one).
- Settings is now a full-window screen (title bar to drag the window, Back / Esc, window buttons, resize edges),
  tabs on the left with icons, the open tab's cards on the right. New themed controls used everywhere in it:
  `RButton`, `RComboBox`, `RSlider`, `RSwitch`, `RTextField`, `SettingsCard`, `ToggleRow`.
- New **Linux gaming** tab (Linux only, `LinuxGamingSettings.qml`), split into sections picked from a themed tab bar
  at the top so only one shows at a time (the error box stays above them):
  - **Versions**: the default build ("Automatic" first), the build list with badges (default, recommended, Proton /
    Wine, source), look again, add / remove builds by hand, Valve's Proton switch. The tab shows the number found.
  - **umu-launcher**: status + switch (never forced). The tab has a dot: green on, grey off, orange not installed.
  - **Prefixes**: the prefixes folder (change, open, back to the default).
  - **Game options**: `WineOptionsEditor` for the options of new games (esync, fsync, ntsync, FSR + strength, FPS,
    umu, own variables, extra arguments).
- Game editor (`ItemEditorDialog.qml`): a **Wine / Proton** section for a `.exe` PC game on Linux (version or
  "Default", prefix change/open, the same options editor, "Reset to the defaults"). Saved only when something was
  changed there, so an untouched game keeps following Settings; a new item's id comes from
  `LibraryModel.lastSavedId()`. The editor's buttons, text boxes, lists and slider now use the themed controls too.
- Later: R10b download manager, R10c Steam library (Linux and Windows), R10e settings and the missing Windows
  options; Epic is postponed.
- What to check: on Linux add a Windows game (.exe) and start it with only the distribution's Wine installed; then
  with GE-Proton in `~/.steam/steam/compatibilitytools.d`; with umu-run installed and again after setting
  `"useUmu": false` in `gaming.json`; check the prefix appears under `~/Rancha/.data/prefixes`.

## R10b - Linux gaming: Wine/Proton download manager (2026-12-13) - DONE (core tested on Linux and under Wine, app built and run offscreen; on-screen check and a real download by the owner pending)

Second step of R10. The ideas come from Irori (`runtime/src/manager.rs`, `download.rs`, `core/src/archive_guard.rs`);
Irori is GPL-3.0 and Rancha is not, so no code was copied, everything is new (and some rules are stricter).
- core `wine_downloads.{h,cpp}` (no Qt, no network, no disk): the sources GE-Proton
  (`GloriousEggroll/proton-ge-custom`), Proton-CachyOS and Kron4ek's Wine (staging first, never tkg / wow64); GitHub's
  release list read into releases (drafts, ARM builds and files from anywhere but the project's own
  `github.com/<repo>/releases/download/` left out); the x86-64 tarball picked; the strongest published checksum
  (SHA-512 before SHA-256), and a checksum file only counts when it names this exact file with a digest of the right
  length; safe folder names; archive entry paths (absolute, `..`, backslash refused) and links resolved inside the
  folder, following links already unpacked.
- core `tool_unpack.{h,cpp}` (libarchive, Linux only): unpacks the tarball into a folder that must not exist yet,
  first folder stripped; nothing may be written or linked outside it; device files skipped; size / entry limits;
  progress and cancel; the folder is removed again when it fails. Tests: `tests/test_wine_downloads.cpp`,
  `tests/test_tool_unpack.cpp` (the MinGW check leaves the unpack test out, like the other libarchive tests).
- `ToolDownloadsBridge` (QML singleton, Linux only): asks GitHub for the list (generic User-Agent `Rancha`, nothing
  about the user; redirects followed to GitHub's own hosts only; size limits on every answer), a queue that
  downloads one build at a time into `<tools>/.downloads/*.part` (a stopped download continues with a Range request
  when Install is pressed again), checks the checksum and unpacks on a worker thread, unpacks into `<tools>/.staging`,
  checks it really is a Proton / Wine build, then moves it into `<tools>/proton` or `<tools>/wine`, where the version
  list finds it. Cancel at any stage; remove an installed build (a link is removed, never followed).
- New **Downloads** section in Settings > Linux gaming (`ToolDownloads.qml`): pick the project, its newest versions
  (date, size, pre-release / no-checksum badges, release notes, Install), pre-releases hidden unless turned on, the
  queue with progress and Cancel, and "Installed by Rancha" with Remove (pressed twice) and Open the folder. After an
  install or removal the Versions list looks again (`noteToolsChanged()` in `GamingAccess`).
- VERIFIED on Arch: `build/linux` builds; `core_tests` passes 1703 checks; `ctest` passes; the app starts offscreen
  with no QML warnings. Windows: core tests cross-built with MinGW and run under Wine, 1588 checks, 0 failed.
- NOT VERIFIED: a real download from GitHub (list, progress, resume after cutting the connection, checksum, install,
  remove) and how the section looks on screen (owner to check).
- What to check: Settings > Linux gaming > Downloads: install the newest GE-Proton, cut the internet half way and
  press Install again (it should continue), then see it under Versions and start a game with it; remove it again.

## R10c - Steam library on Linux and Windows (2026-12-13) - DONE (core tested on Linux and under Wine, app built and run offscreen; on-screen check with a real Steam by the owner pending)

Ideas from the Irori launcher (which Steam files hold the libraries and games, which apps are tools, where the covers
are, which steam:// link starts a game). Irori is GPL-3.0: no code was copied, everything is written from scratch.

- Core `rancha/steam_library.h` / `core/src/steam_library.cpp` (pure logic, the file system is passed in):
  - a reader for Valve's text VDF files (libraryfolders.vdf, appmanifest_<id>.acf, config.vdf);
  - where Steam is: Linux reuses `linuxSteamDirs` (wine.h); Windows reads the registry (HKCU SteamPath, HKLM
    InstallPath) and falls back to Program Files; links (~/.steam/steam) count once;
  - every library (new and old libraryfolders.vdf, BaseInstallFolder_<n>), only folders with steamapps;
  - installed games from the app manifests: only fully installed ones, Proton / Steam Linux Runtime /
    redistributables / SteamVR left out, installdir may not leave steamapps/common, a game in two libraries once;
  - the cover Steam keeps (appcache/librarycache/<id>, also one folder down), best size first;
  - `gameLink(id)` = steam://rungameid/<id>, `appIdOfLink`.
  - Tests: `tests/test_steam_library.cpp`.
- Launch (`core/src/launch.cpp`, changed): a steam:// or http(s) target is opened by the desktop on every platform
  (`planLaunch`), and such targets are never reported missing (`findMissing`, `openLibraryItem`).
- App: `SteamImport` (C++, scan in the background like FolderImport) and `SteamImportDialog.qml`: Add menu >
  "Steam games…". Games already in the library are shown greyed out and not ticked; search, select all / none,
  "Look again". Added games are top-level launchables pointing at steam://rungameid/<id>; the cached cover is copied
  into the library's covers (at most 600x900). Steam starts the game (Proton included on Linux).
- VERIFIED on Arch: `build/linux` builds; `core_tests` passes 1758 checks; `ctest` passes; the app starts offscreen
  with no QML warnings; qmllint shows no warnings for SteamImportDialog.qml. Windows: core tests cross-built with
  MinGW and run under Wine, 1643 checks, 0 failed.
- NOT VERIFIED: a real Steam install (Linux native, Flatpak, Windows registry), real covers, starting a game through
  Steam, and how the dialog looks (owner to check).
- What to check: Add > Steam games…: the installed games are listed with covers, Proton and runtimes are not; add a
  few, start one from the library (Steam opens and runs it); open the dialog again: they show "Already in the library".

---

## R10e - Game start options, every platform (2026-12-13) - DONE (core tested on Linux and under Wine, app built and run offscreen; real games and the Windows-only options by the owner pending)

Started as "the missing Windows gaming options" and grew into start options for every platform, with a Windows-only
part. (There is no R10d.) Epic stays postponed.

- Core `rancha/game_options.h` / `core/src/game_options.cpp` (pure logic): `GameOptions` = what to do with Rancha
  while the game runs (stay / minimize / close), extra game arguments, working folder, environment variables, a
  command before and after the game, and on Windows "run as administrator" and the process priority (normal / high /
  low). `applyGameOptions(plan, options, platform, withWine)` turns a `LaunchPlan` into what is started; JSON in and
  out, defaults and per-game values live in the gaming settings (`gaming_settings`, changed).
  - Tests: `tests/test_game_options.cpp`.
- App: `GameRunner` (C++, new) starts the game: the command before it first (the game starts when it has finished,
  whatever its exit code), then the game, then the command after it once the game has ended; Rancha is minimized or
  closed as chosen. On Windows the game is started elevated when asked, and the priority is set on its process.
  Failures are shown in the status line. `LibraryActions.cpp` (changed) uses it for launchable items; other files open
  exactly as before, and Wine/Proton games keep their own path.
- Settings > Games (`GameSettings.qml`, new tab in `SettingsPanel.qml`): the defaults for every game.
- Item editor (`ItemEditorDialog.qml`, changed): "Starting the game" for a game or app (not ROMs or emulator items),
  with `GameStartEditor.qml` (new, shared with Settings). Arguments and environment are hidden when the game runs
  through Wine (its own Wine options cover them). Only what was changed is saved; `GamingBridge::saveGame` keeps the
  other saved parts of a game.
- VERIFIED on Arch: `build/linux` builds; `core_tests` passes 1846 checks; `ctest` passes; the app starts offscreen
  with no QML warnings; qmllint shows nothing new for the new and changed files. Windows: core tests cross-built
  with MinGW and run under Wine, 1731 checks, 0 failed.
- NOT VERIFIED: starting real games with these options, minimize / close and coming back, the before / after
  commands, and on Windows "run as administrator" (the UAC prompt) and the priority. All 20 `app/*.cpp` files
  (including the Windows parts of `GameRunner.cpp` and the registry part of `SteamImport.cpp`) compile with MinGW
  against Qt 6.8.3 for Windows (no errors; the only warnings come from Qt's own headers). Not done: moc output, the
  link (no MinGW libarchive / zlib / SDL2 here) and running the app on Windows. How the pages look (owner to check).
- What to check: Settings > Games: change the defaults; open a game in the item editor > "Starting the game": add an
  argument, a variable and a command before/after, choose "Minimize Rancha"; start the game and see that all of it
  happens and Rancha comes back afterwards.

---

## Add menu fits the open section (2026-12-13) - DONE (app built, qmllint clean, run offscreen; on-screen check by the owner pending)
- `TopBar.qml`: the Add button shows only in folder views (not in flat views), and its menu holds only what fits the
  open top-level section (Home: collection, files, folder; Games: PC game, console game, files, folder, Steam;
  Applications: app, files, folder; Video / Music / Reading: their own kind, files, folder; other sections: everything).
- `ContentTypeDialog.qml`: "Add a whole folder" asks only for the section's kinds (Games: PC games or ROMs;
  Applications: apps; Video, Music, Reading: their own kind) and skips the question when one kind is left.
- `Main.qml`: "Add several files at once" shows only the section's file types, with "All files (*)" last.
- What to check: open each section and the Add menu, add a folder and several files in each; at Home everything is offered.

---

## R10f: emulator downloads (2026-12-13) - DONE (core tests pass on Linux and Windows, app built, qmllint clean for the new file, run offscreen; on-screen check and real downloads by the owner pending)
- `core/emulator_downloads.{h,cpp}`: the emulators Rancha can download (DuckStation, PCSX2, PPSSPP, RPCS3, Cemu, melonDS,
  mGBA, Azahar, xemu, Flycast, Vita3K), each with its preset, license, GitHub repo per system, the asset to pick and
  the program inside it. Reads GitHub's release list (drafts, foreign URLs and repeated tags skipped, `.sha256sum`
  checksums picked up), accepts only `https://github.com/<repo>/releases/download/<tag>/<file>`, makes safe folder
  names and picks the program (least deep path, no `..`, no absolute paths). Tests: `tests/test_emulator_downloads.cpp`.
- `tool_unpack`: `UnpackLimits::zipAnd7z` also opens `.zip` and `.7z` (only the emulator downloads turn it on).
- `app/EmulatorDownloadsBridge.{h,cpp}`: one download at a time (User-Agent `Rancha`, redirects checked, checksum,
  safe unpacking; an AppImage is kept as it is), install into Rancha's own emulators folder, remove, open the folder.
- `app/qml/EmulatorDownloads.qml`, shown in Settings > Emulators under the emulator list: choose an emulator, see its
  versions (pre-releases hidden by default), install, cancel, remove. A finished download fills in an emulator of the
  same kind that has no program yet, or adds a new one; "Add" on an installed one adds it again.
- What to check: download one emulator per system (an AppImage, a .zip and a .7z), see it added and start a game.

---

## R10f follow-up: RetroArch, cores, latest stable only (2026-12-14) - DONE (core tests pass on Linux and Windows)
- Settings > Emulators: the manual "Add an emulator" card is gone; a list of consoles (grouped by maker) is at the top.
  The picked console shows what plays it: its standalone emulators and RetroArch (Rancha picks the core), each with
  "Download" and "Add manually" (asks for its program); a full list shows a note. Consoles: `core/retroarch_systems.*`,
  tests in `tests/test_retroarch_systems.cpp`.
- Only the newest stable release is offered (no drafts, no pre-releases, no version list): `latestStableEmulatorRelease`.
- RetroArch and its libretro cores download from buildbot.libretro.com stable (idea from Irori, code written from scratch):
  `core/retroarch_downloads.*`, `app/RetroArchDownloadsBridge.*`, tests in `tests/test_retroarch_downloads.cpp`.
- Checks: Linux build clean, core_tests 2022 checks / 0 failed, ctest 2/2, offscreen run OK, qmllint no new warnings,
  MinGW core_tests.exe 1907 checks / 0 failed, app-check OK for both download bridges.
- Licence of shipping RetroArch downloads: to be settled later (on purpose, per the user).

## R10f fix: RetroArch cores found in Rancha's folders first (2026-12-14) - DONE (core tests pass on Linux and Windows, app checks pass)

- Cores in Rancha's own `tools/retroarch/retroarch-<v>/.../cores` folders (the one "open folder" opens) are always searched first, newest version first, even when the RetroArch profile points to a system RetroArch. Then the folder next to the program, then `~/.config/retroarch/cores` and the other usual places. No folder is listed twice.
- `ranchaCoresFolders(root, list)` in `core/src/emulators.cpp`; `coresFolders` takes the list as a 4th argument. `app/RanchaCores.h` gives the app's list; used by the game editor (LibraryActions) and folder import.
- Not confirmed yet why the game editor showed no core: with the current settings the core in Rancha's folder is found (checked with a small test program against the real folder). Needs a test in the app.
- Lists refresh by themselves: Settings > Emulators and the game editor read the folders again when the user comes back to Rancha (the window becomes active).
- Consoles that are ready to play are green in Settings > Emulators (green border and tint, plus the "Ready" badge).
- Tests: `ranchaCoresFolders` (both layouts, newest first, missing folder) and the order in `coresFolders`.

## R10f: BIOS files and a menu for each console (2026-12-14) - DONE (core tests pass on Linux and Windows, app built, app checks pass, no TypeError on start)

- Settings > Emulators shows a BIOS section for consoles that use BIOS files: each file, its region, and Found / Not verified / Missing. The rule (all needed, one of them, optional) is explained.
- Rancha never downloads BIOS files. The user adds their own copies (Add files: copied into RetroArch's system folder under the right name) or opens the BIOS folder.
- Files are checked by MD5 against known good copies (`core/src/bios.cpp`). A file that is there but not a known copy is Not verified; files with no known MD5 count as good. Files over 128 MB are not read.
- Find in a folder: the user picks a folder of their own files; Rancha looks through it and its subfolders (links not followed, at most 50,000 files, on a background thread), finds the BIOS files of every console, and copies them in under the right name. A file already there is never replaced by a copy that cannot be checked, nor is a good copy replaced. Nothing is downloaded.
- Each console has a small gear button that opens its menu. For now the menu has one action: open the emulator (RetroArch with the console's core, or a standalone emulator) without a game, to change its settings.
- Fixed `EmulatorDownloads.qml:48: TypeError: Cannot read property 'length' of undefined` (the list of ways can be undefined while the page is built).
- Tests: `tests/test_bios.cpp` (target names, rules, case on disk, MD5 good / bad copies).

## App sounds and sound packs (2026-12-14) - DONE (core tests pass on Linux and Windows, app built, app checks pass, qmllint adds no warnings, no errors on start)

- New sounds, one pack built in: Soft Marimba (`app/sounds/marimba/`, made by `app/sounds/make_marimba.py`, built into the app as a resource). 21 sounds: clicks, switches, menus and dialogs, favorites, downloads, errors, and eight for Big Picture.
- `SoundBridge` plays them (Qt Multimedia). Core's `parseWav` decodes each WAV once, and `QAudioSink` plays the PCM from memory. `QSoundEffect` played nothing on Linux with PipeWire (Qt 6.12), so it is not used.
- Main.qml plays: "lift"/"drop" when cards are dragged and put down, "whoosh" when the library goes to another section or folder, "notify" when the status line shows a message, and "success"/"error" when an emulator, RetroArch or tool download finishes or fails. Without Qt Multimedia the app still builds (`RANCHA_WITH_SOUND`), and Settings says there is no sound support.
- Sound packs: a folder in `~/Rancha/.data/sounds/<id>/` with a `pack.json` (name, author, description, files) and its .wav files. A pack can leave sounds out; those come from Soft Marimba. Broken packs are listed with the reason and cannot be picked. Files over 4 MB are skipped. Rancha writes a HOW-TO.txt into the folder.
- Settings > Sounds: the on / off switch (off by default), the list of packs, Try, Open sound packs folder, Look again. The chosen pack is saved (`soundPack`).
- Where sounds play now: every app button (tap; red buttons: delete), switches (on / off), dialogs, menus and Settings (open / close), Big Picture (open, close, move, row, end of a list, open a folder, start an item, back, favorite).
- Not hooked up yet: download / import finished, errors, page changes, card drag and drop (`success`, `error`, `notify`, `whoosh`, `lift`, `drop`).
- Tests: `tests/test_sound_packs.cpp` (pack ids, pack.json reading).
- Fixes after the first test (2026-12-14):
  - Headphones played sounds only on the left: PipeWire sends a one-channel stream to the left ear only. `SoundBridge::load()` now turns a mono sound into stereo (each sample twice).
  - A menu that opens a dialog (right-click > Delete) played "close" and then "open". "close" now waits 80 ms and is dropped if "open" plays within 80 ms before or after it (`kCloseWaitMs`, `closeTicket_`).
  - New sound "page": the reader plays it when the page or spread changes (`ReaderView.turnTo`). Soft Marimba has `page.wav` (a short paper brush); it has its own noise source, so the other WAVs are byte for byte the same.

## R10h: one BIOS folder per console (2026-12-14) - DONE (core tests pass on Linux and Windows, app built, app checks pass, qmllint adds no warnings, no errors on start)

- The user's BIOS files now live in one folder per console: `<data>/bios/<console>` (idea from Irori, code written from scratch). Add files, Find in a folder and Open folder all use this folder.
- Before an emulator starts (a game, or RetroArch from the console's menu), Rancha copies the console's files that the emulator's own BIOS folder does not have yet. A file already there is never replaced, and nothing is linked.
- The emulator's BIOS folder is found from its own data folder rules (portable mode, Documents / LocalAppData on Windows, XDG on Linux), read from the emulators' source, not guessed. RetroArch uses its system folder.
- Files already in the old RetroArch system folder are copied into the console folder once, when the BIOS section is shown. Nothing there is replaced or removed.
- Core: `consoleBiosFolder`, `biosSyncPlan`, `biosSystemsOf`, `BiosPlaces`, `emulatorBiosFolder`, `biosLaunchPlan` in `core/src/bios.cpp`. App: `app/BiosFolders.*`, used by `LibraryActions` and `RetroArchDownloadsBridge`. A note in Settings > Emulators explains the folder.
- Tests: `tests/test_bios.cpp` (console folders, copy plans that never replace, emulator BIOS folders per platform, launch plan).
- Checks: Linux build clean, core_tests 2228 checks / 0 failed, ctest 100%, offscreen run with no errors, qmllint no warnings in the changed QML, MinGW core_tests.exe 2113 checks / 0 failed, app-check OK for BiosFolders, LibraryActions and RetroArchDownloadsBridge.

## R10h follow-up: Settings > Emulators order and the console menu (2026-12-14) - DONE (app built, qmllint adds no warnings, no errors on start; not yet looked at in the running app)

- Order from top to bottom: tabs, Ready to play, More consoles, the picked console's emulators (Play …), its BIOS, then the picked emulator (download / install). Picking a console in More consoles no longer pushes the list down.
- The emulator cards at the end of the page moved into each console's gear menu: every emulator added for that console, with Open (without a game), Change… / Choose program…, Remove and Advanced (name, arguments, main file). The menu scrolls when it is long.
- Emulators that play no console (your own "custom" ones) stay on the page as before.
- A search field next to the tabs finds consoles by name (or maker) in every tab while something is typed; "No console with that name." when nothing matches.
- QML only: `app/qml/EmulatorDownloads.qml` (order, menu, `menuEmulators`, `inConsoleMenu`, `chooseProgram`), `app/qml/SettingsPanel.qml` (opens the program dialog for the menu, lists only the other emulators).

## System file pickers on Linux (2026-12-14) - built, app check passes; the picker itself still to be looked at by the owner

- File and folder pickers now use the desktop's own picker through the XDG desktop portal (KDE, GNOME, …) instead of Qt's built-in one: `app/main.cpp` sets `QT_QPA_PLATFORMTHEME=xdgdesktopportal` before the app starts, and unsets it right after so games and emulators started by Rancha do not inherit it. A `QT_QPA_PLATFORMTHEME` the user set is kept. If no portal runs, Qt falls back to the desktop theme.
- Why: Rancha is a `QGuiApplication`, so the KDE and GTK themes give it no native picker; the portal does.
- Windows already uses the Explorer picker (Qt Quick Dialogs are native there). No QML change.
- Known: on KDE, Qt prints `qt.qpa.services: Failed to register with host portal … Connection already associated` once at start (the portal theme and the KDE theme both register the app id). Harmless.

## Settings > Emulators: one window per console (2026-12-14)

- The page shows only the consoles: tabs, the console search, Ready to play and More consoles.
- A click on a console opens its own window (a modal Popup, styled like the gear menu): how to play it, its BIOS folder and the picked emulator (download and install, install folder, manual pick, ...). It scrolls when it is taller than the window.
- The gear menu of each console is unchanged.

### Fixes (2026-12-14)

- Opening a console window forgets the emulator picked for the previous console: nothing is picked until the user clicks one.
- PCSX2 (and any project with nightly pre-releases): when the newest releases on GitHub are all pre-releases, GitHub's "latest" release (always the newest stable one) is asked for too (the idea comes from Irori). Checked by hand: the 100 newest PCSX2 releases are all pre-releases, latest = v2.8.2 with the Linux AppImage and the Windows 7z.
- PS2 BIOS: the console now has a BIOS card (one file is needed). PS2 dumps have no fixed names, so any scph*.bin or ps2*.bin counts and keeps its own name; a name another console uses exactly (scph1001.bin is PS1) is not taken by the scan.

### BIOS for every console, emulator updates (2026-12-14)
- BIOS entries added for gb, gbc, snes (BS-X, Sufami Turbo), gamecube, sms, gamegear, genesis, 32x, dreamcast, atari7800, jaguar, msx, arcade (neogeo.zip) as optional, and lynx and coleco as needed. Names and MD5s come from libretro's System.dat. Rancha still never downloads a BIOS.
- Not covered: PS3 (firmware), Switch (keys and firmware) and Wii U (keys) are set up inside the emulator itself, not as files in a BIOS folder. ZX Spectrum, Amstrad CPC and C64 cores carry their own ROMs.
- Emulator downloads show no version, build or date, only the download size ("Ready to download" / "An update is ready" / "Up to date").
- Update: when an older download of the emulator is installed and a newer stable release exists, the button reads "Update". After the install, the emulator entry that ran the older download points to the new one. The older folder stays, marked "Downloaded (older)", with its own Remove.
- Update, second pass: one folder per emulator. The current version lives in `<id>` (its version in a small file inside), the one before it in `<id>-older`, and only that one older copy is kept. The finished install tells the page which program it replaces, so exactly the entry that ran it is moved to the new program, and no second entry is made. Downloads from before (`<id>-<version>`) still count: as current while no `<id>` folder exists, and as the older copy after the first update. The older copy reads "Older version, kept in case the new one has a problem".
- Checks: Linux build, core_tests (2300, 0 failed), ctest, qmllint (193, none in EmulatorDownloads.qml), offscreen start with no errors, MinGW build and wine core_tests (0 failed). Not yet looked at in the running app.

### Console window like Irori's, versions as folders (2026-12-14)

- First click on an emulator: the check "ask GitHub?" ran before the page knew which emulator was picked, so nothing was asked until another emulator was picked and back. It now runs right after (`Qt.callLater`). Opening a console window also asks GitHub about every downloadable emulator of that console at once.
- Folders as Irori keeps them (`~/.local/share/irori/engines/duckstation/2026-11-26/`): `<id>/<version>`, one folder per version, the newest is current and one older copy is kept. DuckStation's version is a date (from the file's build date or the release date). Versions compare part by part, numbers as numbers (`2026-12-12` > `2026-11-26`, `2.10` > `2.9`). Older `<id>-<tag>` folders still count.
- Window header: the console name, a badge (Update / Missing BIOS / Ready) and the number of emulators. One card per emulator: name, Added badge, how it runs (built into RetroArch / standalone + licence), and an `Update to <version>` button when a newer stable release exists.
- What a card shows (replaces "no version, only the size" above): before the emulator is downloaded, only the download size ("Download size: 92 MB"); once Rancha downloaded it, its installed version ("Version 2026-11-26 · Downloaded by Rancha · 92 MB"). The rows under the picked emulator read "Installed version …" and "Older version …, kept in case the new one has a problem", each with its size.
- An emulator the user added by hand (their own program) gets no update offer: Rancha does not know its version. Irori does the same: a custom program is used as it is, and updates are offered only for the versions Irori downloaded itself.
- Checks: Linux build, core_tests (2311, 0 failed), ctest, qmllint (193, none in EmulatorDownloads.qml), offscreen start with no errors, MinGW build and wine core_tests (2196, 0 failed), app check for EmulatorDownloadsBridge.cpp (its one warning is inside Qt's own qanystringview.h, not ours). Not yet looked at in the running app.

### No more gear menu; a quiet update mark (2026-12-14)

- The gear on the console tiles and its menu are gone. What it showed (the emulators added for the console, with Open, Change… / Choose program…, Remove and Advanced) is now the first card of the console window, "Your emulators for …", always at the top.
- Order of the console window: header, "Your emulators for …" (the ones already added), Play (the emulator cards), the picked emulator (download, update, install folder, …) right under them, then BIOS (when the console has one).
- Update mark (the idea comes from Irori, which marks the console): when Settings > Emulators opens, Rancha asks GitHub only about the emulators it downloaded itself. A console tile with such an emulator that has a newer stable version gets a small dot and reads "Update available" instead of its emulator names. Nothing else in the app shows it: no notice, no badge in the main menu.
- QML only: `app/qml/EmulatorDownloads.qml` (`listInstalled`, `consoleHasUpdate`, ChoiceTile `update` instead of `gear`, blocks moved).
- Checks: Linux build, qmllint (193, none in EmulatorDownloads.qml), offscreen start with no errors. Not yet looked at in the running app.


### Emulator downloads go on from where they stopped; Settings > Downloads (2026-12-15)

- A cancelled or cut-off emulator download is kept in `tools/emulators/.downloads`. Download (now "Resume", with "X of Y downloaded") asks GitHub for the rest with an HTTP `Range` header. This is Qt's own network code, so it works the same on Windows, with no curl.
- Safe by design: only when GitHub gave the size; the part's name carries the version and a short fingerprint of the listed file (link, size, date), so a newer build under the same tag never continues an old part; a 206 answer must start exactly where the file stops (`contentRangeStart`), else it fails and starts again; a 200 answer (no range support) rewrites the file from the start; a part already complete goes straight to the checksum. Bad, too big or unpacked-with-error files are still removed.
- Settings > Downloads (new tab): how many unfinished downloads there are and their size, "Remove unfinished downloads" (off while anything downloads), and "Remove old unfinished downloads" (on by default, `cleanOldDownloads`): at start, the ones not written for 7 days are removed. It looks at the `.downloads` folders of emulators, RetroArch and Wine/Proton (only regular files right inside, never through a link).
- RetroArch and its cores go on the same way (a core's part is named by its CRC from the buildbot index, RetroArch's by its version; a 206 must start where the file stops; a 416 means all of it is there, then checked/unpacked as usual). Wine/Proton already went on after a cut-off; now a cancelled one is kept too, and a 206 must start where the file stops.
- New: `core/include/rancha/download_cache.h`, `core/src/download_cache.cpp`, `tests/test_download_cache.cpp`, `app/DownloadCacheBridge.h/.cpp`. Changed: `app/EmulatorDownloadsBridge.h/.cpp`, `core/include/rancha/settings.h`, `core/src/settings.cpp`, `app/SettingsBridge.h/.cpp`, `app/qml/EmulatorDownloads.qml`, `app/qml/SettingsPanel.qml`, `app/qml/Main.qml`, CMake lists, `tests/main.cpp`, `tests/test_settings.cpp`.
- Checks: Linux build, core_tests (2326), ctest, qmllint (193, unchanged), offscreen start, MinGW build, wine core_tests (2211), app-check of the three changed bridges. Not yet tried with a real download in the running app.

### More places make the app sounds (2026-12-15)

- Menu rows (every RMenu: add, tags, sort, item menus) click with "tap", danger rows with "delete"; combo boxes "pop" when the list opens and "tap" on a pick; chips, the Settings tabs, the Linux gaming tabs, the sidebar, the search scope and the view buttons "tap"; the favorite star "pop"; the game screen: Play "bp_launch", Close "close".
- Emulator window: console tiles, the tabs and the emulator cards "tap"; the console window "open"/"close" like the other dialogs.
- Changed: `RMenuItem.qml`, `RComboBox.qml`, `Chip.qml`, `SettingsPanel.qml`, `LinuxGamingSettings.qml`, `Sidebar.qml`, `TopBar.qml`, `CoverCard.qml`, `GameScreen.qml`, `EmulatorDownloads.qml`. qmllint stays at 193.

### One sound per click, and the Inter font (2026-12-15)

- SoundBridge.play: one user action makes one sound. "tap", "pop" and "close" wait 80 ms and are dropped when
  another sound comes (a console tile "tap" + its window "open", a menu "close" + the dialog its item opens, a sidebar
  "tap" + the section change "whoosh"); any sound within 80 ms after one started is dropped as part of the same
  action. This replaces the old "close"-only rule.
- The app font is now Inter 4.1 (SIL OFL 1.1), bundled as four static, subset TTF files (Regular, Medium, SemiBold,
  Bold, about 220 KB each) in assets/fonts; all four carry the family name "Inter", so font.weight picks the file.
  The normal text is Inter Regular 15 px. Poppins is removed. No ExtraBold/Black: the one Font.ExtraBold
  (BigPicture) is now Font.Bold, and DemiBold now really is 600 (Poppins had no 600 file, so it drew 700).
- Checked: Linux build, core_tests, ctest, offscreen run (0 QML errors; the log shows the four files as "Inter"),
  qmllint 193; MinGW build + wine core_tests (2211 checks, 0 failed), app-check main.cpp, SoundBridge.cpp,
  SteamImport.cpp. The CI builds Windows with MSVC 2022 + Qt 6.8 (windows-2022): no new API above Qt 6.8 is used.

## R10 Irori ideas: wrappers, frame limit, launch diagnosis, anti-cheat, system info, ROM thumbnails, winetricks (2026-12-15) - built and tested; not yet looked at in the running app
- Wrapper chain per game (all off by default, none forced): gamescope -> the user's wrappers -> MangoHud -> GameMode
  (gamemoderun, new) -> umu. A tool that is not installed is skipped with a note in the log. MangoHud owns the HUD
  when on (no DXVK_HUD then).
- One frame limit per start: one FPS value, applied by exactly one of gamescope -r, MangoHud fps_limit or
  DXVK_FRAME_RATE (auto = gamescope, else MangoHud, else DXVK).
- "Why didn't it start?": the game's last log, the DLLs its exe imports (PE imports), anti-cheat and sync settings ->
  ranked fixes (LaunchFixList.qml); env / wrapper-off / winetricks fixes can be used from the game's editor.
- Anti-cheat: AreWeAntiCheatYet list fetched at runtime (User-Agent "Rancha"), cached on disk, shown in the game's
  editor for Wine games. Not bundled.
- System info (CPU, RAM, GPU, Vulkan, tool versions) in Settings > Linux gaming and at the top of each game log.
- ROM thumbnails from libretro-thumbnails (box art, title screen, snap: a picture of that game, not a console logo),
  buttons in the editor for RetroArch items, through the usual crop step. Never downloads BIOS files.
- Winetricks per prefix: per-game verbs (WineOptions::verbs, saved in gaming.json), validated (lowercase, digits,
  _ . = -, no leading "-", <= 64 chars, <= 32 verbs). Before the game starts, the verbs missing from the prefix's
  winetricks.log run once: "umu-run winetricks -q ..." when umu is used, else "winetricks -q ..." with WINE /
  WINESERVER / WINEPREFIX of the game's own build (Proton: files/bin or dist/bin). A failure is told and the game
  still starts. protontricks is not used (Steam prefixes only).
- Checked: Linux build, core_tests (2546 checks, 0 failed), ctest, offscreen run (0 QML errors), qmllint 193 (no new
  warnings); MinGW build + wine core_tests (2431 checks, 0 failed); app-check GameRunner, LibraryActions,
  GamingBridge, GamingAccess, AntiCheatBridge, RomThumbBridge.

## Settings > Emulators: console marks, bigger tiles; editor keeps the last typed text (2026-12-15) - built, tests and lint pass; not yet looked at in the running app
- Each console tile shows the console's mark in the middle and its full name (up to two lines) at the bottom. Tiles are 208x142 instead of 196x62, so long names fit.
- `app/qml/ConsoleLogo.qml`: Rancha draws the marks itself from text, colours and simple shapes. No logo file or artwork is copied from anywhere, Irori included. A console with no mark of its own gets its initials on a grey chip.
- `ItemEditorDialog.qml` `save()`: focus moves away before saving. A text field only hands over its text when it loses focus, and the Save button doesn't take focus, so what was typed last (for example the Winetricks verbs) was being dropped.
- Update: the user asked for the real logos. 45 consoles now show the logo from the Carbon EmulationStation theme (`app/assets/consoles/<id>.svg`, source and licence in `CREDITS.txt`: CC BY-NC-SA 2.0, the logos themselves are the console makers' trademarks). The rest (Wii U, Switch, Pokémon mini, PS3, NAOMI, CD-i, MSX) keep the drawn mark. Most logos sit on a dark chip; the few drawn in dark colours sit on a light one. Rancha is proprietary and this licence is NonCommercial and ShareAlike, so it needs checking with Aria before a release.

## R11 Music: Tauon-style music page, lyrics, tag editor, playlists, mini player, MPRIS (2026-12-15) - built, tests and lint pass; not yet looked at in the running app
- Layout ideas from Tauon Music Box (no code or design files taken): playlist tabs on top (drop songs on a tab, Add
  folder / songs, new playlist), queue on the left, the song list in the middle (sortable, resizable, movable columns;
  right-click a header to show / hide columns; lyrics column; middle-click = queue; instant search; right-click menu
  with Edit tags / Edit lyrics / rating), now playing on the right (cover, title, artist, synced and word-by-word
  lyrics), transport / seek / volume at the bottom. The three panes are a SplitView.
- Core (tested without Qt): `music_tags` (TagLib), `song_info` (song-info.json cache), `music_list` (columns, sort,
  search, .lrc lookup), `play_queue` (index based, duplicates allowed), `playback`, `lyrics` (LRC, enhanced
  `<mm:ss.xx>` word times), `lyric_sources` (LRCLIB, lrcmux, lyrics.ovh; order and on/off in Settings > Music),
  `cover_search` (MusicBrainz + Cover Art Archive), `playlists` (playlists.json, atomic save).
- App: `MusicPlayer` (libmpv, gapless, ReplayGain, crossfade setting), `SongListModel`, `PlaylistModel`,
  `LyricsBridge`, `TagEditorBridge`, `MusicCoverProvider`; QML `MusicPage`, `MusicPlaylistTab`,
  `MusicTransportButton`, `TagEditorDialog`, `LyricEditorDialog` (synced: Ctrl+Enter stamps a line, Ctrl+Shift+Enter
  a word; plain mode; shift all times; save to .lrc or tags), `MiniPlayer` (always-on-top window).
- `Mpris.h/.cpp`: MPRIS 2 on the session bus (Linux, only when Qt DBus is found; RANCHA_MPRIS), written from the
  freedesktop.org specification.
- `Main.qml`: the Music section shows MusicPage instead of the card grid.
- Network: only artist, title, album and duration are sent; User-Agent "Rancha".
- Checked: Linux build (0 warnings), core_tests (3006 checks, 0 failed), offscreen run (0 QML errors), qmllint on the
  five new QML files (0 warnings). Not checked: the page by eye, real playback, MPRIS with a real desktop, MinGW build.
- Not done: SMTC (Windows media controls).

### R11 fixes after the first test (2026-12-15)

- Lyrics found online are written into the song's tag at once (only when the tag has none) and into the
  lyrics cache, so they are still there after changing songs.
- Queue: only songs the user adds show in the Queue pane; when it is empty, playback goes on from the
  current list (in order, or random with shuffle) without filling the queue.
- The blurred cover background is removed, with its setting.
- Column headers: a 14 px grip on each divider with the resize cursor.
- The big cover follows the right pane's size.
- Header right-click menu: "Edit…" opens `MusicLayoutDialog` (row height 24–96 px with presets, cover in
  each row, striped rows, reset). New settings `musicRowHeight` (34) and `musicRowStripes` (true), with tests.
- Seek bar: the player position is not applied while the bar is held, nor for a short time after a seek.
- Lyric editor: three modes (plain, synced by line, synced word by word) with `LyricModeButton`.
- Lyric search order like Tauon: plain words found early are held while LRCLIB/lrcmux are asked for synced ones; lyrics found online replace the tag. Hand edits ask: .lrc file or tags.
- Per-song sync nudge (±0.1 s, not saved, reset on each song). Header grips resize only while held. Wider pane handles with resize cursor; lyric text grows with the right pane.
- Lyric text size in Settings > Music (small/medium/large, `musicLyricSize`), follows the right pane between a floor and a cap; sliders button in the lyric bar opens Settings on the Music tab. With lyrics open the cover shrinks beside the song name and the sync nudge sits in the lyric bar, so lyrics get most of the pane.
- Checked: Linux build, core_tests (3010 checks, 0 failed). Not checked: the page by eye and real playback.

### R11 second round (2026-12-15)

- Lyric view: the current line is no longer scaled up (it overflowed its box at medium/large); fixed sizes 13/15/17 px like the rest of the text, one step smaller in a narrow pane.
- Interface size (`uiScale`, 80-140 %) now applies to the whole app, lyrics included, as `QT_SCALE_FACTOR` read in `main.cpp` before start (applies on the next start; a user-set QT_SCALE_FACTOR wins; unset again for games).
- Queue pane: hide/show button left of the list title (`musicShowQueue`, saved); queue rows show the song cover (note icon when none).
- Lyrics hidden: cover, title and artist sit lower in the right pane.
- Checked: Linux build, core_tests (3013 checks, 0 failed). Not checked: the page by eye, the scale on a real start.

### R11 third round (2026-12-15)

- Queue right-click menu anywhere in the pane (empty part too); the queue's own items sit at the end, a little apart, also on a song row: Use the queue, Shuffle, Repeat this song, Repeat the list, Stop after this song, Clear, Hide.
- "Stop after this song" (`MusicPlayer.stopAfterCurrent`, not saved): no gapless preload, playback stops at the song's end and the flag clears; Next by hand also clears it.
- Queue rows can be dragged up or down to move them (the landing row is outlined).
- Lyrics are a new `LyricView.qml` with soft fading top/bottom edges (MultiEffect mask); full-screen lyrics `LyricShowcase.qml` (big cover + lyrics, Esc closes).
- The lyric bar keeps only the sync nudge, a full-screen button and a menu button; mode (plain/line/word), text size, search, edit, sync reset and Music settings moved to the lyric right-click menu.
- Interface size: a "Restart now to apply" button shows when the size differs from the one the app started with (`SettingsBridge.restartApp`, AppImage aware). The size still applies on start, not live.
- Pane widths and column widths are remembered; lyrics on and medium size are only first-start defaults.
- Checked: Linux build, core_tests (3013 checks, 0 failed), qmllint on the two new files (0 errors), offscreen start with no QML warnings. Not checked: the page by eye, real playback, the restart button.

### R11 fourth round (2026-12-15)

- Lyric menu texts shortened so they are not cut off: "Search the lyric sources again" is now "Find lyrics", "Edit the lyrics…" is now "Edit lyrics…".
- The three lyric kind buttons (plain / by line / word by word, `LyricModeButton`) are back in the lyric bar, shown when lyrics are found; a kind the lyrics lack is shown unavailable. The same choices stay in the right-click menu.
- Full-screen lyrics (`LyricShowcase.qml`): the cover column no longer fills the width (fillWidth false, about a third of the width, capped by the height), and the lyrics get the rest (at least 240 px).
- Queue menu: "Use the queue" lost its dim hint text and is a plain check row like Shuffle and Repeat.
- VERIFIED: build rc=0, core_tests 3013 checks, 0 failed. NOT VERIFIED: the screen by eye (full-screen lyrics layout, button row, menu widths).

### R11 fifth round (2026-12-15)

- Lyrics column: a song counts as having lyrics when a `.lrc` sits next to it, when its tags hold lyrics (now read once with the other tags and kept in the song info cache as `lyrics: 1 or 2`), or when the app saved found lyrics for it. The cache file gains `lyricTags: true`; an older cache is read again once.
- Cover search (tag editor): with a title it searches MusicBrainz recordings by the typed title and artist (the album tag no longer matters) and shows one picture per album (release group cover), up to 24; only an album falls back to the album search. Message: "No cover found for this title and artist."
- Menus (`RMenu.qml`): the width follows the widest visible row (210 to 460 px), so "Add to queue" with its "Middle click" hint is not cut off.
- Full-screen lyrics: seek bar with times, shuffle / previous / play-pause / next at the bottom, and a small quiet sync pill (minus / offset / plus, 0.1 s steps, click the offset to reset) that brightens under the pointer.
- VERIFIED: build rc=0, core_tests 3022 checks, 0 failed, qmllint no errors on LyricShowcase.qml and RMenu.qml. NOT VERIFIED: the screen by eye, and a real MusicBrainz search.

- Music (R11, round 7): Library tab has a right-click menu; playlist and Library menus have Rescan folder (marks gone files, opens the import preview for the songs' folders) and Rescan tags (reads tags and lyrics again); lyrics under ID3 USLT with a description, UNSYNCEDLYRICS and SYNCEDLYRICS are read; the song info cache from before this is read again once (lyricTags 2); songs changed on disk are read again when the window or the music page comes back.
- Music (R11, round 8): no Library tab (songs live in playlists the user makes, as on the other pages); Add folder / Add songs / dropped files go into the open playlist (a new one named after the folder when none is open), songs already in the library too, and music imports never land in a folder open on another page; the instrumental-break dots are now a capsule that fills with a moving wave.
- R11 round 9: watch folders (Settings > Music, on by default): new songs in the folders of a playlist join that playlist (1.5 s settle, files still being copied wait); watching is redone when playlists or settings change. Not verified by hand.
- R11 round 9b: folder-watch rules moved to core (rancha/folder_watch.h, tested); songs gone from a watched folder are marked missing; songs added to a playlist by drag or Add to playlist re-watch their folders. Not verified by hand.

## Window: move by hand on Windows, smooth maximize / restore (2026-12-17) - written; NOT compiled or run (no Qt here), owner to check on Windows
- `DragArea.qml` is now a `MouseArea`. On Windows the window is moved by hand from the global mouse position (moves of under 5 px count as a click, so double-click still works); on Linux it still calls `startSystemMove()` after the same small threshold. Nothing moves while maximized or full screen.
- `Main.qml`: `toggleMaximized()` (used by the double-click on the bar and by the window button, `WindowControls.qml`) grows the window to the free part of the screen over `ThemeBridge.medMs` and then calls `showMaximized()`; restoring starts from the full-screen size and shrinks to the saved place. With motion off it is instant.
- To check: dragging the top bar / brand row on Windows; double-click maximizes and restores smoothly; the middle button too; no flicker at the end of the animation; a taskbar at the top or left (the animation target assumes the screen's top-left corner is free).

## Reader: page curl instead of the rigid swing (2026-12-17) - step 1 of 2 written; NOT compiled or run (no Qt here), owner to check on Windows
- New `app/shaders/pagecurl.frag` (built by `qt_add_shaders` into `qrc:/shaders/pagecurl.frag.qsb`; `ShaderTools` added to `find_package`): the leaf is rolled around a cylinder that moves with the held corner (length kept, the back of the leaf lies down face up on the other side, roll lighting, soft shadow on the revealed page and around the back). The geometry was checked with a numpy copy of the same maths (sample frames looked right); GLSL and QML themselves are not compiled.
- `ReaderView.qml`: the `Rotation` leaf and the black overlay are gone; `flipOverlay.t` (0..1) drives the shader, the held corner is the outer bottom corner on a short arc (starts lifted at ~26 degrees, ends level). 650 ms InOutSine (380 ms when motion is "subtle"). The same animation is used by click, arrows, Next/Back and the buttons (all go through `turnTo`). The leftover `console.log("DEBUG flip ...")` was removed.
- Build needs Qt's shader tool (`qsb`, module Qt Shader Tools). Official Windows Qt / aqt installs normally have it; Linux: Arch `qt6-shadertools`, Fedora `qt6-qtshadertools-devel`. CI (`install-qt-action`) should have it; if the Linux CI job fails on `ShaderTools`, add the module there. README is not touched.
- Step 2 (not done): grab any corner with the mouse and drag (hover peek, release decides, flick), single-page layout too.

## Top bar and slider polish (2026-12-17) - written; NOT compiled or run here, owner to check on Windows
- Window drag on Windows: the mouse position now comes from `CoreInfo.cursorPos()` (QCursor::pos, new small invokable), not from the position inside the moving window (that lagged and made the window jump); the move starts from where the 5 px threshold was passed, so there is no first-step jump.
- Top bar: 56 px high (was 48) so Add, search and the buttons are lower, away from the top edge; a soft tinted band of its own with a short fade below it (no hard line). The sidebar brand row is 56 px too.
- `RSlider` has `chunky: true` (used by the card-size slider in the top bar): 10 px rounded track, dark where empty, accent where filled, solid accent 20 px knob, like the Electron slider. Other sliders are unchanged.

## Poppins like Electron, ambient light, bolder icons, smoother window drag (2026-12-17) - written; NOT compiled or run here, owner to check on Windows
- Font: the app is back on Poppins (Regular 400 / Medium 500 / Bold 700, the Electron .woff files converted to TTF with the family name "Poppins" for all three, same naming as the Inter files had; `app/assets/fonts/poppins-*.ttf`, `README-Poppins.txt`). This reverses the 2026-12-15 change to Inter on the owner's request ("same fonts and sizes as Electron"). The Inter files are still in the repo and in the resources but no longer loaded; `main.cpp` loads Poppins and the default text is Poppins Medium 15 px like the Electron body. Poppins has no 600: DemiBold draws the Bold file. Sidebar uses the app font again (not Segoe UI Variable), non-active entries Medium, the open one Bold; breadcrumb 16 px (Medium, the open folder Bold), as the Electron `.crumb`.
- Icons: the sidebar's line icons are 24 px with stroke 2.3 (Electron `.nav-icon`), so they are as bold as the designed section icons; view buttons 19 px / 2.3; back and forward arrows 20 px / 2.6; window buttons stroke 2.0-2.1.
- Background: new `AmbientBackground.qml`, a port of the Electron `.ambient` and `.app::before` (elliptical accent glows top left and bottom right, airy: accent-on-white glows top right and bottom left, light in the middle, shade over the lower half) in place of the old two-rectangle gradient, so the top of the page has the light too.
- Window drag: `CoreInfo.moveWindow` moves the window with one `setPosition` call per mouse move (x and y were set separately before, a zig-zag).

### Window drag, second round (2026-12-17) - written; NOT compiled or run here
- `DragArea.qml` now starts the system's own move (`startSystemMove`, from a `MouseArea` after 5 px) on every platform: smoothest and the only way on Wayland. Only on Windows, if 150 ms after the start the mouse had moved but the window had not, it falls back to the by-hand move (`CoreInfo.moveWindow`, one `setPosition` per mouse move) for the rest of the run. Which of the two happens on the owner's PC is not known yet.

### Window drag, third round: a real system caption on Windows (2026-12-17) - written; NOT compiled or run here
- New `app/WindowDrag.{h,cpp}` (Windows only, added to the build only on WIN32; `main.cpp` installs it): a native event filter answers WM_NCHITTEST with HTCAPTION for empty parts of the bars (the `DragArea` items, `objectName: "ranchaDragArea"`) unless an item that takes the left mouse button is there. The system then moves the window itself, like Electron's `-webkit-app-region: drag` (smooth, Aero Snap), and a double-click on the bar (WM_NCLBUTTONDBLCLK) calls `toggleMaximized()` (the animation in Main.qml). Only the top 90 px are looked at; full screen is left alone.
- `DragArea.qml` keeps its MouseArea (system move, then hand move) as the back-up and for Linux.
- To check on Windows: dragging every bar (top bar, sidebar brand row, reader bar, game screen, settings); buttons, search box, slider still work; double-click maximizes with the animation; dragging to the screen top / sides snaps; right-click on an empty part of the bar may show the system menu (to see if it bothers).

## Sounds: no 2.4 s silence at start on Windows (2026-12-17) - compiled and checked by the owner on Windows
- Cause (from Qt's own debug log): before Qt Multimedia opens an output it probes every sample rate / channel count / format on every audio device (about 2000 probes, 2.2-2.4 s on this machine). The Windows backend does the same, so a thread or an earlier start only hid it.
- `SoundBridge`: on Windows the sounds are played with waveOut (winmm), which opens the default output in a few ms, so the first click already has its sound. Volume is done by scaling the samples (0.8); up to 8 sounds at once; finished ones are closed by a 50 ms timer on the audio thread. Linux and macOS keep Qt Multimedia (`QAudioSink`), with the output looked up once on its own thread (`SoundBridge::prefetchOutput`, called from `main.cpp`) and kept until the list of outputs changes.
- `app/CMakeLists.txt` links `winmm` on Windows.

## App icon, release workflow and update check (2026-12-20)
- App icon: the Electron artwork (`build/icon.png` / `icon-256.png`) copied to `app/assets/icons/rancha.png` and `rancha-256.png`; Windows `.ico` in `app/assets/icons/rancha.ico` through `app/rancha.rc.in`; window/taskbar icon set in `main.cpp`; Linux install rules and `packaging/rancha.desktop`; sidebar brand row shows the icon (stays visible when the sidebar is collapsed, only the name hides; the expand button moves to the bottom when collapsed).
- Reader defaults: double page, LTR, fit page, Extra detail off.
- Release workflow `.github/workflows/release.yml` for the Qt app: tag check against `CMakeLists.txt` (project version 2.0.0), tests on Windows and Linux, portable zip + AppImage, GitHub release (normal or pre-release by tag suffix or the `prerelease` input), README download table updated after each release (`scripts/update_readme_release.py`). `docs/RELEASING.md` explains it.
- Update check: `UpdateBridge` + `Settings > About > Updates` (automatic check toggle, Check now, status; red "Update check failed" on errors) and the big `UpdateDialog` popup with the latest GitHub release's version and notes. Checks on start and every 24 hours while open; stable builds ignore pre-releases. Settings: `updateAutoCheck`, `updateLastCheck`.
- Verified locally: build, unit tests (3161 checks), offscreen smoke, screenshots of the update popup (fake API), normal and collapsed sidebar. NOT verified: the GitHub workflow itself (needs a push/tag), Windows icon on a real Windows build, taskbar icon on KDE.
- Release files added (2026-12-20): Windows setup installer `Rancha-<version>-windows-setup.exe` (`packaging/windows/rancha.iss`, Inno Setup on the runner; per-user, no admin) and Arch package `Rancha-<version>-linux-x86_64.pkg.tar.zst` (same bundled libraries as the AppImage under `/opt/rancha`, wrapper `/usr/bin/rancha`, `sudo pacman -U`). Local check of the Arch package: built with a fake AppDir and `pacman -Qip`/`-Qlp` accepted it. NOT verified: the Windows installer build (ISCC run) and the Linux AppImage/Arch steps with real linuxdeploy output.
- Windows dependencies fixed (2026-12-20, beta v2.0.0-beta.1 portable failed with "libz.dll was not found"): `windeployqt` only copies Qt, so rancha.exe's vcpkg DLLs (`libz.dll`, `archive.dll`, `tag.dll`) and the MSVC runtime (`MSVCP140*.dll`, `VCRUNTIME140*.dll`) were missing. The Windows package step now copies `vcpkg_installed`'s `bin\*.dll` and the VS `Microsoft.VC*.CRT` DLLs into the stage before zipping/ISCC, and `scripts/check_windows_deps.ps1` (dumpbin) fails the build if any DLL import of the staged exe/DLLs is missing (system DLLs from System32 and api-ms-win-* are skipped). Not verified on Windows here (needs the next workflow run).
- GitHub Actions faster: CI no longer runs on tags (only branches/PRs), ccache on Linux, cached TagLib 2 build, vcpkg binary cache on Windows, `/MP` + `--parallel` on Windows, test runs themselves are only 1-8 s (the old 11-16 min runs were almost all vcpkg install and compiling).


## Consolidated storage, theme switching, sidebar management (2027-01-01)
- All app data and caches now live under `~/Rancha/.data` (Windows `%USERPROFILE%\Rancha\.data`), with managed media in `~/Rancha/{Music,Video,Reading,Games,Applications,Collections}` and `.trash`. Existing old XDG/AppData folders are migrated once on startup without overwriting conflicts; paths inside top-level JSON files are rewritten. OS integration (AppImage install, launchers, autostart, runtime socket, Qt caches) stays in its system folders. `RANCHA_MANAGED_ROOT` overrides the Rancha folder for tests. Tests: `tests/test_data_paths.cpp`.
- Removed the store filter dropdown from the top bar and library model (tags replaced it).
- File management: items inside user-imported folders now offer only DELETE (moves real files to the 30-day Trash); the imported folder root keeps both DELETE and Remove; manually added items keep both. Music playlists follow the same rule (no Remove from playlist for songs in imported folders). Removing an imported folder root detaches its watch source and manifest. Fixed the protected-target check that rejected deletion targets.
- Theme packs: switching variants of the same pack (Rancha dark/light, or any pack's variants) applies at once; the restart dialog appears only when choosing a different base theme pack for its startup fonts/icons. `ThemeBridge` tracks the pack the app started with.
- Sidebar: right-click on a built-in tab can hide it (and Settings > Manage sidebar shows/hides the five built-in sections, creates and deletes custom collections, and reorders tabs with up/down buttons). All items / Favorites / Recent / Video player / Big Picture / Settings stay fixed. Hidden state is saved as `sidebarHiddenSections` in `settings.json`; order is saved in `library.db` top-level `sort_order`.
