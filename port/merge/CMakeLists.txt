cmake_minimum_required(VERSION 3.16)

project(tortoisemerge
    VERSION 0.2.0
    DESCRIPTION "Cross-platform 3-way merge conflict editor (TortoiseMerge port)"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Moc the Q_OBJECT classes (pane, window).
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.2 COMPONENTS Widgets REQUIRED)

option(TORTOISEMERGE_BUILD_TESTS "Build the Qt Test suite" ON)

add_subdirectory(src)

if(TORTOISEMERGE_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 COMPONENTS Test REQUIRED)
    add_subdirectory(tests)
endif()
