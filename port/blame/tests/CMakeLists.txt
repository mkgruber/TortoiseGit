# Qt Test suite for port/blame.
#
# All tests run headless: QT_QPA_PLATFORM=offscreen is forced per test (no X
# server or Xvfb is required). tst_smoke runs the real tortoiseblame binary
# as a child process (including the offscreen selftest render and §B1 exit
# codes) against temporary fixture repositories (tests/fixture.cpp — no
# committed binary fixtures, no network, no user git config).

function(blame_add_test name)
    add_executable(${name} ${name}.cpp fixture.cpp)
    target_link_libraries(${name} PRIVATE blame_lib Qt6::Test)
    target_compile_definitions(${name} PRIVATE
        TORTOISEBLAME_BIN_PATH="$<TARGET_FILE:tortoiseblame>")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endfunction()

blame_add_test(tst_blamemodel)
blame_add_test(tst_widget)
blame_add_test(tst_smoke)
