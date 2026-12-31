"""Tests for the packaging scripts (install.sh / uninstall.sh).

* functional, sandboxed install/uninstall runs with HOME and the XDG
  directories redirected into pytest's tmp_path (no real user files touched);
  system mode is exercised through the --prefix override;
* idempotency: running install/uninstall twice must succeed;
* shellcheck over every shipped shell script, plus a plain ``sh -n`` syntax
  pass (runs even where shellcheck is not installed).
"""

from __future__ import annotations

import os
import shutil
import subprocess

import pytest

from conftest import EMBLEM_ICON_DIR, MENU_HELPER, PACKAGING, REPO_ROOT

INSTALL = os.path.join(PACKAGING, "install.sh")
UNINSTALL = os.path.join(PACKAGING, "uninstall.sh")

#: The tgit-* emblem icons installed next to the app icon (Wave B).
EMBLEM_FILES = [
    "icons/hicolor/scalable/emblems/%s.svg" % emblem
    for emblem in ("tgit-normal", "tgit-modified", "tgit-added",
                  "tgit-deleted", "tgit-conflicted", "tgit-untracked",
                  "tgit-repo-root")
]

USER_FILES = [
    "nautilus-python/extensions/tortoisegit_nautilus.py",
    "nautilus-python/extensions/tortoisegit_i18n.py",
    "nemo-python/extensions/tortoisegit_nautilus.py",
    "nemo-python/extensions/tortoisegit_i18n.py",
    "kio/servicemenus/org.tortoisegit.servicemenu.desktop",
    "dolphin/servicemenus/org.tortoisegit.servicemenu.desktop",
    "applications/tortoisegit.desktop",
    "icons/hicolor/256x256/apps/tortoisegit.png",
] + EMBLEM_FILES


def sandbox_env(tmp_path):
    home = tmp_path / "home"
    home.mkdir()
    data = home / ".local" / "share"
    bindir = home / ".local" / "bin"
    env = {
        "HOME": str(home),
        "XDG_DATA_HOME": str(data),
        "XDG_BIN_HOME": str(bindir),
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
    }
    return env, data, bindir


def run_script(script, *args, env):
    return subprocess.run(
        ["/bin/sh", script] + [str(a) for a in args],
        env=env, capture_output=True, text=True, timeout=60)


class TestInstallUserMode:
    def test_install_layout(self, tmp_path):
        env, data, bindir = sandbox_env(tmp_path)
        result = run_script(INSTALL, env=env)
        assert result.returncode == 0, result.stderr
        for rel in USER_FILES:
            assert (data / rel).is_file(), "missing: %s" % (data / rel)
        helper = bindir / "tortoisegit-menu.sh"
        assert helper.is_file()
        assert os.access(helper, os.X_OK), "helper must be executable"

    def test_install_is_idempotent(self, tmp_path):
        env, data, bindir = sandbox_env(tmp_path)
        assert run_script(INSTALL, env=env).returncode == 0
        first = (data / USER_FILES[0]).read_bytes()
        result = run_script(INSTALL, env=env)
        assert result.returncode == 0, result.stderr
        assert (data / USER_FILES[0]).read_bytes() == first

    def test_install_prints_restart_hints(self, tmp_path):
        env, _, _ = sandbox_env(tmp_path)
        result = run_script(INSTALL, env=env)
        assert "nautilus -q" in result.stdout

    def test_uninstall_removes_everything(self, tmp_path):
        env, data, bindir = sandbox_env(tmp_path)
        assert run_script(INSTALL, env=env).returncode == 0
        result = run_script(UNINSTALL, env=env)
        assert result.returncode == 0, result.stderr
        for rel in USER_FILES:
            assert not (data / rel).exists(), "not removed: %s" % rel
        assert not (bindir / "tortoisegit-menu.sh").exists()

    def test_uninstall_is_idempotent(self, tmp_path):
        env, _, _ = sandbox_env(tmp_path)
        assert run_script(UNINSTALL, env=env).returncode == 0
        assert run_script(UNINSTALL, env=env).returncode == 0

    def test_uninstall_leaves_foreign_files(self, tmp_path):
        env, data, _ = sandbox_env(tmp_path)
        assert run_script(INSTALL, env=env).returncode == 0
        foreign = data / "nautilus-python" / "extensions" / "other.py"
        foreign.write_text("# not ours\n")
        assert run_script(UNINSTALL, env=env).returncode == 0
        assert foreign.exists(), "must not remove other extensions"


class TestEmblemIcons:
    def test_emblem_svgs_are_valid_xml(self):
        import xml.etree.ElementTree as ET
        for rel in EMBLEM_FILES:
            source = os.path.join(EMBLEM_ICON_DIR, os.path.basename(rel))
            assert os.path.isfile(source), "missing source icon: %s" % source
            tree = ET.parse(source)  # raises on malformed XML
            assert tree.getroot().tag.endswith("svg")

    def test_install_copies_emblems_idempotently(self, tmp_path):
        env, data, _ = sandbox_env(tmp_path)
        assert run_script(INSTALL, env=env).returncode == 0
        first = (data / EMBLEM_FILES[0]).read_bytes()
        assert run_script(INSTALL, env=env).returncode == 0
        assert (data / EMBLEM_FILES[0]).read_bytes() == first
        for rel in EMBLEM_FILES:
            assert (data / rel).is_file()

    def test_install_fails_when_emblem_missing(self, tmp_path):
        # A source tree without the emblem icons must fail loudly instead
        # of silently installing overlays that can never show up.
        env, _, _ = sandbox_env(tmp_path)
        root = tmp_path / "broken-tree"
        packaging = root / "packaging"
        for rel in ("install.sh", "tortoisegit.desktop",
                    "icons/hicolor/256x256/apps/tortoisegit.png"):
            dst = packaging / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(os.path.join(PACKAGING, rel), dst)
        for rel in ("nautilus/tortoisegit_nautilus.py",
                    "nautilus/tortoisegit_i18n.py",
                    "servicemenus/org.tortoisegit.servicemenu.desktop",
                    "bin/tortoisegit-menu.sh"):
            dst = root / "shell" / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(os.path.join(REPO_ROOT, "port", "shell", rel), dst)
        # note: no shell/icons/hicolor/scalable/emblems/ in the broken tree
        result = run_script(str(packaging / "install.sh"), env=env)
        assert result.returncode != 0
        assert "missing emblem icon" in result.stderr


class TestSystemMode:
    def test_system_install_with_prefix(self, tmp_path):
        prefix = tmp_path / "sysroot"
        env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin")}
        result = run_script(INSTALL, "--system", "--prefix", prefix, env=env)
        assert result.returncode == 0, result.stderr
        for rel in USER_FILES:
            assert (prefix / "share" / rel).is_file()
        assert (prefix / "bin" / "tortoisegit-menu.sh").is_file()

        result = run_script(UNINSTALL, "--system", "--prefix", prefix, env=env)
        assert result.returncode == 0, result.stderr
        for rel in USER_FILES:
            assert not (prefix / "share" / rel).exists()

    def test_unknown_option_rejected(self, tmp_path):
        env, _, _ = sandbox_env(tmp_path)
        result = run_script(INSTALL, "--bogus", env=env)
        assert result.returncode == 2

    def test_prefix_requires_value(self, tmp_path):
        env, _, _ = sandbox_env(tmp_path)
        result = run_script(INSTALL, "--prefix", env=env)
        assert result.returncode == 2


class TestTranslationManifest:
    def test_packaging_checks_use_shared_manifest(self):
        manifest = os.path.join(REPO_ROOT, "port", "translations", "languages.txt")
        assert os.path.isfile(manifest)
        with open(manifest, encoding="utf-8") as handle:
            assert any(line.strip() for line in handle)

        with open(os.path.join(PACKAGING, "scripts", "lib.sh"), encoding="utf-8") as handle:
            lib = handle.read()
            assert 'done < "$TGIT_LANGUAGES_FILE"' in lib
            assert "shell-i18n/$lang/LC_MESSAGES/tortoisegit-shell.mo" in lib
        with open(os.path.join(PACKAGING, "scripts", "smoke-test-installed.sh"), encoding="utf-8") as handle:
            smoke = handle.read()
            assert 'done < "$languages_file"' in smoke
            assert "shell_translations_dir/$lang/LC_MESSAGES/tortoisegit-shell.mo" in smoke


class TestRpmTranslationFiles:
    def test_spec_owns_shell_catalogs_and_runtime_modules(self):
        spec = os.path.join(PACKAGING, "rpm", "tortoisegit.spec.in")
        with open(spec, encoding="utf-8") as handle:
            content = handle.read()
        assert "%{_datadir}/tortoisegit/shell-i18n/*/LC_MESSAGES/tortoisegit-shell.mo" in content
        assert content.count("extensions/tortoisegit_i18n.py") == 2


class TestShellQuality:
    def all_scripts(self):
        scripts = []
        for base in (os.path.join(REPO_ROOT, "port", "shell"),
                     PACKAGING):
            for root, _dirs, files in os.walk(base):
                for name in files:
                    if name.endswith(".sh"):
                        scripts.append(os.path.join(root, name))
        return sorted(scripts)

    def test_all_scripts_found(self):
        scripts = self.all_scripts()
        names = [os.path.basename(s) for s in scripts]
        assert "tortoisegit-menu.sh" in names
        assert "install.sh" in names
        assert "uninstall.sh" in names
        assert "wsl-run-tests.sh" in names

    def test_sh_syntax_pass(self):
        for script in self.all_scripts():
            result = subprocess.run(["/bin/sh", "-n", script],
                                   capture_output=True, text=True)
            assert result.returncode == 0, "%s: %s" % (script,
                                                       result.stderr)

    def test_shellcheck_clean(self):
        if shutil.which("shellcheck") is None:
            pytest.skip("shellcheck not installed "
                        "(expected: CI installs it)")
        for script in self.all_scripts():
            result = subprocess.run(["shellcheck", script],
                                    capture_output=True, text=True)
            assert result.returncode == 0, "shellcheck findings in %s:\n%s" \
                % (script, result.stdout + result.stderr)

    def test_helper_is_executable_in_git(self):
        # The helper must carry the executable bit in the repository so the
        # Exec= line works after a plain git checkout.  (Skips while the
        # file is still untracked, e.g. during development.)
        result = subprocess.run(
            ["git", "ls-files", "-s", MENU_HELPER],
            cwd=REPO_ROOT, capture_output=True, text=True)
        assert result.returncode == 0
        if not result.stdout.strip():
            pytest.skip("tortoisegit-menu.sh not staged/committed yet")
        assert result.stdout.split()[0] == "100755", \
            "tortoisegit-menu.sh must be committed with mode 755, got: %r" \
            % result.stdout
