#!/bin/sh
# tortoisegit-menu.sh -- shared launcher helper for the TortoiseGit shell
# integration (Linux port).
#
# Used by the KDE Dolphin / Konqueror servicemenu entries and usable from any
# other launcher that can run a command.  Mirroring the Windows architecture
# (TortoiseShell*.dll -> TortoiseProc.exe), this script implements no git
# features: it resolves the git worktree for the given path(s) with
# `git rev-parse --show-toplevel` and execs the `tortoisegit` GUI app per the
# CLI contracts (PORTING.md section 5 + ROADMAP-PHASE2.md section 5.1):
#
#     tortoisegit --command <command> --path <worktree-root>
#     tortoisegit --command rename --path <worktree> --from <repo-relative path>
#     tortoisegit --command ignore --path <worktree> --pattern <repo-relative path>
#
# `clone` needs no worktree: it launches with the clicked directory as the
# clone dialog's path (the clone target).  `rename`/`ignore` prefill the
# selected file (section 5.1 prefill flags) when a single file is selected.
#
# The app is built from port/app.  When it is not installed on PATH the script
# reports that (desktop notification when notify-send is available) and exits
# non-zero, so the integration degrades gracefully.
#
# Usage:
#     tortoisegit-menu.sh <command> [path ...]
#
# Commands: clone, commit, log, revisiongraph, sync, switch, merge, rebase,
#           revert, cleanup, resolve, tag, stash, rename, ignore, export,
#           settings, about
# Exit codes: 0 launched, 1 runtime error (not a worktree, app missing),
#             2 usage error.
#
# shellcheck shell=sh

set -eu

VERSION="0.2.0"
APP_BINARY="tortoisegit"

usage() {
    cat <<'EOF'
Usage: tortoisegit-menu.sh <command> [path ...]

Launch the TortoiseGit GUI app for each git worktree containing the given
path(s):  tortoisegit --command <command> --path <worktree-root>

Commands: clone (no worktree needed; the clicked directory is the clone
target), commit, log, revisiongraph, sync, switch, merge, rebase, revert,
cleanup, resolve, tag, stash, rename, ignore, export, settings, about

rename/ignore prefill a single selected file via --from/--pattern.

Options:
  -h, --help     show this help and exit
  --version      print the version and exit

Exit codes: 0 launched, 1 runtime error (path not in a git worktree,
app missing), 2 usage error.
EOF
}

# Report to the user: desktop notification when possible, stderr otherwise.
# notify-send may fail when no notification daemon is running (e.g. from a
# servicemenu in a bare session); never let that abort the script (set -e).
notify() {
    if command -v notify-send >/dev/null 2>&1; then
        notify-send -a "TortoiseGit" "TortoiseGit" "$1" \
            || printf 'tortoisegit-menu.sh: %s\n' "$1" >&2
    else
        printf 'tortoisegit-menu.sh: %s\n' "$1" >&2
    fi
}

warn() {
    printf 'tortoisegit-menu.sh: %s\n' "$1" >&2
}

case "${1:-}" in
    -h|--help)
        usage
        exit 0
        ;;
    --version)
        printf 'tortoisegit-menu.sh %s\n' "$VERSION"
        exit 0
        ;;
esac

if [ $# -lt 1 ]; then
    usage >&2
    exit 2
fi

command_name=$1
shift

needs_worktree=1
case "$command_name" in
    clone)
        # Clone needs no worktree: the clicked directory is the clone target
        # (section 5.1); it may or may not be a git repository yet.
        needs_worktree=0
        ;;
    commit|log|revisiongraph|sync|switch|merge|rebase|revert|cleanup|resolve|tag|stash|rename|ignore|export|settings|about)
        ;;
    *)
        printf 'tortoisegit-menu.sh: unknown command: %s\n' "$command_name" >&2
        usage >&2
        exit 2
        ;;
esac

if [ $# -eq 0 ]; then
    # No path given: act on the current directory.
    set -- "$PWD"
fi

if ! command -v "$APP_BINARY" >/dev/null 2>&1; then
    notify "tortoisegit is not installed or not on PATH (built from port/app)."
    exit 1
fi

launched=0
seen=''
for path in "$@"; do
    if [ ! -e "$path" ]; then
        warn "skipping missing path: $path"
        continue
    fi
    if [ -d "$path" ]; then
        dir=$path
    else
        dir=$(dirname -- "$path")
    fi

    if [ "$needs_worktree" -eq 1 ]; then
        if ! worktree=$(git -C "$dir" rev-parse --show-toplevel 2>/dev/null); then
            warn "not inside a git worktree: $path"
            continue
        fi
        if [ -z "$worktree" ]; then
            warn "could not resolve worktree for: $path"
            continue
        fi
        # Skip worktrees already handled (selection may contain several
        # paths of the same worktree).
        if printf '%s\n' "$seen" | grep -qxF -- "$worktree"; then
            continue
        fi
        seen="$seen
$worktree"
        target=$worktree
    else
        target=$dir
    fi

    # Prefill flags (section 5.1): rename/ignore act on a selected file.
    prefill_flag=''
    prefill_value=''
    if [ "$command_name" = rename ] || [ "$command_name" = ignore ]; then
        if [ -f "$path" ]; then
            case "$path" in
                "$target"/*)
                    if [ "$command_name" = rename ]; then
                        prefill_flag=--from
                    else
                        prefill_flag=--pattern
                    fi
                    prefill_value=${path#"$target"/}
                    ;;
            esac
        fi
    fi

    if [ -n "$prefill_flag" ]; then
        "$APP_BINARY" --command "$command_name" --path "$target" \
            "$prefill_flag" "$prefill_value" >/dev/null 2>&1 &
    else
        "$APP_BINARY" --command "$command_name" --path "$target" \
            >/dev/null 2>&1 &
    fi
    launched=$((launched + 1))
done

if [ "$launched" -eq 0 ]; then
    notify "No git worktree found among the selected paths."
    exit 1
fi

exit 0
