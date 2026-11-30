configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/version.h" @ONLY)

set(TGITAPP_SOURCES
    cli.cpp
    gitservice.cpp
    models/StatusModel.cpp
    models/LogModel.cpp
    dialogs/AboutDialog.cpp
    dialogs/CommitDialog.cpp
    dialogs/LogDialog.cpp
    dialogs/SyncDialog.cpp
    dialogs/SettingsDialog.cpp
)

set(TGITAPP_HEADERS
    cli.h
    gitservice.h
    models/StatusModel.h
    models/LogModel.h
    dialogs/AboutDialog.h
    dialogs/CommitDialog.h
    dialogs/LogDialog.h
    dialogs/SyncDialog.h
    dialogs/SettingsDialog.h
)

# All application logic (CLI, git access, models, dialogs) lives in a static
# library so the Qt Test suite can link against it without a display.
add_library(tgitapp STATIC ${TGITAPP_SOURCES} ${TGITAPP_HEADERS})
target_include_directories(tgitapp PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
)
target_link_libraries(tgitapp PUBLIC Qt6::Widgets)

add_executable(tortoisegit main.cpp)
target_link_libraries(tortoisegit PRIVATE tgitapp)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tgitapp PRIVATE -Wall -Wextra)
    target_compile_options(tortoisegit PRIVATE -Wall -Wextra)
endif()

install(TARGETS tortoisegit RUNTIME DESTINATION bin)
