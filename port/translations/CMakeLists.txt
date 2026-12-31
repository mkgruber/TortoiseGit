cmake_minimum_required(VERSION 3.16)

project(tortoisegit_translations
    VERSION 0.1.0
    DESCRIPTION "i18n pipeline for the TortoiseGit cross-platform port (lupdate/lrelease + po import)"
    LANGUAGES NONE)

# ---------------------------------------------------------------------------
# Languages (one upstream catalog code per line in languages.txt). CMake,
# the tests and the packaging checks all consume this same manifest.
# ---------------------------------------------------------------------------
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/languages.txt")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/languages.txt" _default_languages)
set(TORTOISEGIT_TRANSLATION_LANGUAGES "${_default_languages}" CACHE STRING
    "Translation languages to maintain (upstream Languages/Tortoise_<lang>.po)" FORCE)

# ---------------------------------------------------------------------------
# Tool discovery.
#
# The Qt Linguist tools are shipped by Debian's qt6-l10n-tools as
# /usr/lib/qt6/bin/lupdate and /usr/lib/qt6/bin/lrelease (no lupdate6/lrelease6
# names there); other distros and Qt online installers name them lupdate6 /
# lrelease6 or lupdate-qt6 / lrelease-qt6.  Search all of them.
# ---------------------------------------------------------------------------
find_program(TORTOISEGIT_LUPDATE
    NAMES lupdate6 lupdate lupdate-qt6
    HINTS /usr/lib/qt6/bin /usr/lib/qt6/tools /usr/libexec/qt6
    DOC "Qt Linguist lupdate (Debian: qt6-l10n-tools)")
find_program(TORTOISEGIT_LRELEASE
    NAMES lrelease6 lrelease lrelease-qt6
    HINTS /usr/lib/qt6/bin /usr/lib/qt6/tools /usr/libexec/qt6
    DOC "Qt Linguist lrelease (Debian: qt6-l10n-tools)")
find_program(TORTOISEGIT_PYTHON3
    NAMES python3 python
    DOC "Python 3 interpreter (po2ts converter, pytest)")
find_program(TORTOISEGIT_PYTEST
    NAMES pytest pytest-3
    DOC "pytest runner (Debian: python3-pytest)")
find_program(TORTOISEGIT_MSGFMT
    NAMES msgfmt
    DOC "GNU gettext msgfmt (Debian: gettext; Fedora: gettext)")

if(NOT TORTOISEGIT_LUPDATE)
    message(WARNING "lupdate not found (Debian: apt install qt6-l10n-tools) — target 'update_ts' unavailable")
endif()
if(NOT TORTOISEGIT_LRELEASE)
    message(WARNING "lrelease not found (Debian: apt install qt6-l10n-tools) — no .qm files will be built")
endif()
if(NOT TORTOISEGIT_PYTHON3)
    message(WARNING "python3 not found — targets 'import_po' and the pytest test unavailable")
endif()
if(NOT TORTOISEGIT_MSGFMT)
    message(WARNING "msgfmt not found (Debian: apt install gettext) — no shell .mo files will be built")
endif()

# ---------------------------------------------------------------------------
# Qt sources to extract UI strings from (read-only inputs — never modified
# by this project).  port/blame is picked up automatically once it merges.
# ---------------------------------------------------------------------------
set(TORTOISEGIT_TRANSLATION_SOURCES "")
foreach(_comp app udiff idiff)
    set(_dir "${CMAKE_CURRENT_SOURCE_DIR}/../${_comp}/src")
    if(EXISTS "${_dir}")
        list(APPEND TORTOISEGIT_TRANSLATION_SOURCES "${_dir}")
    else()
        message(FATAL_ERROR "expected Qt sources not found: ${_dir}")
    endif()
endforeach()
set(_blame_dir "${CMAKE_CURRENT_SOURCE_DIR}/../blame/src")
if(EXISTS "${_blame_dir}")
    list(APPEND TORTOISEGIT_TRANSLATION_SOURCES "${_blame_dir}")
    message(STATUS "translations: including port/blame/src")
endif()

# Structural note for COVERAGE.md — repo-relative, so the generated report
# never contains machine-specific absolute paths.
set(TORTOISEGIT_TEMPLATE_NOTE
    "Template: lupdate over port/app/src, port/udiff/src, port/idiff/src")
if(EXISTS "${_blame_dir}")
    string(APPEND TORTOISEGIT_TEMPLATE_NOTE ", port/blame/src")
endif()
string(APPEND TORTOISEGIT_TEMPLATE_NOTE " (-locations none -no-obsolete)")

set(TORTOISEGIT_TS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ts")
set(TORTOISEGIT_PO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../Languages")
set(TORTOISEGIT_QM_DIR "${CMAKE_CURRENT_BINARY_DIR}/qm")
set(TORTOISEGIT_SHELL_LABELS "${CMAKE_CURRENT_SOURCE_DIR}/../shell/i18n/labels.json")
set(TORTOISEGIT_SHELL_DESKTOP "${CMAKE_CURRENT_SOURCE_DIR}/../shell/servicemenus/org.tortoisegit.servicemenu.desktop")
set(TORTOISEGIT_SHELL_I18N_DIR "${CMAKE_CURRENT_BINARY_DIR}/shell-i18n")
set(TORTOISEGIT_SHELL_PO_DIR "${TORTOISEGIT_SHELL_I18N_DIR}/po")
set(TORTOISEGIT_SHELL_MO_DIR "${TORTOISEGIT_SHELL_I18N_DIR}/mo")

set(_ts_files "")
set(_shell_po_inputs "")
set(_shell_generated_files "")
foreach(_lang ${TORTOISEGIT_TRANSLATION_LANGUAGES})
    list(APPEND _ts_files "${TORTOISEGIT_TS_DIR}/tortoisegit_${_lang}.ts")
    list(APPEND _shell_po_inputs "${TORTOISEGIT_PO_DIR}/Tortoise_${_lang}.po")
    list(APPEND _shell_generated_files
        "${TORTOISEGIT_SHELL_PO_DIR}/tortoisegit-shell_${_lang}.po"
        "${TORTOISEGIT_SHELL_MO_DIR}/${_lang}/LC_MESSAGES/tortoisegit-shell.mo")
endforeach()

# ---------------------------------------------------------------------------
# update_ts — extract/maintain the .ts catalogs with lupdate.
#
#   -locations none    keeps the committed files free of absolute build paths
#   -no-obsolete       vanished entries are dropped (the pipeline regenerates)
# ---------------------------------------------------------------------------
if(TORTOISEGIT_LUPDATE)
    add_custom_target(update_ts
        COMMAND "${TORTOISEGIT_LUPDATE}"
                ${TORTOISEGIT_TRANSLATION_SOURCES}
                -locations none -no-obsolete
                -ts ${_ts_files}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "lupdate: extracting UI strings into ts/tortoisegit_<lang>.ts"
        VERBATIM)
endif()

# ---------------------------------------------------------------------------
# import_po — refresh the translations inside the .ts catalogs from the
# upstream .po files and regenerate COVERAGE.md.  Run after update_ts.
# ---------------------------------------------------------------------------
if(TORTOISEGIT_PYTHON3)
    add_custom_target(import_po
        COMMAND "${TORTOISEGIT_PYTHON3}"
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2ts.py"
                --po-dir "${TORTOISEGIT_PO_DIR}"
                --ts-dir "${TORTOISEGIT_TS_DIR}"
                --languages ${TORTOISEGIT_TRANSLATION_LANGUAGES}
                --report "${CMAKE_CURRENT_SOURCE_DIR}/COVERAGE.md"
                --template-note "${TORTOISEGIT_TEMPLATE_NOTE}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "po2ts: importing Languages/Tortoise_<lang>.po into ts/ (+ COVERAGE.md)"
        VERBATIM)
endif()

if(TORTOISEGIT_PYTHON3 AND TORTOISEGIT_MSGFMT)
    add_custom_command(
        OUTPUT ${_shell_generated_files}
        COMMAND "${TORTOISEGIT_PYTHON3}"
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2shell.py"
                --labels "${TORTOISEGIT_SHELL_LABELS}"
                --po-dir "${TORTOISEGIT_PO_DIR}"
                --output-dir "${TORTOISEGIT_SHELL_I18N_DIR}"
                --languages ${TORTOISEGIT_TRANSLATION_LANGUAGES}
                --msgfmt "${TORTOISEGIT_MSGFMT}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2shell.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2ts.py"
                "${TORTOISEGIT_SHELL_LABELS}"
                "${CMAKE_CURRENT_SOURCE_DIR}/languages.txt"
                ${_shell_po_inputs}
        COMMENT "po2shell: generating shell PO/MO catalogs for all manifest languages"
        VERBATIM)
    add_custom_target(shell_i18n_release ALL DEPENDS ${_shell_generated_files})
    add_custom_target(update_shell_desktop
        COMMAND "${TORTOISEGIT_PYTHON3}"
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2shell.py"
                --labels "${TORTOISEGIT_SHELL_LABELS}"
                --po-dir "${TORTOISEGIT_PO_DIR}"
                --output-dir "${CMAKE_CURRENT_BINARY_DIR}/shell-desktop"
                --languages ${TORTOISEGIT_TRANSLATION_LANGUAGES}
                --msgfmt "${TORTOISEGIT_MSGFMT}"
                --skip-mo
                --desktop-file "${TORTOISEGIT_SHELL_DESKTOP}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2shell.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/po2ts.py"
                "${TORTOISEGIT_SHELL_LABELS}"
                "${TORTOISEGIT_SHELL_DESKTOP}"
                "${CMAKE_CURRENT_SOURCE_DIR}/languages.txt"
                ${_shell_po_inputs}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "po2shell: updating localized Dolphin action names"
        VERBATIM)
endif()

# ---------------------------------------------------------------------------
# Release: compile each .ts to tortoisegit_<lang>.qm with lrelease and copy
# Qt's own qtbase_<lang>.qm on top when the system provides it (§B2 artifact
# contract).  Part of ALL so a plain build produces the artifacts.
# ---------------------------------------------------------------------------
set(TORTOISEGIT_QM_FILES "")
set(TORTOISEGIT_QTBASE_QM_FILES "")
if(TORTOISEGIT_LRELEASE)
    foreach(_lang ${TORTOISEGIT_TRANSLATION_LANGUAGES})
        set(_ts "${TORTOISEGIT_TS_DIR}/tortoisegit_${_lang}.ts")
        set(_qm "${TORTOISEGIT_QM_DIR}/tortoisegit_${_lang}.qm")
        add_custom_command(OUTPUT "${_qm}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${TORTOISEGIT_QM_DIR}"
            COMMAND "${TORTOISEGIT_LRELEASE}" "${_ts}" -qm "${_qm}"
            DEPENDS "${_ts}"
            COMMENT "lrelease: tortoisegit_${_lang}.qm"
            VERBATIM)
        list(APPEND TORTOISEGIT_QM_FILES "${_qm}")

        # Qt's own translations (qtbase package: Debian qt6-translations-l10n).
        find_file(TORTOISEGIT_QTBASE_${_lang}_QM
            NAMES "qtbase_${_lang}.qm"
            HINTS "/usr/share/qt6/translations" "/usr/lib/qt6/translations"
                  "/usr/share/qt/translations" "/usr/share/qt5/translations"
                  "$ENV{QT_TRANSLATIONS_DIR}"
            DOC "Qt's own qtbase translation for ${_lang}")
        if(TORTOISEGIT_QTBASE_${_lang}_QM)
            set(_qtbase_out "${TORTOISEGIT_QM_DIR}/qtbase_${_lang}.qm")
            add_custom_command(OUTPUT "${_qtbase_out}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${TORTOISEGIT_QM_DIR}"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${TORTOISEGIT_QTBASE_${_lang}_QM}" "${_qtbase_out}"
                DEPENDS "${TORTOISEGIT_QTBASE_${_lang}_QM}"
                COMMENT "qtbase: qtbase_${_lang}.qm (system copy, §B2)"
                VERBATIM)
            list(APPEND TORTOISEGIT_QTBASE_QM_FILES "${_qtbase_out}")
        else()
            message(STATUS "translations: no system qtbase_${_lang}.qm (Debian: apt install qt6-translations-l10n) — skipped")
        endif()
    endforeach()

    add_custom_target(translations_release ALL
        DEPENDS ${TORTOISEGIT_QM_FILES} ${TORTOISEGIT_QTBASE_QM_FILES})
endif()

# ---------------------------------------------------------------------------
# Install convention (§B2, binding for the Wave-C app wiring): the .qm files
# (app translations + the qtbase copies) go to
#   $XDG_DATA_DIRS/tortoisegit/translations/   (default: <prefix>/share/...)
# ---------------------------------------------------------------------------
if(TORTOISEGIT_QM_FILES OR TORTOISEGIT_QTBASE_QM_FILES)
    install(FILES ${TORTOISEGIT_QM_FILES} ${TORTOISEGIT_QTBASE_QM_FILES}
            DESTINATION share/tortoisegit/translations)
endif()
foreach(_lang ${TORTOISEGIT_TRANSLATION_LANGUAGES})
    if(TORTOISEGIT_PYTHON3 AND TORTOISEGIT_MSGFMT)
        install(FILES "${TORTOISEGIT_SHELL_MO_DIR}/${_lang}/LC_MESSAGES/tortoisegit-shell.mo"
                DESTINATION "share/tortoisegit/shell-i18n/${_lang}/LC_MESSAGES")
    endif()
endforeach()

# ---------------------------------------------------------------------------
# Test suite (pytest; registered with CTest).  The suite skips the
# tool-dependent tests when lupdate/lrelease are missing.
# ---------------------------------------------------------------------------
if(TORTOISEGIT_PYTEST)
    enable_testing()
    add_test(NAME translations_pytest
        COMMAND "${TORTOISEGIT_PYTEST}" "${CMAKE_CURRENT_SOURCE_DIR}/tests" -v --tb=short
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

message(STATUS "translations: languages = ${TORTOISEGIT_TRANSLATION_LANGUAGES}")
message(STATUS "translations: sources  = ${TORTOISEGIT_TRANSLATION_SOURCES}")
