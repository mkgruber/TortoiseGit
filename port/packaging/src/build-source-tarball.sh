#!/bin/sh
# build-source-tarball.sh -- build the TortoiseGit port source tarball
# (the release "source pack"): the port/ tree, the port documentation and
# the shared port documents, packed from the checked-out commit with
# `git archive` (deterministic: file contents, permissions and the
# <name>-<version>/ prefix come from git, never from the working tree).
#
# Contents (everything needed to build and test the port from source):
#   port/            both CMake projects, the shell integration, packaging
#   docs/            docs/port/INSTALL-LINUX.md
#   PORTING.md, TESTENV.md, README.md, LICENSE
#
# Usage:  build-source-tarball.sh
# Output: $TGIT_PKG_OUTPUT_DIR/tortoisegit-<version>.tar.gz
# Env:    TGIT_PKG_WORKDIR / TGIT_PKG_OUTPUT_DIR (see lib.sh)
#
# shellcheck shell=sh

set -eu

SCRIPT_DIR=$(cd -- "$(dirname -- "$0")" && pwd)
# shellcheck source=/dev/null
. "$SCRIPT_DIR/../scripts/lib.sh"

command -v git >/dev/null 2>&1 || tgit_die "git not found"
command -v tar >/dev/null 2>&1 || tgit_die "tar not found"

version=$(tgit_port_version)
tgit_setup_workdir

out="$TGIT_PKG_OUTPUT_DIR/tortoisegit-$version.tar.gz"
printf '== Packing the source tarball from commit %s\n' "$(git -C "$SRC_DIR" rev-parse --short HEAD)"
rm -f -- "$out"
git -C "$SRC_DIR" archive --format=tar.gz \
    --prefix="tortoisegit-$version/" \
    --output="$out" \
    HEAD -- port docs PORTING.md TESTENV.md README.md LICENSE

printf '== Verifying the tarball contents\n'
tar -tzf "$out" | grep -q "^tortoisegit-$version/port/core/CMakeLists.txt$" \
    || tgit_die "tarball does not contain port/core"
tar -tzf "$out" | grep -q "^tortoisegit-$version/port/packaging/deb/build-deb.sh$" \
    || tgit_die "tarball does not contain port/packaging"
tar -tzf "$out" | grep -q "^tortoisegit-$version/docs/port/INSTALL-LINUX.md$" \
    || tgit_die "tarball does not contain docs/port"
if tar -tzf "$out" | grep -q "^tortoisegit-$version/src/"; then
    tgit_die "tarball must not contain the Windows src/ tree"
fi

printf '== %s contains %s files\n' "${out##*/}" "$(tar -tzf "$out" | wc -l)"
printf '== Top-level entries:\n'
tar -tzf "$out" | sed -n 's/^tortoisegit-[0-9.]*\/\([^/]*\)\/.*$/\1/p' | sort -u

printf '== DONE: %s\n' "$out"
