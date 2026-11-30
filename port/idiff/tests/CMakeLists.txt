# Qt Test suite for port/idiff.
#
# All tests run headless: QT_QPA_PLATFORM=offscreen is forced per test (no X
# server or Xvfb is required). Test images are GENERATED at runtime via
# QImage into temp dirs (hermetic — nothing is fetched or committed).
# tst_smoke runs the real tortoiseidiff binary as a child process.

function(idiff_add_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE idiff_lib Qt6::Test)
    target_compile_definitions(${name} PRIVATE
        TORTOISEIDIFF_BIN_PATH="$<TARGET_FILE:tortoiseidiff>")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endfunction()

idiff_add_test(tst_imagepair)
idiff_add_test(tst_widget)
idiff_add_test(tst_smoke)
