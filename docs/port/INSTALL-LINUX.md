# Installing TortoiseGit for Linux (cross-platform port)

This guide covers the cross-platform port of TortoiseGit on Linux: the
shell integration for GNOME Files (Nautilus), Nemo and KDE Dolphin, the
`tortoisegit` Qt application, the `tgit` CLI, the satellite tools and the
UI translations.  As of the **v0.2.0** release the release packages ship
the complete product:

* The context menus offer the TortoiseGit commands — About, Commit, Show
  Log, Revision Graph, Sync, Switch/Checkout, Merge, Rebase, Revert, Cleanup,
  Resolve, Tag, Stash, Rename, Ignore, Export, Settings, plus Clone outside
  worktrees — for folders and files inside a git worktree.
* They work exactly like the Windows Explorer integration: the file manager
  extension only *launches* the `tortoisegit` application; all git work is
  done by the app (which calls `git` itself).
* The satellite tools ship in the same package: `tortoiseudiff` (unified
  diff viewer), `tortoiseidiff` (image diff), `tortoiseblame` (blame
  viewer) and `tortoisemerge` (3-way merge/conflict editor — usable as a
  `git mergetool`, see section 2.4).
* The status cache daemon `tgitcached` + its `tgitcache` CLI answer
  status queries in milliseconds (optional systemd user unit included);
  the Nautilus/Nemo integration uses it to draw per-file status emblems.
* The app and shell action labels ship **translation catalogs**, covering
  every upstream language (see section 2.5).
* If the `tortoisegit` application is not installed, the integration degrades
  gracefully: Nautilus shows the entries disabled, Dolphin reports that the
  app is missing when you click one.
* **Not yet in the port:** AppImage/Flatpak bundles, and packages for
  distributions outside the supported matrix (see section 2.0).

## 1. Prerequisites

| Requirement | Details |
|---|---|
| git | any reasonably recent version (`git rev-parse --show-toplevel` is used for worktree detection) |
| The `tortoisegit` app | shipped by the release packages (section 2.0, recommended) or built from `port/app` (a separate component of the port). Without it the menus appear but cannot run anything. When building yourself, follow the build instructions in `port/app`; the binary must end up on your `PATH` (e.g. `/usr/local/bin`). |
| GNOME Files (Nautilus) 43+ | package `python3-nautilus` (Debian/Ubuntu) or the equivalent; provides the Nautilus 4.0 Python bindings |
| Nemo (optional) | package `python3-nemo` (Cinnamon) |
| KDE Dolphin (optional) | any recent Dolphin; servicemenus work on both Plasma 5 (Dolphin >= 20.04) and Plasma 6 |
| `libnotify` (optional) | provides `notify-send` for user-visible messages from the Dolphin servicemenu actions |

Check the Nautilus bindings (Debian/Ubuntu example):

    sudo apt install python3-nautilus
    python3 -c 'import gi; gi.require_version("Nautilus", "4.0"); from gi.repository import Nautilus; print("OK")'

## 2. Install

### 2.0 Install from release packages (recommended)

The easiest path: download the package built for your distribution from
the GitHub **Releases** page of the port and install it with your
package manager.  Each package installs the **whole product** in one go —
the `tortoisegit` Qt app, the `tgit` CLI, `libtgitcore`, the satellite
tools (`tortoiseudiff`, `tortoiseidiff`, `tortoiseblame`, `tortoisemerge`),
the status cache (`tgitcache`/`tgitcached`), the UI translations, and the
complete shell integration (Nautilus/Nemo extension, Dolphin servicemenu,
menu helper, application entry, icon) — with all dependencies resolved
automatically; nothing else to build or copy.

| Distribution | Release asset | Install |
|---|---|---|
| Debian 12 (bookworm) | `tortoisegit-0.2.0-debian12_amd64.deb` | `sudo apt install ./tortoisegit-0.2.0-debian12_amd64.deb` |
| Debian 13 (trixie) | `tortoisegit-0.2.0-debian13_amd64.deb` | `sudo apt install ./tortoisegit-0.2.0-debian13_amd64.deb` |
| Ubuntu 22.04 LTS | `tortoisegit-0.2.0-ubuntu22.04_amd64.deb` | `sudo apt install ./tortoisegit-0.2.0-ubuntu22.04_amd64.deb` |
| Ubuntu 24.04 LTS | `tortoisegit-0.2.0-ubuntu24.04_amd64.deb` | `sudo apt install ./tortoisegit-0.2.0-ubuntu24.04_amd64.deb` |
| Fedora 43 | `tortoisegit-0.2.0-fedora43.x86_64.rpm` | `sudo dnf install tortoisegit-0.2.0-fedora43.x86_64.rpm` |
| Other / from source | `tortoisegit-0.2.0.tar.gz` | source pack of `port/` + docs; build as in section 2.1 and the `port/` component READMEs |

(Replace `0.2.0` with the version of the release you are installing.)

Notes:

* The packages are built **per distribution** — always install the asset
  matching your distro; the dependency set of each package is computed
  on and for exactly that distribution.
* On Debian/Ubuntu, `apt` also installs the *Recommends*
  `python3-nautilus` (GNOME Files integration) and `libnotify-bin`
  (notification popups).  With `--no-install-recommends` the Nautilus
  menu will not appear until you install `python3-nautilus` yourself.
* On Fedora, `dnf` installs the weak dependency `python3-nautilus`
  automatically as well.
* `git` is a hard dependency and installed automatically.
* After installing, restart your file manager (`nautilus -q`, `nemo -q`,
  restart Dolphin, or log out/in) and see section 3 to verify.
* Removal: `sudo apt remove tortoisegit` / `sudo dnf remove tortoisegit`
  (config files with `apt purge tortoisegit`).

**What's in the package** (every binary in the `tortoisegit` package,
v0.2.0):

| Binary / artifact | Role |
|---|---|
| `tortoisegit` | the Qt 6 GUI application (TortoiseProc replacement); every context-menu command launches it |
| `tgit` | command line interface built on `libtgitcore` (libgit2) |
| `libtgitcore.so.0` | the core library (`tgit` and the cache link it) |
| `tortoiseudiff` | unified diff viewer for `.diff`/`.patch` files or stdin (TortoiseUDiff replacement) |
| `tortoiseidiff` | side-by-side image comparison (TortoiseIDiff replacement) |
| `tortoiseblame` | git blame viewer (TortoiseGitBlame replacement) |
| `tortoisemerge` | 3-way merge/conflict editor (TortoiseMerge replacement), usable as a `git mergetool` — see section 2.4 |
| `tgitcache` | status cache CLI: `register`/`status`/`list`/`unregister`/`stop`; starts the daemon on demand |
| `tgitcached` | the status cache daemon (unix socket + inotify + libgit2); optional systemd user unit shipped at `/usr/share/systemd/user/tgitcached.service` |
| `tortoisegit_<lang>.qm` + `qtbase_<lang>.qm` | App translations (all manifest languages) in `share/tortoisegit/translations/` — see section 2.5 |
| `tortoisegit-shell.mo` | Shell action-label translations (all manifest languages) in `share/tortoisegit/shell-i18n/<lang>/LC_MESSAGES/` — see section 2.5 |
| shell integration files | Nautilus/Nemo extensions and gettext runtime, localized Dolphin servicemenus, `tortoisegit-menu.sh`, desktop entry, app icon, `tgit-*` overlay emblems |

**What the package installs** (the system-wide layout, identical to an
`install.sh --system --prefix /usr` install plus the built binaries):

```
/usr/bin/tortoisegit
/usr/bin/tgit
/usr/bin/tortoiseudiff
/usr/bin/tortoiseidiff
/usr/bin/tortoiseblame
/usr/bin/tortoisemerge
/usr/bin/tgitcache
/usr/bin/tgitcached
/usr/bin/tortoisegit-menu.sh
/usr/lib/<triplet-or-lib64>/libtgitcore.so.0[.2.0]
/usr/share/tortoisegit/translations/tortoisegit_<lang>.qm   (+ qtbase_<lang>.qm)
/usr/share/tortoisegit/shell-i18n/<lang>/LC_MESSAGES/tortoisegit-shell.mo
/usr/share/systemd/user/tgitcached.service
/usr/share/nautilus-python/extensions/tortoisegit_nautilus.py
/usr/share/nautilus-python/extensions/tortoisegit_i18n.py
/usr/share/nemo-python/extensions/tortoisegit_nautilus.py
/usr/share/nemo-python/extensions/tortoisegit_i18n.py
/usr/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop      (KDE Plasma 6)
/usr/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop   (Dolphin >= 20.04)
/usr/share/applications/tortoisegit.desktop
/usr/share/icons/hicolor/256x256/apps/tortoisegit.png
/usr/share/icons/hicolor/scalable/emblems/tgit-*.svg   (overlay status emblems)
```

**Troubleshooting package installs:**

* `apt` complains about unresolved dependencies: make sure you used
  `apt install ./<file>.deb` (with a path — `./` — in front) and not
  plain `dpkg -i`; `apt` resolves the dependency set of the package,
  `dpkg -i` alone does not.
* `dnf` refuses the rpm with architecture or version errors: you
  downloaded the asset for a different distribution — pick the Fedora
  asset for the Fedora release you run.
* The TortoiseGit submenu does not appear in Nautilus after installing
  the package: install/check `python3-nautilus` (see above) and restart
  Files; continue with section 4.
* openSUSE: see the "Distro matrix" section of `port/packaging/README.md`
  for why there is no Leap 15 package for this release.

All commands in the sections below are run from the repository root
(the clone of this fork).

### 2.1 User-level install from a source tree

    sh port/packaging/install.sh

This installs, without sudo:

```
~/.local/share/nautilus-python/extensions/tortoisegit_nautilus.py
~/.local/share/nautilus-python/extensions/tortoisegit_i18n.py
~/.local/share/nemo-python/extensions/tortoisegit_nautilus.py
~/.local/share/nemo-python/extensions/tortoisegit_i18n.py
~/.local/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop        (KDE Plasma 6)
~/.local/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop    (Dolphin >= 20.04)
~/.local/share/applications/tortoisegit.desktop
~/.local/share/icons/hicolor/256x256/apps/tortoisegit.png
~/.local/bin/tortoisegit-menu.sh
```

The integration installer does not compile translation catalogs. To install
the app QM and shell MO catalogs for the same user prefix, install Qt Linguist
and gettext, then run:

```bash
cmake -S port/translations -B "$HOME/build/tgit-translations" -G Ninja
cmake --build "$HOME/build/tgit-translations"
cmake --install "$HOME/build/tgit-translations" --prefix "$HOME/.local"
```

### 2.2 System-wide install

    sudo sh port/packaging/install.sh --system

Installs the same integration set below `/usr/local` (override with
`--prefix DIR`). Install the catalogs built in section 2.1 with a matching
prefix, for example `sudo cmake --install "$HOME/build/tgit-translations"
--prefix /usr/local`.

### 2.3 Manual install (file-manager specific)

If you prefer to place files yourself:

* **Nautilus:** copy both `port/shell/nautilus/tortoisegit_nautilus.py` and
  `port/shell/nautilus/tortoisegit_i18n.py` to
  `~/.local/share/nautilus-python/extensions/` (or
  `/usr/share/nautilus-python/extensions/` system-wide) and restart Files.
* **Nemo:** the same two files go to `~/.local/share/nemo-python/extensions/`.
* **Dolphin:** copy `port/shell/servicemenus/org.tortoisegit.servicemenu.desktop`
  to `~/.local/share/kio/servicemenus/` (Plasma 6) **and/or**
  `~/.local/share/dolphin/servicemenus/` (Plasma 5 / Dolphin >= 20.04), plus
  `port/shell/bin/tortoisegit-menu.sh` to `~/.local/bin` (make it executable).
  On KDE < 20.04 use `~/.local/share/kservices5/ServiceMenus/` instead.
* **Application entry:** copy `port/packaging/tortoisegit.desktop` to
  `~/.local/share/applications/` and
  `port/packaging/icons/hicolor/256x256/apps/tortoisegit.png` to
  `~/.local/share/icons/hicolor/256x256/apps/`.

### 2.4 Using `tortoisemerge` as your git mergetool

The packaged `tortoisemerge` speaks exactly the protocol `git mergetool`
expects (details, semantics and the 2-way mode: `port/merge/README.md`).
Register it once per repository (or `--global`):

```bash
git config merge.tool tortoisemerge
git config mergetool.tortoisemerge.cmd \
  'tortoisemerge --base "$BASE" --mine "$LOCAL" --theirs "$REMOTE" --merged "$MERGED"'
git config mergetool.tortoisemerge.trustExitCode true
```

With `trustExitCode=true`, git checks the exit code: `0` (resolution
saved) marks the conflict resolved, `1` (aborted without saving) keeps it
unresolved.  A conflicting `git merge` (or `git mergetool` on an existing
conflict) then opens the 4-pane editor; resolve each conflict with the
toolbar buttons or by hand, then **Save** and close.

> **Caution:** saving is permitted even while conflict markers remain in
> the text — and with `trustExitCode=true`, git then treats the conflict as
> resolved and stages the file *with the markers still in it*.  Resolve or
> remove every conflict block (the status bar counts them) before saving,
> or re-run `git mergetool` afterwards.

### 2.5 Languages (app and shell-menu translations)

The package ships app translations compiled from the port's catalogs for every
upstream `Languages/Tortoise_*.po` file, plus Qt's own translated standard
dialogs (`qtbase_*.qm`) when the distribution provides them. They install to
`/usr/share/tortoisegit/translations/`. Shell action labels install as
`tortoisegit-shell.mo` below
`/usr/share/tortoisegit/shell-i18n/<lang>/LC_MESSAGES/`, and the Dolphin
servicemenu carries localized `Name[<lang>]` entries. Both locations are
inside the default XDG data search path.

Select the app language in the `tortoisegit` settings dialog — the choice is
stored in the `tortoisegit.language` git config key; pick "System default" to
follow the desktop locale. Nautilus/Nemo use the same repository/global key
for their action labels, then fall back to the system locale. Restart the app
and the file manager after changing the setting. Serbian script locales map to
the same `@latin` and `@Cyrl` catalogs as the app.

Dolphin's static desktop entries follow the KDE session locale rather than
reading `tortoisegit.language` dynamically. For both file managers, missing,
fuzzy or unmatched upstream entries fall back to English; no machine-invented
translations are used. New upstream languages are one-line additions to
`port/translations/languages.txt` plus regeneration of the Dolphin entries
(see `port/translations/README.md`).

### 2.6 Upgrading from 0.1.0

v0.2.0 is a drop-in upgrade of the v0.1.0 package — the same single
`tortoisegit` package, the same paths:

```bash
sudo apt install ./tortoisegit-0.2.0-<distro>_amd64.deb   # replaces 0.1.0
sudo dnf install tortoisegit-0.2.0-fedora43.x86_64.rpm
```

* No configuration or data migration is involved: the app's settings
  stay where they were; the shell integration files keep their paths.
* The upgrade adds the new binaries (`tortoiseudiff`, `tortoiseidiff`,
  `tortoiseblame`, `tortoisemerge`, `tgitcache`, `tgitcached`), the
  translations and the optional `tgitcached` systemd user unit on top of
  the 0.1.0 contents; nothing from 0.1.0 is removed.
* The cache daemon needs no setup: `tgitcache` starts it on demand.
  For an always-on daemon, opt in once:

  ```bash
  systemctl --user daemon-reload
  systemctl --user enable --now tgitcached.service
  ```
* Downgrade note: a plain `apt install ./tortoisegit-0.1.0-….deb` /
  `dnf downgrade` restores 0.1.0 (the new binaries disappear with it).

## 3. Verifying that it works

### 3.1 Nautilus (GNOME Files)

1. Restart Files so the new extension is loaded: `nautilus -q` (or log out
   and back in).
2. Open any **git worktree** folder (or a subfolder, or select a file in it).
3. Right-click.  You should see a **TortoiseGit** entry with the
   commands:

   ```
   TortoiseGit >
     Commit...
     Show Log...
     Revision Graph...
     Sync...
     Switch/Checkout...
     Merge...
     Rebase...
     Revert...
     Cleanup
     Resolve...
     Tag...
     Stash...
     Rename...
     Ignore...
     Export...
     Settings...
     About
   ```

4. Right-clicking an empty area of a worktree folder shows the same submenu
   (background menu); a folder that is **not** inside a git worktree offers
   **Clone...** instead.
5. Click **Commit...**: the `tortoisegit` application opens with the commit
   dialog for that worktree — i.e. it was launched as
   `tortoisegit --command commit --path <worktree>`.
6. If the app is missing: the entries are visible but greyed out.

### 3.2 Dolphin (KDE)

1. Restart Dolphin (or run `kbuildsycoca5` / `kbuildsycoca6`, then restart).
2. Right-click any directory.  In the **Actions** area (or at the top level,
   thanks to `X-KDE-Priority=TopLevel`) you find the **TortoiseGit** submenu
   with the same commands.
3. Note the difference to Nautilus: KDE servicemenus are static XDG entries,
   so the submenu appears for **every** directory.  The worktree check runs
   at click time: for directories outside a git worktree you get a
   notification ("No git worktree found among the selected paths") and
   nothing is launched (**Clone...** is the exception: it needs no
   worktree and opens the clone dialog with the clicked folder).
4. Click **Commit...** inside a worktree: the app opens its commit dialog.
   You can also select several directories at once — the helper launches the
   app once per distinct worktree among them.

### 3.3 Quick command-line sanity checks

    # worktree detection used by the integration
    git -C ~/myrepo rev-parse --show-toplevel

    # what a menu click runs, end to end (Dolphin path)
    ~/.local/bin/tortoisegit-menu.sh commit ~/myrepo

    # the packaged binaries answer --version with the release version
    tortoisegit --version && tgit --version
    tortoisemerge --version && tgitcache --version

    # the status cache daemon answers queries (auto-starts on demand)
    tgitcache register ~/myrepo && tgitcache status ~/myrepo

    # the tools are on PATH (app translations live in
    # /usr/share/tortoisegit/translations/ and shell catalogs in
    # /usr/share/tortoisegit/shell-i18n/)
    command -v tortoiseudiff tortoiseidiff tortoiseblame

## 4. Troubleshooting

**The TortoiseGit submenu does not appear in Nautilus.**
* Was `python3-nautilus` installed *before* you started Nautilus?  Restart
  Nautilus (`nautilus -q`).
* Run `nautilus` from a terminal and watch stderr: nautilus-python prints
  import errors for broken extensions.
* Are you inside a git worktree?  The entries only show inside worktrees
  (test with `git -C <folder> rev-parse --show-toplevel`).
* Check both extension files are in place:
  `ls ~/.local/share/nautilus-python/extensions/tortoisegit_*.py`.

**The submenu appears but all entries are greyed out (Nautilus).**
The `tortoisegit` binary is not found on the PATH *of the Nautilus process*.
GUI sessions sometimes have a smaller PATH than your shell: log out/in after
installing the app, or install it system-wide (e.g. `/usr/local/bin`).

**Dolphin shows nothing / the menu did not change.**
* Servicemenu files are picked up per session: restart Dolphin, or run
  `kbuildsycoca5` (Plasma 5) / `kbuildsycoca6` (Plasma 6), then restart
  Dolphin.  After a manual install without logging out, this is required.
* Confirm the file location for your KDE version (see section 2.3); on
  Plasma 6 use `kio/servicemenus`, on older setups `dolphin/servicemenus`.
* Check that `tortoisegit-menu.sh` is on PATH (`command -v
  tortoisegit-menu.sh`); Dolphin runs `Exec` lines with the session
  environment.  `~/.local/bin` is on PATH in default session setups.

**A Dolphin action reports "tortoisegit is not installed or not on PATH".**
The GUI app is missing — build and install `port/app` first.  The helper
prints the same message to stderr when `notify-send` is unavailable.

**Clicking an entry does nothing at all.**
Run the helper by hand to see the real error:
`tortoisegit-menu.sh commit /path/to/repo`.  Common causes: no git in PATH of
the session, the path is not a worktree (message on stderr), or the app
crashed on startup (run `tortoisegit --command commit --path <repo>` in a
terminal to see its error).

**How do I know the extension was loaded?**  The extension is versioned:
run `python3 -c "import gi,sys; gi.require_version('Nautilus','4.0'); from
gi.repository import Nautilus"` to verify the bindings, and check for the
submenu itself inside a worktree.

## 5. Uninstall

    sh port/packaging/uninstall.sh            # user install
    sudo sh port/packaging/uninstall.sh --system

Then restart the file managers (`nautilus -q`, `nemo -q`, restart Dolphin).
Only files owned by this integration are removed; other extensions in the
same directories are untouched.

## 6. What is next (roadmap)

Ahead of the port: AppImage/Flatpak bundles, packaging for further
distributions (e.g. openSUSE once Qt6 development files are available
there — see `port/packaging/README.md`), better translation coverage and
newly added upstream languages (see section 2.5), and continued
Windows/macOS CI builds of the Qt app and core.
