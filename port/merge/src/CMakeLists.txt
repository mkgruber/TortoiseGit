# tortoisemerge: MergeModel + MergeRunner + MergeLoader + the Qt Widgets viewer.

add_library(merge_lib STATIC
    mergeio.h
    mergeio.cpp
    mergemodel.h
    mergemodel.cpp
    mergerunner.h
    mergerunner.cpp
    mergeloader.h
    mergeloader.cpp
    mergepane.h
    mergepane.cpp
    mainwindow.h
    mainwindow.cpp)
target_link_libraries(merge_lib PUBLIC Qt6::Widgets)
target_include_directories(merge_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(merge_lib PRIVATE -Wall -Wextra)
endif()

add_executable(tortoisemerge main.cpp)
target_link_libraries(tortoisemerge PRIVATE merge_lib)
target_compile_definitions(tortoisemerge PRIVATE TORTOISEMERGE_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tortoisemerge PRIVATE -Wall -Wextra)
endif()

include(GNUInstallDirs)
install(TARGETS tortoisemerge RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
