configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/version.h" @ONLY)

set(TGITAPP_SOURCES
    cli.cpp
    commithistory.cpp
    gitservice.cpp
    toollauncher.cpp
    bugtraq.cpp
    apptranslations.cpp
    hookscatalog.cpp
    GraphDelegate.cpp
    models/StatusModel.cpp
    models/LogModel.cpp
    models/GraphModel.cpp
    dialogs/AboutDialog.cpp
    dialogs/CleanupDialog.cpp
    dialogs/CloneDialog.cpp
    dialogs/CommitDialog.cpp
    dialogs/ConflictListDialog.cpp
    dialogs/ExportDialog.cpp
    dialogs/IgnoreDialog.cpp
    dialogs/LogDialog.cpp
    dialogs/MergeDialog.cpp
    dialogs/RebaseDialog.cpp
    dialogs/RenameDialog.cpp
    dialogs/ResolveDialog.cpp
    dialogs/RevisionGraphDialog.cpp
    dialogs/RevertDialog.cpp
    dialogs/SettingsDialog.cpp
    dialogs/StashManagerDialog.cpp
    dialogs/SwitchDialog.cpp
    dialogs/SyncDialog.cpp
    dialogs/TagManagerDialog.cpp
)

set(TGITAPP_HEADERS
    cli.h
    commithistory.h
    gitservice.h
    toollauncher.h
    bugtraq.h
    apptranslations.h
    hookscatalog.h
    GraphDelegate.h
    models/StatusModel.h
    models/LogModel.h
    models/GraphModel.h
    dialogs/AboutDialog.h
    dialogs/CleanupDialog.h
    dialogs/CloneDialog.h
    dialogs/CommitDialog.h
    dialogs/ConflictListDialog.h
    dialogs/ExportDialog.h
    dialogs/IgnoreDialog.h
    dialogs/LogDialog.h
    dialogs/MergeDialog.h
    dialogs/RebaseDialog.h
    dialogs/RenameDialog.h
    dialogs/ResolveDialog.h
    dialogs/RevisionGraphDialog.h
    dialogs/RevertDialog.h
    dialogs/SettingsDialog.h
    dialogs/StashManagerDialog.h
    dialogs/SwitchDialog.h
    dialogs/SyncDialog.h
    dialogs/TagManagerDialog.h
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
