from __future__ import annotations

import gettext
import os
import re
import struct
import subprocess

DOMAIN = "tortoisegit-shell"
CONFIG_KEY = "tortoisegit.language"
LANGUAGE_RE = re.compile(r"^[A-Za-z0-9_-]+(?:@[A-Za-z0-9_-]+)?$")


def search_dirs(environ=None):
    env = os.environ if environ is None else environ
    override = env.get("TORTOISEGIT_SHELL_I18N_DIR")
    if override is not None:
        candidates = [override] if override else []
    else:
        home = env.get("HOME") or os.path.expanduser("~")
        data_home = env.get("XDG_DATA_HOME") or os.path.join(
            home, ".local", "share")
        data_dirs = env.get("XDG_DATA_DIRS") or "/usr/local/share:/usr/share"
        candidates = [os.path.join(data_home, "tortoisegit", "shell-i18n")]
        candidates.extend(os.path.join(entry, "tortoisegit", "shell-i18n")
                          for entry in data_dirs.split(":") if entry)
    result = []
    for candidate in candidates:
        normalized = os.path.normpath(os.path.abspath(candidate))
        if normalized not in result:
            result.append(normalized)
    return result


def catalog_path(language, dirs):
    if not isinstance(language, str) or not LANGUAGE_RE.fullmatch(language):
        return None
    relative = os.path.join(language, "LC_MESSAGES", DOMAIN + ".mo")
    for directory in dirs:
        path = os.path.join(directory, relative)
        if os.path.isfile(path):
            return path
    return None


def language_from_git(path, runner=None, environ=None):
    run = subprocess.run if runner is None else runner
    env = dict(os.environ if environ is None else environ)
    env["LC_ALL"] = "C"
    env["GIT_TERMINAL_PROMPT"] = "0"
    directory = os.path.abspath(path or os.curdir)
    if not os.path.isdir(directory):
        directory = os.path.dirname(directory)
    try:
        result = run(
            ["git", "-C", directory, "config", "--get", CONFIG_KEY],
            capture_output=True,
            text=True,
            timeout=2,
            env=env,
        )
    except (OSError, subprocess.TimeoutExpired):
        return ""
    if result.returncode != 0:
        return ""
    return result.stdout.strip()


def locale_candidates(value):
    value = (value or "").strip()
    if not value or value in ("C", "POSIX"):
        return []
    base, separator, modifier = value.partition("@")
    base = base.split(".", 1)[0]
    parts = [part for part in re.split(r"[-_]", base) if part]
    if not parts:
        return []
    language = parts[0].lower()
    normalized_parts = [language]
    script = ""
    for part in parts[1:]:
        if len(part) == 4 and part.isalpha():
            script = part.title()
            normalized_parts.append(script)
        elif (len(part) == 2 and part.isalpha()) or (len(part) == 3 and part.isdigit()):
            normalized_parts.append(part.upper())
        else:
            normalized_parts.append(part)
    normalized = "_".join(normalized_parts)
    candidates = []
    if separator and modifier:
        candidates.append(normalized + "@" + modifier)
    else:
        candidates.append(normalized)
    script_key = (modifier if separator else script).lower()
    if script_key in ("latn", "latin"):
        candidates.append(language + "@latin")
    elif script_key in ("cyrl", "cyrillic"):
        candidates.append(language + "@Cyrl")
    if normalized != language:
        candidates.append(normalized)
    candidates.append(language)
    return list(dict.fromkeys(candidate for candidate in candidates if candidate))


def system_candidates(environ=None):
    env = os.environ if environ is None else environ
    primary = ""
    for key in ("LC_ALL", "LC_MESSAGES", "LANG"):
        if env.get(key):
            primary = env[key]
            break
    values = []
    if primary not in ("C", "POSIX"):
        values.extend(env.get("LANGUAGE", "").split(":"))
    values.append(primary)
    result = []
    for value in values:
        for candidate in locale_candidates(value):
            if candidate not in result:
                result.append(candidate)
    return result


def system_language(dirs, environ=None):
    for candidate in system_candidates(environ):
        if catalog_path(candidate, dirs):
            return candidate
    return ""


def effective_language(path, dirs, runner=None, environ=None):
    configured = language_from_git(path, runner=runner, environ=environ)
    if configured and catalog_path(configured, dirs):
        return configured
    return system_language(dirs, environ)


class MenuTranslator:
    def __init__(self, language, catalog):
        self.language = language
        self.catalog = catalog

    def gettext(self, label):
        if self.catalog is None:
            return label
        try:
            value = self.catalog.gettext(label)
        except (EOFError, OSError, ValueError, struct.error, IndexError):
            return label
        if not isinstance(value, str) or not value or any(ord(char) < 32 for char in value):
            return label
        return value


class ShellI18n:
    def __init__(self, runner=None, environ=None):
        self.runner = runner
        self.environ = environ
        self._translators = {}
        self._catalogs = {}

    def _catalog(self, path):
        if path is None:
            return None
        if path not in self._catalogs:
            try:
                with open(path, "rb") as handle:
                    self._catalogs[path] = gettext.GNUTranslations(handle)
            except (EOFError, OSError, ValueError, struct.error, IndexError):
                self._catalogs[path] = None
        return self._catalogs[path]

    def for_path(self, path):
        env = os.environ if self.environ is None else self.environ
        dirs = tuple(search_dirs(env))
        locale = tuple(env.get(key, "") for key in
                       ("LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"))
        key = (os.path.abspath(path or os.curdir), dirs, locale)
        if key not in self._translators:
            language = effective_language(path, dirs, runner=self.runner, environ=env)
            path_name = catalog_path(language, dirs) if language else None
            self._translators[key] = MenuTranslator(language, self._catalog(path_name))
        return self._translators[key]
