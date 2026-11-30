# Qt Test suite for port/udiff.
#
# All tests run headless: QT_QPA_PLATFORM=offscreen is forced per test (no X
# server or Xvfb is required). tst_smoke runs the real tortoiseudiff binary as
# a child process (including the offscreen selftest render).

function(udiff_add_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE udiff_lib Qt6::Test)
    target_compile_definitions(${name} PRIVATE
        TORTOISEUDIFF_SAMPLE_DIFF="${CMAKE_CURRENT_SOURCE_DIR}/data/sample.diff"
        TORTOISEUDIFF_BIN_PATH="$<TARGET_FILE:tortoiseudiff>")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endfunction()

udiff_add_test(tst_diffmodel)
udiff_add_test(tst_widget)
udiff_add_test(tst_smoke)
