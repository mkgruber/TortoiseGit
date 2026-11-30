cmake_minimum_required(VERSION 3.16)

project(tortoisegit-app
    VERSION 0.1.0
    DESCRIPTION "Cross-platform TortoiseGit GUI application (TortoiseProc replacement), Phase 1"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Moc the Q_OBJECT classes (GitService, models, dialogs).
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.2 COMPONENTS Widgets REQUIRED)

option(TORTOISEGIT_BUILD_TESTS "Build the Qt Test suite" ON)

add_subdirectory(src)

if(TORTOISEGIT_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 COMPONENTS Test REQUIRED)
    add_subdirectory(tests)
endif()
