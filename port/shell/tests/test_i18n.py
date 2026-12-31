from __future__ import annotations

import builtins
import gettext
import importlib.util
import os
import shutil
import subprocess
import sys
from types import SimpleNamespace

import pytest

from conftest import (
    EXPECTED_CLONE_LABEL,
    EXPECTED_COMMANDS,
    EXPECTED_LABELS,
    REPO_ROOT,
    load_extension,
    make_file_info,
)

I18N_PATH = os.path.join(REPO_ROOT, "port", "shell", "nautilus",
                         "tortoisegit_i18n.py")
SCRIPTS_DIR = os.path.join(REPO_ROOT, "port", "translations", "scripts")
LABELS = os.path.join(REPO_ROOT, "port", "shell", "i18n", "labels.json")
PO_DIR = os.path.join(REPO_ROOT, "Languages")

if SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, SCRIPTS_DIR)

import po2shell


def load_runtime():
    spec = importlib.util.spec_from_file_location("tortoisegit_i18n_under_test", I18N_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


runtime = load_runtime()


@pytest.fixture(scope="module")
def catalog_root(tmp_path_factory):
    msgfmt = shutil.which("msgfmt")
    if msgfmt is None:
        pytest.skip("msgfmt not found (install gettext)")
    output = tmp_path_factory.mktemp("shell-catalogs")
    languages = ["de", "fr", "pt_BR", "sr@Cyrl", "sr@latin"]
    args = po2shell.parse_args([
        "--labels", LABELS,
        "--po-dir", PO_DIR,
        "--output-dir", str(output),
        "--languages", *languages,
        "--msgfmt", msgfmt,
    ])
    po2shell.generate(args)
    return output / "mo"


def isolate_environment(monkeypatch, tmp_path, root, locale="C"):
    home = tmp_path / "home"
    home.mkdir(exist_ok=True)
    config = tmp_path / "config"
    config.mkdir(exist_ok=True)
    monkeypatch.setenv("HOME", str(home))
    monkeypatch.setenv("XDG_CONFIG_HOME", str(config))
    monkeypatch.setenv("GIT_CONFIG_NOSYSTEM", "1")
    monkeypatch.setenv("TORTOISEGIT_SHELL_I18N_DIR", str(root))
    monkeypatch.setenv("LANGUAGE", "")
    monkeypatch.setenv("LC_ALL", locale)
    monkeypatch.setenv("LC_MESSAGES", "")
    monkeypatch.setenv("LANG", "")


def expected_labels(root, language, labels):
    path = root / language / "LC_MESSAGES" / "tortoisegit-shell.mo"
    with path.open("rb") as handle:
        catalog = gettext.GNUTranslations(handle)
    return [catalog.gettext(label) for label in labels]


def set_repo_language(repo, language):
    subprocess.run(["git", "-C", str(repo), "config", "tortoisegit.language", language],
                   check=True, capture_output=True, text=True)


def test_xdg_search_and_override(tmp_path):
    home = tmp_path / "home"
    first = tmp_path / "first"
    second = tmp_path / "second"
    env = {
        "HOME": str(home),
        "XDG_DATA_HOME": str(tmp_path / "data-home"),
        "XDG_DATA_DIRS": "%s:%s" % (first, second),
    }
    assert runtime.search_dirs(env) == [
        str(tmp_path / "data-home" / "tortoisegit" / "shell-i18n"),
        str(first / "tortoisegit" / "shell-i18n"),
        str(second / "tortoisegit" / "shell-i18n"),
    ]
    override = tmp_path / "override"
    env["TORTOISEGIT_SHELL_I18N_DIR"] = str(override)
    assert runtime.search_dirs(env) == [str(override)]
    env["TORTOISEGIT_SHELL_I18N_DIR"] = ""
    assert runtime.search_dirs(env) == []


def test_locale_candidates_match_app_catalog_codes():
    assert runtime.locale_candidates("pt-br.UTF-8") == ["pt_BR", "pt"]
    assert runtime.locale_candidates("sr_RS@Cyrl") == [
        "sr_RS@Cyrl", "sr@Cyrl", "sr_RS", "sr"
    ]
    assert runtime.locale_candidates("sr-Latn-RS") == [
        "sr_Latn_RS", "sr@latin", "sr"
    ]
    assert runtime.locale_candidates("C") == []
    assert runtime.catalog_path("../evil", ["/tmp"]) is None
    assert runtime.catalog_path("sr@@latin", ["/tmp"]) is None


@pytest.mark.parametrize("locale,expected", [
    ("sr_RS@Cyrl", "sr@Cyrl"),
    ("sr_RS.UTF-8@latin", "sr@latin"),
    ("sr-Latn-RS", "sr@latin"),
])
def test_system_locale_modifier_resolution(catalog_root, locale, expected):
    env = {"LC_ALL": locale}
    assert runtime.system_language([str(catalog_root)], env) == expected


def test_system_locale_territory_resolution(catalog_root):
    assert runtime.system_language([str(catalog_root)], {"LC_ALL": "pt_BR.UTF-8"}) == "pt_BR"
    assert runtime.system_language([str(catalog_root)], {"LC_ALL": "pt_PT.UTF-8"}) == ""


def test_configured_language_translates_menu_without_changing_argv(
        monkeypatch, tmp_path, catalog_root, git_repo, fake_app):
    isolate_environment(monkeypatch, tmp_path, catalog_root)
    set_repo_language(git_repo, "de")
    module = load_extension(monkeypatch)
    provider = module.TortoiseGitMenuProvider()
    parent = provider.get_file_items([make_file_info(git_repo / "hello.txt")])[0]
    children = parent.submenu.items
    assert [child.label for child in children] == expected_labels(
        catalog_root, "de", EXPECTED_LABELS)
    assert [child.label for child in children] != EXPECTED_LABELS
    assert [child.name for child in children] == [
        "TortoiseGit::" + command for command in EXPECTED_COMMANDS
    ]
    children[0].activate()
    assert fake_app.wait_for(1)[0] == [
        "--command", "commit", "--path", str(git_repo)
    ]


def test_system_locale_translates_menu(monkeypatch, tmp_path, catalog_root,
                                       git_repo, fake_app):
    isolate_environment(monkeypatch, tmp_path, catalog_root, "fr_FR.UTF-8")
    module = load_extension(monkeypatch)
    provider = module.TortoiseGitMenuProvider()
    parent = provider.get_file_items([make_file_info(git_repo)])[0]
    assert [child.label for child in parent.submenu.items] == expected_labels(
        catalog_root, "fr", EXPECTED_LABELS)


def test_configured_language_translates_clone_menu(
        monkeypatch, tmp_path, catalog_root, fake_app):
    isolate_environment(monkeypatch, tmp_path, catalog_root)
    subprocess.run(["git", "config", "--global", "tortoisegit.language", "de"],
                   check=True, capture_output=True, text=True)
    plain = tmp_path / "plain"
    plain.mkdir()
    module = load_extension(monkeypatch)
    provider = module.TortoiseGitMenuProvider()
    parent = provider.get_background_items(make_file_info(plain))[0]
    children = parent.submenu.items
    assert [child.label for child in children] == expected_labels(
        catalog_root, "de", [EXPECTED_CLONE_LABEL, "About"])
    children[0].activate()
    assert fake_app.wait_for(1)[0] == [
        "--command", "clone", "--path", str(plain)
    ]


@pytest.mark.parametrize("contents", [b"not a gettext catalog", b"\xde\x12\x04\x95"])
def test_missing_and_corrupt_catalogs_fall_back_to_english(
        monkeypatch, tmp_path, git_repo, fake_app, contents):
    root = tmp_path / "catalogs"
    mo = root / "de" / "LC_MESSAGES" / "tortoisegit-shell.mo"
    mo.parent.mkdir(parents=True)
    mo.write_bytes(contents)
    isolate_environment(monkeypatch, tmp_path, root)
    set_repo_language(git_repo, "de")
    module = load_extension(monkeypatch)
    provider = module.TortoiseGitMenuProvider()
    parent = provider.get_file_items([make_file_info(git_repo)])[0]
    assert [child.label for child in parent.submenu.items] == EXPECTED_LABELS


def test_invalid_configured_language_uses_system_fallback(catalog_root):
    env = {"LC_ALL": "fr_FR.UTF-8"}

    def runner(*_args, **_kwargs):
        return SimpleNamespace(returncode=0, stdout="../evil\n")

    assert runtime.effective_language("/tmp", [str(catalog_root)],
                                      runner=runner, environ=env) == "fr"


def test_translator_and_catalog_caching(monkeypatch, tmp_path, catalog_root):
    env = {
        "TORTOISEGIT_SHELL_I18N_DIR": str(catalog_root),
        "LC_ALL": "C",
    }
    calls = []

    def runner(*args, **_kwargs):
        calls.append(args)
        return SimpleNamespace(returncode=0, stdout="de\n")

    translator = runtime.ShellI18n(runner=runner, environ=env)
    first_dir = tmp_path / "first"
    second_dir = tmp_path / "second"
    first_dir.mkdir()
    second_dir.mkdir()
    real_open = builtins.open
    mo_opens = []

    def counting_open(file, *args, **kwargs):
        if str(file).endswith(".mo"):
            mo_opens.append(str(file))
        return real_open(file, *args, **kwargs)

    monkeypatch.setattr(builtins, "open", counting_open)
    first = translator.for_path(str(first_dir))
    assert translator.for_path(str(first_dir)) is first
    second = translator.for_path(str(second_dir))
    assert first.language == second.language == "de"
    assert first.catalog is second.catalog
    assert len(mo_opens) == 1
    assert len(calls) == 2
    assert first.gettext("Commit...") != "Commit..."
