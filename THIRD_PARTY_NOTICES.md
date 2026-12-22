# Third-party notices

Rancha is built on the following open-source software and assets. Each component keeps
its own license; the full license texts are in the corresponding packages, and the
notices shipped with the app (font licenses, artwork credits and the Vulkan runtime
license) are also included beside the program or in its `licenses` folder.

## Libraries and tools

| Component | Used for | License |
| --- | --- | --- |
| Qt 6 (Qt Quick/QML, Qt Quick Controls, Qt Widgets, Qt Gui, Qt Network, Qt Pdf, Qt Shader Tools, Qt OpenGL; optional Qt Multimedia and Qt DBus) | desktop app shell, interface, networking, PDF rendering, sounds, MPRIS media controls | LGPL-3.0 / GPL-3.0 / commercial (Qt open-source modules); Qt is linked dynamically |
| PDFium (inside Qt Pdf) | PDF page rendering | BSD-3-Clause and other permissive licenses (see Qt's PDF module license files) |
| libmpv (mpv) | music and video playback | LGPL-2.1-or-later when built without GPL-only parts (LGPL build; linked dynamically) |
| FFmpeg (inside libmpv) | audio/video decoding and playback | LGPL-2.1-or-later when built without GPL-only parts |
| TagLib 2 | reading music tags and embedded cover art | LGPL-2.1 or MPL-1.1 |
| libarchive | reading .cbr (RAR), .cbz (ZIP) and other archives | BSD-2-Clause |
| zlib | DEFLATE decompression in the ZIP/CBZ reader | zlib License |
| SQLite 3 (bundled 3.54.1 on Windows; system library on Linux) | library database | Public domain |
| nlohmann/json 3.12.0 | JSON settings and metadata | MIT |
| SDL2 (optional) | game controller support in Big Picture | zlib License |
| Vulkan Runtime 1.4.370.0 loader (`vulkan-1.dll`, Windows) | required by `libmpv-2.dll` | MIT and Apache-2.0 (full text: `VulkanRT-License.txt` beside `rancha.exe`) |
| Poppins font (Regular, Medium, Bold) | interface font | SIL Open Font License 1.1 |
| Inter font (Regular, Medium, SemiBold, Bold) | bundled fallback font (not currently the active interface font) | SIL Open Font License 1.1 |

The Windows release bundles the LGPL libmpv build from
[zhongfly/mpv-winbuild](https://github.com/zhongfly/mpv-winbuild) together with the
Khronos Vulkan runtime loader. The Linux packages bundle the libraries from their build
environment; each included library keeps its own license.

## Artwork

- The app icon (Rancha) was created with an AI image tool by the project owner.
- The line icons in `Icon.qml` are drawn as vector paths for Rancha.
- The PNG section icons in `app/assets/icons` (apps, book, game, music, play, video-game)
  come from **Flaticon** (www.flaticon.com), used under Flaticon's free license, which
  requires attribution. Credits collected so far:
  - Game icon by [sonnycandra](https://www.flaticon.com/free-icon/game_10953366)
    (pack "Essential UI") from www.flaticon.com
  - Play/video icon: "UIcons" by
    [Flaticon](https://www.flaticon.com/free-icon-font/play-alt_3914307) (the page names
    Flaticon itself as author)
  - Apps icon: "UIcons" by
    [Flaticon](https://www.flaticon.com/free-icon-font/apps_3917618) (the page names
    Flaticon itself as author)
  - Book icon: link supplied by the project owner; record it here when available.
  - Note: the "video game" file is taken to be one of the supplied game/video icons, and
    the music icon's source is not recorded in the earlier credits (owner to confirm).
  Free-license icons may not be redistributed as a stand-alone icon pack, which is
  another reason to keep the source repository private.
- Console logos (`app/assets/consoles/*.svg`) come from the "Carbon" EmulationStation
  theme by Rookervik / RetroPie
  (<https://github.com/RetroPie/es-theme-carbon>), licensed CC BY-NC-SA 2.0. The used
  logos and trademarks are copyright of their respective owners. See
  `app/assets/consoles/CREDITS.txt`.
- Emulator logos (`app/assets/emulators/*.png`) are the projects' own logos from their
  public source repositories, used only to identify the emulators. The logos and
  emulator names are trademarks of their respective projects; Rancha is not affiliated
  with them. See `app/assets/emulators/CREDITS.txt`.

## Online services

Rancha only contacts the services below when you use the related feature. Each
service's own terms apply.

- **TMDB**: this product uses the TMDB API but is not endorsed or certified by TMDB.
- **AniList, TVmaze, Steam and SteamGridDB**: search results, metadata and pictures are
  fetched on request and belong to their respective owners; these services are not
  affiliated with Rancha.
- **SubDL**: optional online subtitle search and download through the SubDL API v2
  using your own SubDL API key; subtitles belong to their uploaders, and SubDL's
  terms and daily limits apply. Your API key stays on this computer and is only sent
  to SubDL when searching or downloading.
- **OpenSubtitles**: optional online subtitle search and download through the
  OpenSubtitles API; subtitles belong to their uploaders, and OpenSubtitles' terms and
  download limits apply. The optional username and password stay on this computer and
  are only sent to OpenSubtitles when you download a subtitle.
- **MusicBrainz, Cover Art Archive, iTunes Search API, LRCLIB, lrcmux and lyrics.ovh**:
  optional music tag, cover and lyric lookups; the data, artwork and lyrics belong to
  their owners.
- **libretro-thumbnails and the libretro buildbot**: ROM pictures, RetroArch and
  libretro core downloads; downloaded files keep their own licenses.
- **GitHub releases**: emulator, tool and app update downloads; each downloaded program
  keeps its own license.
- **AreWeAntiCheatYet**: anti-cheat compatibility information.
