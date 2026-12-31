# TortoiseGit cross-platform port — core library (libtgitcore)
#
# Standalone CMake project (no root-level CMakeLists in Phase 1, see
# PORTING.md §7). C++17, CMake >= 3.16.
#
# Options:
#   TGITCORE_BUILD_CLI   — build the `tgit` CLI (default ON)
#   TGITCORE_BUILD_TESTS — build and register the Catch2 tests (default ON)

cmake_minimum_required(VERSION 3.16)

project(tgitcore
	VERSION 0.2.0
	DESCRIPTION "TortoiseGit cross-platform core library (libgit2 + git-CLI wrappers)"
	LANGUAGES C CXX)

option(TGITCORE_BUILD_CLI "Build the tgit CLI" ON)
option(TGITCORE_BUILD_TESTS "Build and register tests" ON)

# libgit2 MUST be linked via pkg-config: find_package(git2) fails to link
# on Debian 13 / ubuntu runners (missing unversioned libgssapi_krb5.so).
# See TESTENV.md §2.1.
find_package(PkgConfig REQUIRED)
pkg_check_modules(GIT2 REQUIRED IMPORTED_TARGET libgit2)

add_library(tgitcore
	src/branch.cpp
	src/cleanup.cpp
	src/clone.cpp
	src/commit.cpp
	src/config.cpp
	src/diff.cpp
	src/export.cpp
	src/ignore.cpp
	src/index.cpp
	src/log.cpp
	src/mergestate.cpp
	src/mv.cpp
	src/process.cpp
	src/reflog.cpp
	src/refs.cpp
	src/repo.cpp
	src/status.cpp
	src/stash.cpp
	src/submodule.cpp
	src/sync.cpp
	src/tag.cpp
	src/worktree.cpp
)

add_library(tgitcore::tgitcore ALIAS tgitcore)

target_compile_features(tgitcore PUBLIC cxx_std_17)

target_include_directories(tgitcore
	PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		$<INSTALL_INTERFACE:include>
	PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(tgitcore
	PUBLIC
		PkgConfig::GIT2
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(tgitcore PRIVATE -Wall -Wextra)
endif()

set_target_properties(tgitcore PROPERTIES
	VERSION ${PROJECT_VERSION}
	SOVERSION ${PROJECT_VERSION_MAJOR}
	OUTPUT_NAME tgitcore
)

if(TGITCORE_BUILD_CLI)
	add_executable(tgit cli/tgit.cpp)
	target_compile_definitions(tgit PRIVATE TGITCORE_VERSION="${PROJECT_VERSION}")
	target_link_libraries(tgit PRIVATE tgitcore::tgitcore)
	if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
		target_compile_options(tgit PRIVATE -Wall -Wextra)
	endif()
endif()

if(TGITCORE_BUILD_TESTS)
	enable_testing()

	# Catch2 v3 (system package, see TESTENV.md §2)
	find_package(Catch2 REQUIRED)

	add_executable(tgitcore_tests
		tests/helpers.cpp
		tests/unit_admindir.cpp
		tests/unit_config.cpp
		tests/unit_diff_parsers.cpp
		tests/unit_json.cpp
		tests/unit_log_format.cpp
		tests/unit_porcelain.cpp
		tests/integration_repo.cpp
		tests/integration_status.cpp
		tests/integration_log.cpp
		tests/integration_branch.cpp
		tests/integration_commit.cpp
		tests/integration_diff.cpp
		tests/integration_config.cpp
		tests/integration_sync.cpp
		tests/integration_stash.cpp
		tests/integration_cli.cpp
		tests/integration_tags.cpp
		tests/integration_reflog.cpp
		tests/integration_refs.cpp
		tests/integration_mv.cpp
		tests/integration_ignore.cpp
		tests/integration_index.cpp
		tests/integration_export.cpp
		tests/integration_clone.cpp
		tests/integration_mergestate.cpp
		tests/integration_cleanup.cpp
		tests/integration_submodule.cpp
		tests/integration_worktree.cpp
		tests/integration_cli_phase2.cpp
	)
	target_link_libraries(tgitcore_tests PRIVATE tgitcore::tgitcore Catch2::Catch2WithMain)
	if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
		target_compile_options(tgitcore_tests PRIVATE -Wall -Wextra)
	endif()

	add_test(NAME tgitcore_tests COMMAND tgitcore_tests)
	# CTest runs tests from the build directory, so the CLI integration
	# tests find the just-built `tgit` via "./tgit"; TGITCORE_CLI_PATH can
	# override this (see tests/helpers.cpp).
endif()

# Install rules (library + public headers; used by the Docker image check)
include(GNUInstallDirs)
install(TARGETS tgitcore
	EXPORT tgitcore-targets
	ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
	LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
	RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/tgitcore DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(TGITCORE_BUILD_CLI)
	install(TARGETS tgit RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
