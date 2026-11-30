// TortoiseGit cross-platform port — core library (libtgitcore)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Tag listing/creation/deletion via libgit2; verification via the git
// CLI (see header comment for the rationale).

#include "tgitcore/tag.hpp"

#include <algorithm>

#include "libgit2.hpp"
#include "tgitcore/process.hpp"
#include "utils.hpp"

namespace tgitcore
{

namespace
{

// Like the commit module: the tagger identity comes from user.name /
// user.email, exactly like git requires for annotated tags.
Result<detail::SignaturePtr> signature_from_config(git_repository* repo)
{
	git_config* config_raw = nullptr;
	if (git_repository_config_snapshot(&config_raw, repo) != 0)
		return detail::make_git_error("git_repository_config_snapshot", -1);
	detail::ConfigPtr config{config_raw};

	const char* name = nullptr;
	const char* email = nullptr;
	if (git_config_get_string(&name, config.get(), "user.name") != 0 || !name || !*name)
		return Error::git("user.name is not configured", GIT_ERROR);
	if (git_config_get_string(&email, config.get(), "user.email") != 0 || !email || !*email)
		return Error::git("user.email is not configured", GIT_ERROR);

	git_signature* signature_raw = nullptr;
	if (git_signature_now(&signature_raw, name, email) != 0 || !signature_raw)
		return detail::make_git_error("git_signature_now", -1);
	return detail::SignaturePtr{signature_raw};
}

std::string first_paragraph(const char* message)
{
	if (!message)
		return {};
	std::string text = detail::trim_right(message);
	const std::size_t blank = text.find("\n\n");
	if (blank != std::string::npos)
		text = detail::trim_right(text.substr(0, blank));
	return text;
}

} // namespace

Result<std::vector<TagEntry>> list_tags(const Repository& repository)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	detail::ensure_libgit2();

	git_strarray names{};
	const int rc = git_tag_list(&names, repository.raw());
	if (rc != 0)
		return detail::make_git_error("git_tag_list", rc);

	std::vector<TagEntry> tags;
	for (std::size_t i = 0; i < names.count; ++i)
	{
		const char* name = names.strings[i];
		if (!name)
			continue;

		git_reference* ref_raw = nullptr;
		const std::string full_name = std::string{"refs/tags/"} + name;
		if (git_reference_lookup(&ref_raw, repository.raw(), full_name.c_str()) != 0)
			continue; // tag vanished between listing and lookup: skip
		detail::ReferencePtr ref{ref_raw};

		TagEntry entry;
		entry.name = name;
		const git_oid* target = git_reference_target(ref.get());
		if (!target)
			continue;
		entry.target = detail::oid_to_str(target);

		git_object* object_raw = nullptr;
		if (git_object_lookup(&object_raw, repository.raw(), target, GIT_OBJECT_ANY) != 0)
			continue; // broken ref: report the name but skip details
		detail::ObjectPtr object{object_raw};

		if (git_object_type(object.get()) == GIT_OBJECT_TAG)
		{
			const git_tag* tag = reinterpret_cast<const git_tag*>(object.get());
			entry.annotated = true;
			entry.message = first_paragraph(git_tag_message(tag));
			const git_signature* tagger = git_tag_tagger(tag);
			if (tagger)
			{
				entry.tagger = tagger->name ? tagger->name : "";
				entry.tagger_email = tagger->email ? tagger->email : "";
				entry.date = tagger->when.time;
			}
			git_object* peeled_raw = nullptr;
			if (git_object_peel(&peeled_raw, object.get(), GIT_OBJECT_COMMIT) == 0)
			{
				detail::ObjectPtr peeled{peeled_raw};
				entry.peeled = detail::oid_to_str(git_object_id(peeled.get()));
			}
		}
		else
		{
			entry.peeled = entry.target; // lightweight: the ref is the commit
		}
		tags.push_back(std::move(entry));
	}
	git_strarray_free(&names);

	std::sort(tags.begin(), tags.end(), [](const TagEntry& a, const TagEntry& b) { return a.name < b.name; });
	return tags;
}

Result<std::string> create_tag(const Repository& repository, const std::string& name, const std::string& message, const std::string& target_ref)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (name.empty())
		return Error::invalidArgument("empty tag name");
	detail::ensure_libgit2();

	const std::string ref = target_ref.empty() ? "HEAD" : target_ref;
	git_object* object_raw = nullptr;
	int rc = git_revparse_single(&object_raw, repository.raw(), ref.c_str());
	if (rc != 0)
		return detail::make_git_error("cannot resolve '" + ref + "'", rc);
	detail::ObjectPtr object{object_raw};

	git_oid tag_oid{};
	if (message.empty())
	{
		rc = git_tag_create_lightweight(&tag_oid, repository.raw(), name.c_str(), object.get(), 0);
		if (rc == GIT_EEXISTS)
			return Error::invalidArgument("tag '" + name + "' already exists");
		if (rc != 0)
			return detail::make_git_error("git_tag_create_lightweight(" + name + ")", rc);
	}
	else
	{
		Result<detail::SignaturePtr> tagger = signature_from_config(repository.raw());
		if (!tagger)
			return tagger.error();
		rc = git_tag_create(&tag_oid, repository.raw(), name.c_str(), object.get(), tagger.value().get(), message.c_str(), 0);
		if (rc == GIT_EEXISTS)
			return Error::invalidArgument("tag '" + name + "' already exists");
		if (rc != 0)
			return detail::make_git_error("git_tag_create(" + name + ")", rc);
	}
	return name;
}

Result<void> delete_tag(const Repository& repository, const std::string& name)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (name.empty())
		return Error::invalidArgument("empty tag name");
	detail::ensure_libgit2();

	const int rc = git_tag_delete(repository.raw(), name.c_str());
	if (rc == GIT_ENOTFOUND)
		return Error::notFound("tag '" + name + "' does not exist");
	if (rc != 0)
		return detail::make_git_error("git_tag_delete(" + name + ")", rc);
	return {};
}

Result<ProcessResult> verify_tag(const Repository& repository, const std::string& name)
{
	if (!repository.valid())
		return Error::usage("invalid repository");
	if (name.empty())
		return Error::invalidArgument("empty tag name");

	ProcessResult proc = run_git(repository.cli_dir(), {"tag", "-v", name});
	if (proc.exit_code != 0)
		return Error::process("git tag -v " + name + " failed: " + proc.err, proc.exit_code);
	return proc;
}

} // namespace tgitcore
