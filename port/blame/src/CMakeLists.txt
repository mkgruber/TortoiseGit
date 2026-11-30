# tortoiseblame: BlameModel + BlameRunner (headless) + the Qt Widgets viewer.

add_library(blame_lib STATIC
    authorcolors.h
    authorcolors.cpp
    blamemodel.h
    blamemodel.cpp
    gitblamerunner.h
    gitblamerunner.cpp
    blameview.h
    blameview.cpp
    mainwindow.h
    mainwindow.cpp)
target_link_libraries(blame_lib PUBLIC Qt6::Widgets)
target_include_directories(blame_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(blame_lib PRIVATE -Wall -Wextra)
endif()

add_executable(tortoiseblame main.cpp)
target_link_libraries(tortoiseblame PRIVATE blame_lib)
target_compile_definitions(tortoiseblame PRIVATE TORTOISEBLAME_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tortoiseblame PRIVATE -Wall -Wextra)
endif()

include(GNUInstallDirs)
install(TARGETS tortoiseblame RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
