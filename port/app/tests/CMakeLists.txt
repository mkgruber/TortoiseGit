# Qt Test suite for port/app.
#
# All tests run headless: QT_QPA_PLATFORM=offscreen is forced per test (no X
# server or Xvfb is required).

function(tgit_add_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE tgitapp Qt6::Test)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endfunction()

tgit_add_test(tst_cli)
tgit_add_test(tst_gitservice)
tgit_add_test(tst_models)
tgit_add_test(tst_graphmodel)
tgit_add_test(tst_launcher)
tgit_add_test(tst_dialogs)
tgit_add_test(tst_dialogs2)
tgit_add_test(tst_dialogs3)
tgit_add_test(tst_wavec)

# The Wave-C i18n fixture: a one-message .qm compiled with lrelease from
# tests/data/tortoisegit_wavec_fixture.ts (committed because the app's CI
# has no lrelease; the .qm format is stable across Qt versions). Referenced
# by absolute path so the test works from any runtime working directory.
target_compile_definitions(tst_wavec PRIVATE
    TORTOISEGIT_WAVEC_FIXTURE_QM="${CMAKE_CURRENT_SOURCE_DIR}/data/tortoisegit_wavec_fixture.qm")

# Smoke test: runs the real tortoisegit binary as a child process.
add_executable(tst_smoke tst_smoke.cpp)
target_link_libraries(tst_smoke PRIVATE tgitapp Qt6::Test)
target_compile_definitions(tst_smoke PRIVATE TORTOISEGIT_APP_PATH="$<TARGET_FILE:tortoisegit>")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tst_smoke PRIVATE -Wall -Wextra)
endif()
add_test(NAME tst_smoke COMMAND tst_smoke)
set_tests_properties(tst_smoke PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 300)
