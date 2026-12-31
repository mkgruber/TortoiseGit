# TortoiseGit cross-platform port — status cache (tgitcached + tgitcache)
#
# Standalone CMake project (no root-level CMakeLists, see PORTING.md §7).
# C++17, CMake >= 3.16.
#
# This component links libtgitcore from port/core (already on master,
# ROADMAP-PHASE2.md §4): the core project is built as a subdirectory from
# the same checkout — port/core is used AS IS and never modified.
#
# Options:
#   TGITCACHE_BUILD_TESTS — build and register the Catch2 tests (default ON)
#   TGITCACHE_BUILD_CORE_CLI — also build core's `tgit` CLI (default OFF;
#                              enables the tgit column in scripts/benchmark.sh)
#   TGITCORE_BUILD_*      — forwarded to the port/core subproject

cmake_minimum_required(VERSION 3.16)

project(tgitcache
	VERSION 0.2.0
	DESCRIPTION "TortoiseGit cross-platform status cache daemon (libgit2 + inotify)"
	LANGUAGES C CXX)

option(TGITCACHE_BUILD_TESTS "Build and register the Catch2 tests" ON)
option(TGITCACHE_BUILD_CORE_CLI "Build core's tgit CLI (benchmark comparison column)" OFF)

# Defaults for the port/core subproject: the cache only needs the library.
# Cache variables so an outer invocation can override either one.
set(TGITCORE_BUILD_TESTS OFF CACHE BOOL "port/core: build its test suite")
set(TGITCORE_BUILD_CLI "${TGITCACHE_BUILD_CORE_CLI}" CACHE BOOL "port/core: build the tgit CLI")

# port/core as a subproject (same checkout, used as-is): its tests stay off
# by default; TGITCACHE_BUILD_CORE_CLI controls whether its `tgit` binary
# joins the default build target (used as the benchmark reference).
add_subdirectory(
	${CMAKE_CURRENT_SOURCE_DIR}/../core
	${CMAKE_CURRENT_BINARY_DIR}/tgitcore
)

# libgit2 must be linked via pkg-config (TESTENV.md §2.1); port/core already
# finds it, but this project also uses libgit2-influenced headers through
# tgitcore, so assert the same dependency here for clarity and for -D defines.
find_package(PkgConfig REQUIRED)
pkg_check_modules(GIT2 REQUIRED IMPORTED_TARGET libgit2)
find_package(Threads REQUIRED)

add_library(tgitcachelib
	src/autostart.cpp
	src/client.cpp
	src/daemon.cpp
	src/json.cpp
	src/paths.cpp
	src/protocol.cpp
	src/registry.cpp
	src/status_format.cpp
	src/watcher.cpp
	src/worktree.cpp
)

add_library(tgitcache::tgitcachelib ALIAS tgitcachelib)

# the library file keeps the upstream-style name (libtgitcache.a); the
# target is tgitcachelib to free the `tgitcache` name for the CLI binary
set_target_properties(tgitcachelib PROPERTIES OUTPUT_NAME tgitcache)

target_compile_features(tgitcachelib PUBLIC cxx_std_17)

target_include_directories(tgitcachelib
	PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		$<INSTALL_INTERFACE:include>
	PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(tgitcachelib
	PUBLIC
		tgitcore::tgitcore
	PRIVATE
		PkgConfig::GIT2
		Threads::Threads
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(tgitcachelib PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# tgitcached — the daemon

add_executable(tgitcached daemon/main.cpp)
target_compile_definitions(tgitcached PRIVATE TGITCACHE_VERSION="${PROJECT_VERSION}")
target_link_libraries(tgitcached PRIVATE tgitcache::tgitcachelib)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(tgitcached PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# tgitcache — the query CLI (contract §5.2)

add_executable(tgitcache cli/tgitcache.cpp)
target_compile_definitions(tgitcache PRIVATE TGITCACHE_VERSION="${PROJECT_VERSION}")
target_link_libraries(tgitcache PRIVATE tgitcache::tgitcachelib)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(tgitcache PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# Tests (Catch2 v3, hermetic: temp dirs and a temp HOME only)

if(TGITCACHE_BUILD_TESTS)
	enable_testing()

	find_package(Catch2 REQUIRED)
	find_package(Python3 REQUIRED COMPONENTS Interpreter)

	add_executable(tgitcache_tests
		tests/helpers.cpp
		tests/unit_json.cpp
		tests/unit_paths.cpp
		tests/unit_policy.cpp
		tests/unit_registry.cpp
		tests/unit_status_format.cpp
		tests/unit_protocol.cpp
		tests/integration_daemon.cpp
	)
	target_link_libraries(tgitcache_tests PRIVATE tgitcache::tgitcachelib Catch2::Catch2WithMain)
	if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
		target_compile_options(tgitcache_tests PRIVATE -Wall -Wextra)
	endif()

	add_test(NAME tgitcache_tests COMMAND tgitcache_tests)
	add_test(
		NAME tgitcache_stop_sync
		COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration_stop.py $<TARGET_FILE:tgitcache>
	)

	# The shell-level integration script (scripts/integration.sh) and the
	# benchmark (scripts/benchmark.sh) exercise the real binaries; CI runs
	# them as explicit steps after ctest (they take TGITCACHE_BIN_DIR).
endif()

# ---------------------------------------------------------------------------
# Install rules

include(GNUInstallDirs)
install(TARGETS tgitcached tgitcache RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/tgitcache DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
