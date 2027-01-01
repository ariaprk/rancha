# The Qt Quick application. Needs Qt 6.8 or newer (modules: Quick, Quick Controls and Pdf).
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Quick QuickControls2 Pdf Network ShaderTools Widgets OpenGL)
# Qt6::GuiPrivate (main.cpp's input smoke test uses qpa headers): up to Qt 6.9 the Qt6Gui package
# defines it itself; newer Qt versions ship it as a separate "GuiPrivate" package.
if(NOT TARGET Qt6::GuiPrivate)
  find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(rancha
  main.cpp
  ClickFocusFilter.h
  CoreInfo.h
  CoreInfo.cpp
  ThemeBridge.h
  ThemeBridge.cpp
  SettingsAccess.h
  SettingsAccess.cpp
  SettingsBridge.h
  SettingsBridge.cpp
  Autostart.h
  Autostart.cpp
  TrayBridge.h
  TrayBridge.cpp
  NotificationCover.h
  NotificationCover.cpp
  GamingAccess.h
  GamingAccess.cpp
  GamingBridge.h
  GamingBridge.cpp
  ToolDownloadsBridge.h
  ToolDownloadsBridge.cpp
  GraphicsToolsBridge.h
  GraphicsToolsBridge.cpp
  DownloadCacheBridge.h
  DownloadCacheBridge.cpp
  EmulatorDownloadsBridge.h
  EmulatorDownloadsBridge.cpp
  RetroArchDownloadsBridge.h
  RanchaCores.h
  RetroArchDownloadsBridge.cpp
  BackupBridge.h
  BackupBridge.cpp
  LibraryModel.h
  LibraryModel.cpp
  LibraryActions.cpp
  LibraryFileOps.cpp
  FolderImport.h
  FolderImport.cpp
  SteamImport.h
  GameRunner.h
  SteamImport.cpp
  BiosFolders.cpp
  GameRunner.cpp
  ReaderAccess.h
  ReaderAccess.cpp
  ReaderBridge.h
  ReaderBridge.cpp
  PageImageProvider.h
  PageImageProvider.cpp
  GamepadWatcher.h
  GamepadWatcher.cpp
  SoundBridge.h
  SoundBridge.cpp
  OnlineArtBridge.h
  OnlineArtBridge.cpp
  MetadataBridge.h
  MetadataBridge.cpp
  AntiCheatBridge.h
  AntiCheatBridge.cpp
  RomThumbBridge.h
  RomThumbBridge.cpp
  AutoCoverProvider.h
  AutoCoverProvider.cpp
  MusicPlayer.h
  MusicPlayer.cpp
  VideoPlayer.h
  VideoPlayer.cpp
  VideoPreview.h
  VideoPreview.cpp
  VideoSurface.h
  VideoSurface.cpp
  SubtitleBridge.h
  SubtitleBridge.cpp
  MusicCoverProvider.h
  MusicCoverProvider.cpp
  SongListModel.h
  SongListModel.cpp
  LyricsBridge.h
  LyricsBridge.cpp
  TagEditorBridge.h
  TagEditorBridge.cpp
  PlaylistModel.h
  PlaylistModel.cpp
  UpdateBridge.cpp
  UninstallBridge.h
  UninstallBridge.cpp
  AppInstall.h
  AppInstall.cpp
  SingleInstance.h
  SingleInstance.cpp
  GameStoresBridge.h
  GameStoresBridge.cpp
  EpicInstaller.h
  EpicInstaller.cpp
  StoreBridge.h
  StoreBridge.cpp
  RanchaIconProvider.h
  RanchaIconProvider.cpp
  ExeIconProvider.h
  ExeIconProvider.cpp
)

set_source_files_properties(qml/SmoothScroll.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(rancha
  URI Rancha
  VERSION 1.0
  QML_FILES
    qml/Main.qml
    qml/CoverCard.qml
    qml/Chip.qml
    qml/DragArea.qml
    qml/ResizeEdges.qml
    qml/WindowControls.qml
    qml/Icon.qml
    qml/SectionIcon.qml
    qml/Sidebar.qml
    qml/TopBar.qml
    qml/ViewSwitcher.qml
    qml/HomePage.qml
    qml/SettingsPanel.qml
    qml/ContentTypeDialog.qml
    qml/FolderImportDialog.qml
    qml/SteamImportDialog.qml
    qml/StoreImportDialog.qml
    qml/CropDialog.qml
    qml/ItemEditorDialog.qml
    qml/MoveDialog.qml
    qml/ShortcutDialog.qml
    qml/HiddenGamesDialog.qml
    qml/DeleteDialog.qml
    qml/FileRenameDialog.qml
    qml/RestartThemeDialog.qml
    qml/BulkTagDialog.qml
    qml/FolderTagsDialog.qml
    qml/GroupTagDialog.qml
    qml/ItemMenu.qml
    qml/RMenu.qml
    qml/SurfaceGloss.qml
    qml/AeroGloss.qml
    qml/AeroIconBadge.qml
    qml/AeroTitleBar.qml
    qml/AeroFrame.qml
    qml/GlassBlur.qml
    qml/RProgressBar.qml
    qml/RMenuItem.qml
    qml/RMenuSeparator.qml
    qml/GameScreen.qml
    qml/ReaderView.qml
    qml/AmbientBackground.qml
    qml/StartupSplash.qml
    qml/SplashProgressBar.qml
    qml/RanchaIcon.qml
    qml/RanchaLineTrace.qml
    qml/BigPicture.qml
    qml/BpCover.qml
    qml/OnlineArtDialog.qml
    qml/MetadataFetchDialog.qml
    qml/MetadataAutoFetch.qml
    qml/RButton.qml
    qml/RCheckBox.qml
    qml/RRadioButton.qml
    qml/RComboBox.qml
    qml/RSlider.qml
    qml/RSwitch.qml
    qml/RTextField.qml
    qml/RScrollBar.qml
    qml/RScrollView.qml
    qml/SmoothScroll.qml
    qml/SmoothWheel.qml
    qml/RToolTip.qml
    qml/OptionLabel.qml
    qml/SettingsCard.qml
    qml/ToggleRow.qml
    qml/WineOptionsEditor.qml
    qml/LaunchFixList.qml
    qml/ConsoleLogo.qml
    qml/EmulatorLogo.qml
    qml/GameStartEditor.qml
    qml/GameSettings.qml
    qml/LinuxGamingSettings.qml
    qml/ControllerSettings.qml
    qml/ToolDownloads.qml
    qml/GraphicsTools.qml
    qml/EmulatorDownloads.qml
    qml/TagEditorDialog.qml
    qml/MusicPage.qml
    qml/MusicLibraryView.qml
    qml/VideoPlayerScreen.qml
    qml/MusicLayoutDialog.qml
    qml/MusicPlaylistTab.qml
    qml/MusicTransportButton.qml
    qml/LyricModeButton.qml
    qml/LyricKindIcon.qml
    qml/LyricGapDots.qml
    qml/LyricEditorDialog.qml
    qml/LyricView.qml
    qml/LyricShowcase.qml
    qml/MiniPlayer.qml
    qml/UpdateDialog.qml
    qml/StorePage.qml
    qml/GameStoresSettings.qml
  RESOURCES
    assets/fonts/inter-400.ttf
    assets/fonts/inter-500.ttf
    assets/fonts/inter-600.ttf
    assets/fonts/inter-700.ttf
    assets/fonts/poppins-400.ttf
    assets/fonts/poppins-500.ttf
    assets/fonts/poppins-700.ttf
    assets/icons/apps.png
    assets/icons/book.png
    assets/icons/game.png
    assets/icons/icon-atlas.png
    assets/icons/music.png
    assets/icons/play.png
    assets/icons/video-game.png
    assets/icons/rancha.png
    assets/icons/rancha-small.png
    assets/icons/rancha-256.png
    assets/icons/rancha-trace-girl.png
    assets/icons/rancha-trace-gamepad.png
    assets/icons/rancha-trace-book.png
    assets/consoles/32x.svg
    assets/consoles/3do.svg
    assets/consoles/amiga.svg
    assets/consoles/amstradcpc.svg
    assets/consoles/arcade.svg
    assets/consoles/atari2600.svg
    assets/consoles/atari5200.svg
    assets/consoles/atari7800.svg
    assets/consoles/atari800.svg
    assets/consoles/atarist.svg
    assets/consoles/c64.svg
    assets/consoles/coleco.svg
    assets/consoles/dreamcast.svg
    assets/consoles/gamecube.svg
    assets/consoles/gamegear.svg
    assets/consoles/gb.svg
    assets/consoles/gba.svg
    assets/consoles/gbc.svg
    assets/consoles/genesis.svg
    assets/consoles/intellivision.svg
    assets/consoles/jaguar.svg
    assets/consoles/lynx.svg
    assets/consoles/n64.svg
    assets/consoles/nds.svg
    assets/consoles/neogeocd.svg
    assets/consoles/nes.svg
    assets/consoles/ngp.svg
    assets/consoles/odyssey2.svg
    assets/consoles/pce.svg
    assets/consoles/pcecd.svg
    assets/consoles/pcfx.svg
    assets/consoles/ps2.svg
    assets/consoles/psp.svg
    assets/consoles/psx.svg
    assets/consoles/saturn.svg
    assets/consoles/segacd.svg
    assets/consoles/sg1000.svg
    assets/consoles/sms.svg
    assets/consoles/snes.svg
    assets/consoles/vectrex.svg
    assets/consoles/virtualboy.svg
    assets/consoles/wii.svg
    assets/consoles/wonderswan.svg
    assets/consoles/x68000.svg
    assets/consoles/zxspectrum.svg
    assets/emulators/azahar.png
    assets/emulators/cemu.png
    assets/emulators/dolphin.png
    assets/emulators/duckstation.png
    assets/emulators/flycast.png
    assets/emulators/melonds.png
    assets/emulators/mgba.png
    assets/emulators/pcsx2.png
    assets/emulators/ppsspp.png
    assets/emulators/retroarch.png
    assets/emulators/rpcs3.png
    assets/emulators/ryujinx.png
    assets/emulators/vita3k.png
    assets/emulators/xemu.png
    assets/emulators/CREDITS.txt
)

if(WIN32)
  # winmm: the sounds (waveOut, see SoundBridge.cpp); runtimeobject: Windows Runtime (toast notifications with a picture);
  # ole32/uuid: the Start Menu shortcut (IShellLink) created on first launch; dwmapi: mute the system maximize transition.
  target_link_libraries(rancha PRIVATE shell32 winmm runtimeobject ole32 uuid dwmapi)

  # Tiny standalone helper that swaps the staged update folder after Rancha exits (no Qt, static CRT).
  add_executable(rancha_updater rancha_updater.cpp ${CMAKE_SOURCE_DIR}/core/src/app_update.cpp)
  target_include_directories(rancha_updater PRIVATE ${CMAKE_SOURCE_DIR}/core/include)
  target_compile_features(rancha_updater PRIVATE cxx_std_20)
  set_target_properties(rancha_updater PROPERTIES WIN32_EXECUTABLE TRUE OUTPUT_NAME "rancha-updater")
  target_link_libraries(rancha_updater PRIVATE shell32 user32)
  if(MSVC)
    target_compile_options(rancha_updater PRIVATE /utf-8)
    set_property(TARGET rancha_updater PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
  endif()
endif()
target_link_libraries(rancha PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Pdf Qt6::Network Qt6::GuiPrivate Qt6::Widgets Qt6::OpenGL rancha_core)

# Dev builds only: with -DRANCHA_DEV_THEME_LOADING=ON, the RANCHA_DEV_THEMES environment variable can point at a
# folder of theme packs (for example rancha-store/themes) that is loaded from the working tree, without a release.
option(RANCHA_DEV_THEME_LOADING "Dev builds: load theme packs from the folder in the RANCHA_DEV_THEMES variable" OFF)
if(RANCHA_DEV_THEME_LOADING)
  target_compile_definitions(rancha PRIVATE RANCHA_DEV_THEMES_ENABLED=1)
  message(STATUS "Rancha: dev theme loading is on (RANCHA_DEV_THEMES folder)")
endif()

# SDL2 for the game controller (zlib license). Optional: without it Big Picture still works with
# the keyboard and the mouse, and GamepadWatcher reports `available: false`.
option(RANCHA_WITH_GAMEPAD "Build the game controller support (needs SDL2)" ON)
if(RANCHA_WITH_GAMEPAD)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 QUIET IMPORTED_TARGET sdl2)
  endif()
  if(TARGET PkgConfig::SDL2)
    target_link_libraries(rancha PRIVATE PkgConfig::SDL2)
    target_compile_definitions(rancha PRIVATE RANCHA_HAVE_SDL2=1)
    message(STATUS "Rancha: game controller support with SDL2 (pkg-config)")
  else()
    find_package(SDL2 CONFIG QUIET)
    if(TARGET SDL2::SDL2)
      target_link_libraries(rancha PRIVATE SDL2::SDL2)
      target_compile_definitions(rancha PRIVATE RANCHA_HAVE_SDL2=1)
      message(STATUS "Rancha: game controller support with SDL2 (CMake package)")
    elseif(TARGET SDL2::SDL2-static)
      target_link_libraries(rancha PRIVATE SDL2::SDL2-static)
      target_compile_definitions(rancha PRIVATE RANCHA_HAVE_SDL2=1)
      message(STATUS "Rancha: game controller support with SDL2 (static CMake package)")
    else()
      message(STATUS "Rancha: SDL2 not found; the game controller is disabled (keyboard and mouse still work)")
    endif()
  endif()
endif()

# libmpv for the music and video players (LGPL when mpv is built without its GPL-only parts, linked dynamically).
# Optional: without it the music page still opens, VideoPlayer reports `available: false`, and video files open in the system player.
option(RANCHA_WITH_MPV "Build the music player (needs libmpv)" ON)
set(RANCHA_MPV_DIR "${CMAKE_SOURCE_DIR}/.devtools/mpv" CACHE PATH "Windows only: folder with libmpv (include/mpv, mpv.lib, libmpv-2.dll)")
if(RANCHA_WITH_MPV)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(MPV QUIET IMPORTED_TARGET mpv)
  endif()
  if(TARGET PkgConfig::MPV)
    target_link_libraries(rancha PRIVATE PkgConfig::MPV)
    target_compile_definitions(rancha PRIVATE RANCHA_HAVE_MPV=1)
    message(STATUS "Rancha: music player with libmpv ${MPV_VERSION}")
  elseif(WIN32 AND EXISTS "${RANCHA_MPV_DIR}/mpv.lib" AND EXISTS "${RANCHA_MPV_DIR}/include/mpv/client.h")
    # Windows has no pkg-config: use a libmpv dev folder (include/mpv/, mpv.lib made from libmpv-2.dll, and the DLL
    # itself, which is copied next to rancha.exe). Default place: .devtools/mpv (git-ignored); change it with
    # -DRANCHA_MPV_DIR=...
    target_include_directories(rancha PRIVATE "${RANCHA_MPV_DIR}/include")
    target_link_libraries(rancha PRIVATE "${RANCHA_MPV_DIR}/mpv.lib")
    target_compile_definitions(rancha PRIVATE RANCHA_HAVE_MPV=1)
    # libmpv-2.dll imports vulkan-1.dll; scripts/setup_windows_mpv.ps1 puts the Khronos loader there too.
    add_custom_command(TARGET rancha POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${RANCHA_MPV_DIR}/libmpv-2.dll" "$<TARGET_FILE_DIR:rancha>")
    if(EXISTS "${RANCHA_MPV_DIR}/vulkan-1.dll")
      add_custom_command(TARGET rancha POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${RANCHA_MPV_DIR}/vulkan-1.dll" "$<TARGET_FILE_DIR:rancha>")
    endif()
    if(EXISTS "${RANCHA_MPV_DIR}/VulkanRT-License.txt")
      add_custom_command(TARGET rancha POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${RANCHA_MPV_DIR}/VulkanRT-License.txt" "$<TARGET_FILE_DIR:rancha>")
    endif()
    message(STATUS "Rancha: music player with libmpv from ${RANCHA_MPV_DIR}")
  else()
    message(STATUS "Rancha: libmpv not found; the music player is disabled")
  endif()
endif()

# The app's sounds. Rancha's own sound pack (app/sounds/marimba, made by app/sounds/make_marimba.py)
# is in the resources as :/sounds/marimba/. Qt Multimedia plays them; optional: without it the app is
# silent and SoundBridge reports `available: false`.
set(RANCHA_SOUND_IDS tap toggle_on toggle_off open close pop lift drop whoosh delete success notify error page
    bp_move bp_row bp_edge bp_select bp_back bp_launch bp_enter bp_exit queue_add queue_move)
set(RANCHA_SOUND_FILES sounds/marimba/pack.json sounds/marimba/preview.wav)
foreach(sound IN LISTS RANCHA_SOUND_IDS)
  list(APPEND RANCHA_SOUND_FILES sounds/marimba/${sound}.wav)
endforeach()
qt_add_resources(rancha "rancha_sounds" PREFIX "/" FILES ${RANCHA_SOUND_FILES})

# Rancha's own theme pack (app/themes/rancha): the Dark and Light looks and their Store previews, in the
# resources as :/themes/rancha/. ThemeBridge always finds it; the Store lists it too.
set(RANCHA_THEME_FILES
    themes/rancha/pack.json
    themes/rancha/preview-dark.png
    themes/rancha/preview-light.png)
qt_add_resources(rancha "rancha_themes" PREFIX "/" FILES ${RANCHA_THEME_FILES})

# The page curl of the reader (shaders/pagecurl.frag) is compiled by Qt's shader tool (qsb) at build time and ends up
# in the program as qrc:/shaders/pagecurl.frag.qsb.
qt_add_shaders(rancha "rancha_shaders"
  PREFIX "/shaders"
  BASE "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
  FILES shaders/pagecurl.frag)

option(RANCHA_WITH_SOUND "Build the app's sounds (needs Qt Multimedia)" ON)
if(RANCHA_WITH_SOUND)
  find_package(Qt6 QUIET COMPONENTS Multimedia)
  if(TARGET Qt6::Multimedia)
    target_link_libraries(rancha PRIVATE Qt6::Multimedia)
    target_compile_definitions(rancha PRIVATE RANCHA_HAVE_MULTIMEDIA=1)
    message(STATUS "Rancha: sounds with Qt Multimedia")
  else()
    message(STATUS "Rancha: Qt Multimedia not found; the app has no sounds")
  endif()
endif()

# On Windows this is a window program (no black console box); on macOS a plain program, not a bundle.
set_target_properties(rancha PROPERTIES WIN32_EXECUTABLE TRUE MACOSX_BUNDLE FALSE)
if(WIN32)
  # The .exe icon (rancha.rc generated with the absolute path of assets/icons/rancha.ico).
  configure_file(rancha.rc.in ${CMAKE_CURRENT_BINARY_DIR}/rancha.rc @ONLY)
  # the title bars as a system caption (smooth window moves, Aero Snap)
  target_sources(rancha PRIVATE WindowDrag.h WindowDrag.cpp ${CMAKE_CURRENT_BINARY_DIR}/rancha.rc)
endif()

# MPRIS 2 (R11): media keys and the desktop's media controls on Linux, over Qt DBus. Optional.
if(UNIX AND NOT APPLE)
  find_package(Qt6 QUIET COMPONENTS DBus)
  if(TARGET Qt6::DBus)
    target_sources(rancha PRIVATE Mpris.h Mpris.cpp)
    target_link_libraries(rancha PRIVATE Qt6::DBus)
    target_compile_definitions(rancha PRIVATE RANCHA_MPRIS=1)
    message(STATUS "Rancha: MPRIS media controls on")
  else()
    message(STATUS "Rancha: Qt DBus not found; no MPRIS media controls")
  endif()
endif()

# Install rules (Linux packaging, AppImage; the release workflow packages the build output directly).
include(GNUInstallDirs)
install(TARGETS rancha RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
  install(FILES ${CMAKE_SOURCE_DIR}/packaging/rancha.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/rancha-small.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/1024x1024/apps RENAME rancha.png)
  install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/rancha-256.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps RENAME rancha.png)
endif()
