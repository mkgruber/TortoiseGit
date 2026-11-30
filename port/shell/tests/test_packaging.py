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

from conftest import MENU_HELPER, PACKAGING, REPO_ROOT

INSTALL = os.path.join(PACKAGING, "install.sh")
UNINSTALL = os.path.join(PACKAGING, "uninstall.sh")

USER_FILES = [
    "nautilus-python/extensions/tortoisegit_nautilus.py",
    "nemo-python/extensions/tortoisegit_nautilus.py",
    "kio/servicemenus/org.tortoisegit.servicemenu.desktop",
    "dolphin/servicemenus/org.tortoisegit.servicemenu.desktop",
    "applications/tortoisegit.desktop",
    "icons/hicolor/256x256/apps/tortoisegit.png",
]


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
