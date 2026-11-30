# tortoiseidiff: ImagePair (headless model) + CompareView + the Qt Widgets app.

add_library(idiff_lib STATIC
    imagepair.h
    imagepair.cpp
    compareview.h
    compareview.cpp
    mainwindow.h
    mainwindow.cpp)
target_link_libraries(idiff_lib PUBLIC Qt6::Widgets)
target_include_directories(idiff_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(idiff_lib PRIVATE -Wall -Wextra)
endif()

add_executable(tortoiseidiff main.cpp)
target_link_libraries(tortoiseidiff PRIVATE idiff_lib)
target_compile_definitions(tortoiseidiff PRIVATE TORTOISEIDIFF_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tortoiseidiff PRIVATE -Wall -Wextra)
endif()

include(GNUInstallDirs)
install(TARGETS tortoiseidiff RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
