// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Export / archive (`git archive`): a snapshot of a revision outside
// the repository. Mirrors upstream's export dialog (TortoiseProc
// command "export" / Create Archive).
//
// CLI-backed (`git archive --output=...`) so archive formats and
// attribute handling (export-ignore, .gitattributes) stay identical to
// git. Directory export goes through a temporary tar extracted with
// the POSIX `tar` utility (git has no extract-to-directory mode).

#pragma once

#include "error.hpp"
#include "repo.hpp"

#include <string>

namespace tgitcore
{

enum class ExportFormat
{
	Directory, ///< extract the revision into a directory
	Tar, ///< write a plain tarball
	Zip, ///< write a zip archive
};

struct ExportOptions
{
	ExportFormat format = ExportFormat::Directory;
};

/// Exports `rev` (any committish or treeish, default naming by the
/// caller) to output_path:
///  - Directory: creates the directory and extracts into it (via a
///    temporary tar and `tar -xf`)
///  - Tar/Zip: writes output_path as a single archive file
/// Fails with a GitError when rev cannot be resolved.
Result<void> export_archive(const Repository& repository, const std::string& rev, const std::string& output_path, const ExportOptions& options = {});

} // namespace tgitcore
