# tortoiseudiff: DiffModel (headless parser) + the Qt Widgets viewer.

add_library(udiff_lib STATIC
    diffmodel.h
    diffmodel.cpp
    diffview.h
    diffview.cpp
    mainwindow.h
    mainwindow.cpp)
target_link_libraries(udiff_lib PUBLIC Qt6::Widgets)
target_include_directories(udiff_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(udiff_lib PRIVATE -Wall -Wextra)
endif()

add_executable(tortoiseudiff main.cpp)
target_link_libraries(tortoiseudiff PRIVATE udiff_lib)
target_compile_definitions(tortoiseudiff PRIVATE TORTOISEUDIFF_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tortoiseudiff PRIVATE -Wall -Wextra)
endif()

include(GNUInstallDirs)
install(TARGETS tortoiseudiff RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
