# Qt Test suite for port/merge.
#
# All tests run headless: QT_QPA_PLATFORM=offscreen is forced per test (no X
# server or Xvfb is required). tst_smoke runs the real tortoisemerge binary
# as a child process (embedded selftest, --pick/--save/--abort paths and the
# §C1 exit-code matrix) against temporary fixture files created on the fly
# (tests/fixture.cpp — no committed binary fixtures, no network, no user git
# config). Tests that invoke git directly skip gracefully when the git
# binary is missing.

function(merge_add_test name)
    add_executable(${name} ${name}.cpp fixture.cpp)
    target_link_libraries(${name} PRIVATE merge_lib Qt6::Test)
    target_compile_definitions(${name} PRIVATE
        TORTOISEMERGE_BIN_PATH="$<TARGET_FILE:tortoisemerge>")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endfunction()

merge_add_test(tst_mergemodel)
merge_add_test(tst_widget)
merge_add_test(tst_smoke)
