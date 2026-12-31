"""Shared pytest fixtures for the port/translations test suite.

Tool-dependent tests skip with a clear warning when lupdate/lrelease are not
installed (CI installs qt6-l10n-tools / qt6-tools-dev-tools; on Debian the
binaries live in /usr/lib/qt6/bin without being on PATH).
"""

import os
import shutil
import sys

import pytest

COMPONENT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO_ROOT = os.path.dirname(os.path.dirname(COMPONENT_DIR))
SCRIPTS_DIR = os.path.join(COMPONENT_DIR, "scripts")
TS_DIR = os.path.join(COMPONENT_DIR, "ts")
DATA_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")
PO_DIR = os.path.join(REPO_ROOT, "Languages")

if SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, SCRIPTS_DIR)

LANGUAGES_FILE = os.path.join(COMPONENT_DIR, "languages.txt")
with open(LANGUAGES_FILE, encoding="utf-8") as manifest:
    LANGUAGES = [line.strip() for line in manifest if line.strip()]


def find_tool(names):
    """Locate a Qt Linguist tool by name, including non-PATH locations."""
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    for extra_dir in ("/usr/lib/qt6/bin", "/usr/lib/qt6/tools", "/usr/lib/qt6/libexec"):
        for name in names:
            path = os.path.join(extra_dir, name)
            if os.path.isfile(path) and os.access(path, os.X_OK):
                return path
    return None


def find_python():
    for name in ("python3", "python"):
        path = shutil.which(name)
        if path:
            return path
    return sys.executable


@pytest.fixture(scope="session")
def lupdate():
    path = find_tool(["lupdate6", "lupdate", "lupdate-qt6"])
    if path is None:
        pytest.skip(
            "lupdate not found (Debian/Ubuntu: apt install qt6-l10n-tools; "
            "the CI workflow installs it) — skipping lupdate-dependent tests"
        )
    return path


@pytest.fixture(scope="session")
def lrelease():
    path = find_tool(["lrelease6", "lrelease", "lrelease-qt6"])
    if path is None:
        pytest.skip(
            "lrelease not found (Debian/Ubuntu: apt install qt6-l10n-tools; "
            "the CI workflow installs it) — skipping lrelease-dependent tests"
        )
    return path


@pytest.fixture(scope="session")
def port_source_dirs():
    """The Qt source directories the .ts template is extracted from."""
    dirs = [os.path.join(REPO_ROOT, "port", comp, "src") for comp in ("app", "udiff", "idiff")]
    blame = os.path.join(REPO_ROOT, "port", "blame", "src")
    if os.path.isdir(blame):
        dirs.append(blame)
    missing = [d for d in dirs if not os.path.isdir(d)]
    if missing:
        pytest.skip("port Qt sources not present: %s" % missing)
    return dirs


@pytest.fixture(scope="session")
def po2ts():
    import po2ts  # noqa: F401  (import through sys.path entry added above)

    return po2ts


@pytest.fixture(scope="session")
def po2shell():
    import po2shell

    return po2shell


@pytest.fixture(scope="session")
def msgfmt():
    path = shutil.which("msgfmt")
    if path is None:
        pytest.skip("msgfmt not found (Debian/Ubuntu: apt install gettext)")
    return path


@pytest.fixture(scope="session")
def ts_files():
    """The committed .ts catalogs (read-only; tests copy them before writing)."""
    files = {}
    for lang in LANGUAGES:
        path = os.path.join(TS_DIR, "tortoisegit_%s.ts" % lang)
        if not os.path.isfile(path):
            pytest.skip("committed ts catalog missing: %s" % path)
        files[lang] = path
    return files


@pytest.fixture()
def template_small(tmp_path):
    """A fresh copy of the synthetic template in a temp directory."""
    dst = tmp_path / "tortoisegit_test.ts"
    with open(os.path.join(DATA_DIR, "template_small.ts"), "rb") as f:
        dst.write_bytes(f.read())
    return dst


@pytest.fixture()
def sample_po(tmp_path):
    """A fresh copy of the synthetic .po fixture in a temp directory."""
    dst = tmp_path / "Tortoise_test.po"
    with open(os.path.join(DATA_DIR, "sample_lf.po"), "rb") as f:
        dst.write_bytes(f.read())
    return dst
