cmake_minimum_required(VERSION 3.16)
project(AstroTargets LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBCURL REQUIRED IMPORTED_TARGET libcurl)

add_executable(astro-targets sky_planner_qt6.cpp)
target_link_libraries(astro-targets PRIVATE Qt6::Widgets Qt6::Concurrent PkgConfig::LIBCURL)

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Astro Targets.txt"
               "${CMAKE_CURRENT_BINARY_DIR}/Astro Targets.txt" COPYONLY)

include(CTest)
if(BUILD_TESTING)
    add_executable(calculate-test tests/calculate_test.cpp)
    target_link_libraries(calculate-test PRIVATE Qt6::Widgets Qt6::Concurrent PkgConfig::LIBCURL)
    add_test(NAME calculate COMMAND calculate-test)
    set_tests_properties(calculate PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
endif()
