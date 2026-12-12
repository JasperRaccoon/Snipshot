cmake_minimum_required(VERSION 3.16)
project(Snipshot VERSION 1.0 LANGUAGES CXX)

find_package(PkgConfig REQUIRED)
pkg_check_modules(DESKTOP REQUIRED IMPORTED_TARGET Qt5Widgets>=5.15 Qt5Network Qt5X11Extras xcb xcb-shm)
add_executable(snipshot src/main.cpp src/capture.cpp src/selector.cpp src/panel.cpp src/output.cpp)
target_compile_features(snipshot PRIVATE cxx_std_17)
target_compile_options(snipshot PRIVATE -fPIC -Wall -Wextra -Wpedantic)
target_link_libraries(snipshot PRIVATE PkgConfig::DESKTOP)

enable_testing()
add_test(NAME desktop COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/desktop.sh $<TARGET_FILE:snipshot>)
set_tests_properties(desktop PROPERTIES TIMEOUT 60)
