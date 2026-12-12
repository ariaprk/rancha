# CMake generated Testfile for 
# Source directory: C:/Projects/library-app/rancha-qt/tests
# Build directory: C:/Projects/library-app/rancha-qt/build/windows/tests
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
if(CTEST_CONFIGURATION_TYPE MATCHES "^([Dd][Ee][Bb][Uu][Gg])$")
  add_test("core_tests" "C:/Projects/library-app/rancha-qt/build/windows/tests/Debug/core_tests.exe")
  set_tests_properties("core_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "C:/Projects/library-app/rancha-qt/build/windows/tests/Debug/core_tests.exe" _BACKTRACE_TRIPLES "C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;3;add_test;C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;0;")
elseif(CTEST_CONFIGURATION_TYPE MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
  add_test("core_tests" "C:/Projects/library-app/rancha-qt/build/windows/tests/Release/core_tests.exe")
  set_tests_properties("core_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "C:/Projects/library-app/rancha-qt/build/windows/tests/Release/core_tests.exe" _BACKTRACE_TRIPLES "C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;3;add_test;C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;0;")
elseif(CTEST_CONFIGURATION_TYPE MATCHES "^([Mm][Ii][Nn][Ss][Ii][Zz][Ee][Rr][Ee][Ll])$")
  add_test("core_tests" "C:/Projects/library-app/rancha-qt/build/windows/tests/MinSizeRel/core_tests.exe")
  set_tests_properties("core_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "C:/Projects/library-app/rancha-qt/build/windows/tests/MinSizeRel/core_tests.exe" _BACKTRACE_TRIPLES "C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;3;add_test;C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;0;")
elseif(CTEST_CONFIGURATION_TYPE MATCHES "^([Rr][Ee][Ll][Ww][Ii][Tt][Hh][Dd][Ee][Bb][Ii][Nn][Ff][Oo])$")
  add_test("core_tests" "C:/Projects/library-app/rancha-qt/build/windows/tests/RelWithDebInfo/core_tests.exe")
  set_tests_properties("core_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "C:/Projects/library-app/rancha-qt/build/windows/tests/RelWithDebInfo/core_tests.exe" _BACKTRACE_TRIPLES "C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;3;add_test;C:/Projects/library-app/rancha-qt/tests/CMakeLists.txt;0;")
else()
  add_test("core_tests" NOT_AVAILABLE)
endif()
