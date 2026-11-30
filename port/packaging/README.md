# port/packaging — install layout for the Phase 1 Linux port

User-level packaging for the TortoiseGit Linux shell integration
(`port/shell`): an application menu entry, the application icon, and
idempotent install/uninstall scripts.  (AppImage / Flatpak packaging is
deliberately **out of scope** for Phase 1 — see the roadmap note at the end.)

## Contents

| Path | Purpose |
|---|---|
| `tortoisegit.desktop` | application menu entry (`Type=Application`, `Exec=tortoisegit --command about` per the CLI contract in PORTING.md section 5 — the argument-less `tortoisegit` is equally valid, while a bare positional `about` is a usage error in the app's CLI; `Categories=Development;RevisionControl;`). Passes `desktop-file-validate`. |
| `icons/hicolor/256x256/apps/tortoisegit.png` | the real TortoiseGit application icon, extracted from the project's own `src/Resources/Tortoise.ico` (GPL-2.0, same project — no new licensing introduced). |
| `tools/extract-icon.py` | regenerates the PNG from `src/Resources/Tortoise.ico` byte-identically (stdlib only): `python3 port/packaging/tools/extract-icon.py` |
| `install.sh` / `uninstall.sh` | POSIX shell, `set -eu`, shellcheck-clean; install or remove everything, user-level by default. |

## Icon provenance

TASK.md allows either converting the existing GPL'd resources or shipping an
original SVG placeholder.  We ship the **real icon**: modern `.ico` files
embed large sizes as PNGs, so `tools/extract-icon.py` slices the 256x256 PNG
out of `src/Resources/Tortoise.ico` without any image toolkit.  The upstream
wordmark `TortoiseGit_Logo.svgz` is a 750x134 banner and unsuitable as a
square app icon; a full themed icon set (16-48 px menu icons, overlay
emblems) is Phase 2 material.

## Usage

Install for the current user (defaults, XDG-conformant):

    sh port/packaging/install.sh

System-wide (below /usr/local, usually with sudo):

    sudo sh port/packaging/install.sh --system

Packagers can redirect the system prefix:

    sh port/packaging/install.sh --system --prefix /opt/tortoisegit

Uninstall: `sh port/packaging/uninstall.sh` (same `--system`/`--prefix`
options).  Both scripts are idempotent; uninstall only removes files it owns
and never touches other extensions in the shared directories.  What gets
installed (user mode):

```
~/.local/share/nautilus-python/extensions/tortoisegit_nautilus.py
~/.local/share/nemo-python/extensions/tortoisegit_nautilus.py
~/.local/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop        (Plasma 6)
~/.local/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop    (Dolphin >= 20.04)
~/.local/share/applications/tortoisegit.desktop
~/.local/share/icons/hicolor/256x256/apps/tortoisegit.png
~/.local/bin/tortoisegit-menu.sh                    (executable)
```

The end-user guide with verification walkthroughs and troubleshooting lives
in `docs/port/INSTALL-LINUX.md`.

## Testing

`port/shell/tests/test_packaging.py` runs install/uninstall functionally in a
sandbox (HOME and XDG directories redirected into pytest tmp dirs; system mode
via `--prefix`), checks idempotency, that foreign files are left alone, and
runs `shellcheck` over every shipped script.  See `port/shell/README.md` for
the full test cycle.

## Roadmap

Phase 2: distro packages (.deb/.rpm with proper dependencies), AppImage /
Flatpak bundling of the Qt app, a complete themed icon set, and overlay icons
via the Nautilus emblem API.
