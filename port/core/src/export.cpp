// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Export via `git archive` (see header comment).

#include "tgitcore/export.hpp"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "tgitcore/process.hpp"

namespace tgitcore
{

namespace
{

const char* archive_format(ExportFormat format)
{
	switch (format)
	{
		case ExportFormat::Zip:
			return "zip";
		case ExportFormat::Tar:
		case ExportFormat::Directory: // extracted through a temporary tar
			return "tar";
	}
	return "tar";
}

} // namespace

Result<void> export_archive(const Repository& repository, const std::string& rev, const std::string& output_path, const ExportOptions& options)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (rev.empty())
		return Error::invalidArgument("empty revision");
	if (output_path.empty())
		return Error::invalidArgument("empty output path");

	namespace fs = std::filesystem;
	const fs::path output{output_path};

	auto run_archive = [&repository, &rev, &options](const std::string& destination) {
		return run_git(repository.cli_dir(),
			{"archive", std::string{"--format="} + archive_format(options.format), "--output=" + destination, rev});
	};

	if (options.format == ExportFormat::Directory)
	{
		std::error_code ec;
		fs::create_directories(output, ec);
		if (ec)
			return Error::io("cannot create '" + output_path + "': " + ec.message());

		// git has no extract-to-directory mode: archive to a temporary
		// tar inside the target directory, then extract and delete it
		const fs::path temp_tar = output / ".tgitcore-export.tar";
		ProcessResult proc = run_archive(temp_tar.string());
		if (proc.exit_code != 0)
		{
			std::remove(temp_tar.string().c_str()); // best effort
			return Error::process("git archive " + rev + " failed: " + proc.err, proc.exit_code);
		}

		ProcessResult extract = run_process("tar", {"-xf", temp_tar.string(), "-C", output.string()});
		std::remove(temp_tar.string().c_str());
		if (extract.exit_code != 0)
			return Error::process("tar -xf failed: " + extract.err, extract.exit_code);
		return {};
	}

	ProcessResult proc = run_archive(output.string());
	if (proc.exit_code != 0)
		return Error::process("git archive " + rev + " failed: " + proc.err, proc.exit_code);
	return {};
}

} // namespace tgitcore
