cmake_minimum_required(VERSION 3.21)
project(RanchaQt VERSION 2.1.0 LANGUAGES CXX)
# The version the app shows and checks against GitHub. Release workflow builds from a tag pass e.g.
# -DRANCHA_APP_VERSION=2.0.0-beta.1 (project version stays the numeric base, 2.0.0).
set(RANCHA_APP_VERSION "${PROJECT_VERSION}" CACHE STRING "App version string (may carry a -prerelease suffix)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(WIN32)
  enable_language(RC)  # the .ico of the Windows executable (app/rancha.rc)
endif()
if(MSVC)
  # Compile several .cpp files in parallel (much faster Windows builds; MSBuild alone only parallelizes projects).
  add_compile_options(/MP)
endif()

# The Qt window is optional so the Qt-free core and its tests can be built and run on any machine with a C++ compiler.
option(RANCHA_BUILD_APP "Build the Qt Quick application (needs Qt 6.8 or newer)" ON)
option(RANCHA_BUILD_TESTS "Build the core tests" ON)

add_subdirectory(core)

if(RANCHA_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(RANCHA_BUILD_APP)
  add_subdirectory(app)
endif()
