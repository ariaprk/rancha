add_executable(core_tests main.cpp test_folder_watch.cpp test_natural_compare.cpp test_color_theme.cpp test_library_view.cpp test_library_query.cpp test_big_picture.cpp test_home.cpp test_gamepad_math.cpp test_nav_history.cpp test_selection.cpp test_crop_math.cpp test_file_kinds.cpp test_launch.cpp test_emulators.cpp test_wine.cpp test_launch_wrappers.cpp test_anticheat.cpp test_rom_thumbnails.cpp test_system_info.cpp test_launch_diagnosis.cpp test_winetricks.cpp test_lyrics.cpp test_lyric_sources.cpp test_music_tags.cpp test_playback.cpp test_play_queue.cpp test_song_info.cpp test_music_list.cpp test_cover_search.cpp test_tag_lookup.cpp test_playlists.cpp test_gaming_settings.cpp test_wine_downloads.cpp test_emulator_downloads.cpp test_retroarch_downloads.cpp test_retroarch_systems.cpp test_bios.cpp test_sound_packs.cpp test_theme_packs.cpp test_download_cache.cpp test_steam_library.cpp test_game_options.cpp test_tool_unpack.cpp test_folder_scan.cpp test_reorder_cover.cpp test_database.cpp test_data_paths.cpp test_settings.cpp test_item_repository.cpp test_backup.cpp test_reader_math.cpp test_pdf_math.cpp test_zip_archive.cpp test_rar_archive.cpp test_page_source.cpp test_online_art.cpp test_metadata.cpp test_graphics_tools.cpp test_game_imports.cpp test_video.cpp test_epic_manifest.cpp test_app_update.cpp)
target_link_libraries(core_tests PRIVATE rancha_core)
# MSVC: read sources as UTF-8 and keep "★"-style literals as UTF-8 bytes (like rancha_core).
if(MSVC)
  target_compile_options(core_tests PRIVATE /utf-8)
endif()
# Archive/page-source tests read small fixture files (fixtures/*.zip, *.rar) instead of building
# them at test time, so this directory's path is baked in as a macro.
target_compile_definitions(core_tests PRIVATE
  RANCHA_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  RANCHA_PROJECT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME core_tests COMMAND core_tests)

# ReaderBridge is the Qt layer between the library and the reader (QImage, QPdfDocument), so its
# tests need Qt and are only built together with the app. They open real folders, archives and a
# PDF written at test time, and check progress/direction/chapter conversion through fake hooks.
if(RANCHA_BUILD_APP)
  find_package(Qt6 6.8 QUIET COMPONENTS Gui Pdf Qml)
  if(TARGET Qt6::Gui AND TARGET Qt6::Pdf AND TARGET Qt6::Qml)
    add_executable(reader_bridge_tests
      test_reader_bridge.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/ReaderBridge.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/ReaderBridge.h
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/ReaderAccess.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/ReaderAccess.h
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/SettingsAccess.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/SettingsAccess.h
    )
    target_include_directories(reader_bridge_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../app)
    target_link_libraries(reader_bridge_tests PRIVATE rancha_core Qt6::Gui Qt6::Pdf Qt6::Qml)
    target_compile_definitions(reader_bridge_tests PRIVATE RANCHA_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    set_target_properties(reader_bridge_tests PROPERTIES AUTOMOC ON)
    add_test(NAME reader_bridge_tests COMMAND reader_bridge_tests)
    set_tests_properties(reader_bridge_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()

# UpdateBridge download/install tests against a local HTTP server (no internet). Linux only:
# the test drives the AppImage update path and its ELF validation.
if(RANCHA_BUILD_APP AND UNIX AND NOT APPLE)
  find_package(Qt6 6.8 QUIET COMPONENTS Core Gui Network Widgets Qml)
  if(TARGET Qt6::Network AND TARGET Qt6::Widgets AND TARGET Qt6::Qml)
    add_executable(update_bridge_tests
      test_update_bridge.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/UpdateBridge.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/UpdateBridge.h
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/AppInstall.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/Autostart.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/SettingsAccess.cpp
      ${CMAKE_CURRENT_SOURCE_DIR}/../app/SettingsAccess.h
    )
    target_include_directories(update_bridge_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../app)
    target_link_libraries(update_bridge_tests PRIVATE
      rancha_core Qt6::Core Qt6::Gui Qt6::Network Qt6::Widgets Qt6::Qml)
    target_compile_definitions(update_bridge_tests PRIVATE
      RANCHA_PROJECT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    set_target_properties(update_bridge_tests PROPERTIES AUTOMOC ON)
    add_test(NAME update_bridge_tests COMMAND update_bridge_tests)
  endif()
endif()
