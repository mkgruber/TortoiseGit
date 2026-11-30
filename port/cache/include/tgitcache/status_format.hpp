// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Rendering of cached status entries into the porcelain-v2-equivalent JSON
// of the binding query contract (ROADMAP-PHASE2.md §5.2): the output is
// byte-identical in shape to `tgit status --porcelain` — a JSON array with
// one object per line, keys `path`, `x`, `y` (ASCII codes as integers),
// optional `origPath`, `staged`, `unmerged`; `[]\n` when clean.
//
// The daemon and the CLI share this code so both sides of the socket
// render the exact same bytes (the protocol carries the raw entry fields).

#pragma once

#include "tgitcore/status.hpp"

#include <string>
#include <vector>

namespace tgitcache::status_format
{

/// Renders one entry as a single-line JSON object with the exact key set
/// and order of `tgit status --porcelain`.
std::string entry_to_line(const tgitcore::FileStatusEntry& entry);

/// Renders the full array (including the surrounding "[\n" / "]\n"),
/// byte-identical to `tgit status --porcelain`.
std::string render_array(const std::vector<tgitcore::FileStatusEntry>& entries);

} // namespace tgitcache::status_format
