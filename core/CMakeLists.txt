# The core: everything that does not need Qt (data, scanning, sorting, queues...). Plain C++20, tested without a window.
add_library(rancha_core STATIC
  src/natural_compare.cpp
  src/color.cpp
  src/theme.cpp
  src/theme_packs.cpp
  src/skin.cpp
  src/cover.cpp
  src/library_view.cpp
  src/library_query.cpp
  src/big_picture.cpp
  src/home.cpp
  src/gamepad_math.cpp
  src/file_kinds.cpp
  src/folder_watch.cpp
  src/launch.cpp
  src/emulators.cpp
  src/wine.cpp
  src/launch_wrappers.cpp
  src/system_info.cpp
  src/winetricks.cpp
  src/lyrics.cpp
  src/lyric_sources.cpp
  src/music_tags.cpp
  src/playback.cpp
  src/play_queue.cpp
  src/video_settings.cpp
  src/video_progress.cpp
  src/song_info.cpp
  src/game_stats.cpp
  src/music_list.cpp
  src/cover_search.cpp
  src/tag_lookup.cpp
  src/playlists.cpp
  src/rom_thumbnails.cpp
  src/anticheat.cpp
  src/launch_diagnosis.cpp
  src/gaming_settings.cpp
  src/wine_downloads.cpp
  src/game_imports.cpp
  src/graphics_tools.cpp
  src/emulator_downloads.cpp
  src/retroarch_downloads.cpp
  src/retroarch_systems.cpp
  src/bios.cpp
  src/download_cache.cpp
  src/sound_packs.cpp
  src/steam_library.cpp
  src/game_options.cpp
  src/tool_unpack.cpp
  src/file_identity.cpp
  src/library_files.cpp
  src/folder_scan.cpp
  src/scan_tree.cpp
  src/reorder_math.cpp
  src/cover_store.cpp
  src/sample_library.cpp
  src/stress_library.cpp
  src/database.cpp
  src/data_paths.cpp
  src/settings.cpp
  src/backup.cpp
  src/item_repository.cpp
  src/zip_archive.cpp
  src/rar_archive.cpp
  src/page_source.cpp
  src/reader_math.cpp
  src/pdf_math.cpp
  src/online_art.cpp
  src/metadata.cpp
  src/sha1.cpp
  src/epic_manifest.cpp
  src/auto_covers.cpp
  src/app_update.cpp
)
target_include_directories(rancha_core PUBLIC include)
target_compile_features(rancha_core PUBLIC cxx_std_20)
target_compile_definitions(rancha_core PUBLIC RANCHA_VERSION="${RANCHA_APP_VERSION}")
if(MSVC)
  target_compile_options(rancha_core PRIVATE /W4 /utf-8)
else()
  target_compile_options(rancha_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# zlib (for the hand-rolled ZIP/CBZ reader's "deflate" entries) and libarchive (for RAR/CBR,
# which is far more complex than ZIP and not worth re-implementing). Both are system libraries
# on Linux (Arch: packages "zlib" and "libarchive"); on Windows they are expected to be
# available through vcpkg or a similarly configured toolchain.
find_package(ZLIB REQUIRED)
target_link_libraries(rancha_core PUBLIC ZLIB::ZLIB)
find_package(LibArchive REQUIRED)
target_link_libraries(rancha_core PUBLIC LibArchive::LibArchive)

# TagLib 2 (music tags, embedded lyrics and covers, R11). Arch: package "taglib".
find_package(TagLib 2 CONFIG QUIET)
if(TARGET TagLib::tag)
  target_link_libraries(rancha_core PUBLIC TagLib::tag)
else()
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(TAGLIB QUIET IMPORTED_TARGET taglib>=2)
  endif()
  if(TARGET PkgConfig::TAGLIB)
    target_link_libraries(rancha_core PUBLIC PkgConfig::TAGLIB)
  else()
    message(FATAL_ERROR "Rancha needs TagLib 2 (Arch: pacman -S taglib; Windows: vcpkg install taglib:x64-windows; "
                        "older Ubuntu ships only TagLib 1, build TagLib 2 from source as .github/workflows/qt-ci.yml does)")
  endif()
endif()

# SQLite (public domain). Linux uses the system library when it is installed (Arch: package "sqlite").
# Otherwise (Windows, or RANCHA_BUNDLED_SQLITE=ON) the amalgamation in third_party/sqlite is compiled in.
option(RANCHA_BUNDLED_SQLITE "Always build the SQLite copy in third_party/sqlite" OFF)
if(NOT RANCHA_BUNDLED_SQLITE)
  find_package(SQLite3 QUIET)
endif()
if(SQLite3_FOUND)
  message(STATUS "Rancha: system SQLite ${SQLite3_VERSION}")
  # CMake 4.1+ names the target SQLite3::SQLite3 (the old name is deprecated); older CMake only has SQLite::SQLite3.
  if(TARGET SQLite3::SQLite3)
    target_link_libraries(rancha_core PUBLIC SQLite3::SQLite3)
  else()
    target_link_libraries(rancha_core PUBLIC SQLite::SQLite3)
  endif()
else()
  message(STATUS "Rancha: bundled SQLite (third_party/sqlite)")
  enable_language(C)  # the project is C++ only; sqlite3.c is C
  set(RANCHA_SQLITE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/sqlite)
  add_library(rancha_sqlite STATIC ${RANCHA_SQLITE_DIR}/sqlite3.c)
  target_include_directories(rancha_sqlite PUBLIC ${RANCHA_SQLITE_DIR})
  # Same behaviour as the system library and node:sqlite: default options, threads on.
  # (SQLite warns that SQLITE_OMIT_* options may not work with the amalgamation, so none are used.)
  target_compile_definitions(rancha_sqlite PRIVATE SQLITE_THREADSAFE=1)
  find_package(Threads REQUIRED)
  target_link_libraries(rancha_sqlite PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
  target_link_libraries(rancha_core PUBLIC rancha_sqlite)
endif()

# nlohmann/json 3.12.0 (MIT), one header, used for settings.json and the "meta" column.
target_include_directories(rancha_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/nlohmann/include)

# Windows: SHGetKnownFolderPath (shell32) and CoTaskMemFree (ole32) for the data folder.
if(WIN32)
  target_link_libraries(rancha_core PRIVATE shell32 ole32)
endif()
