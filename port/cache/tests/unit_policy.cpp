// TortoiseGit cross-platform port — status cache (libtgitcache)
//
// Copyright (C) 2025-2026 - TortoiseGit / port contributors
// License: GPL-2.0-or-later (same as upstream TortoiseGit)
//
// Unit tests for the coalescing and staleness policies that drive
// incremental refresh (include/tgitcache/policy.hpp).

#include "tgitcache/policy.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace tgitcache;

TEST_CASE("coalescer debounces a burst into one deadline", "[policy]")
{
	Coalescer coalescer{150, 2000};

	CHECK_FALSE(coalescer.pending());
	CHECK_FALSE(coalescer.due(1000));

	coalescer.notify(1000); // first event at t=1000
	REQUIRE(coalescer.pending());
	CHECK_FALSE(coalescer.due(1149)); // still inside the quiet window
	CHECK(coalescer.due(1150)); // deadline reached

	// a later event re-arms the deadline
	coalescer.notify(1200);
	CHECK_FALSE(coalescer.due(1349));
	CHECK(coalescer.due(1350));
}

TEST_CASE("coalescer caps long event streams", "[policy]")
{
	Coalescer coalescer{150, 2000};

	coalescer.notify(100); // first event at t=100 → refresh by t=2100 at the latest
	for (long t = 200; t < 2000; t += 100)
	{
		coalescer.notify(t); // a continuous stream would push the deadline forever
		CHECK_FALSE(coalescer.due(t)); // never due at the event time itself
	}
	coalescer.notify(2000);
	CHECK(coalescer.due(2100)); // burst cap forces the refresh
}

TEST_CASE("coalescer resets after the refresh consumed the burst", "[policy]")
{
	Coalescer coalescer{10, 100};
	coalescer.notify(0);
	CHECK(coalescer.pending());
	coalescer.reset();
	CHECK_FALSE(coalescer.pending());
	CHECK_FALSE(coalescer.due(1000));

	// after reset, a new burst starts a fresh window without the old cap
	coalescer.notify(2000);
	CHECK(coalescer.due(2010));
}

TEST_CASE("freshness policy bounds the servable snapshot age", "[policy]")
{
	FreshnessPolicy policy{1000};

	CHECK(policy.fresh(5000, 4500, false)); // age 500 ≤ 1000
	CHECK(policy.fresh(5000, 4000, false)); // age exactly 1000 (boundary inclusive)
	CHECK_FALSE(policy.fresh(5000, 3999, false)); // age 1001 → stale
	CHECK_FALSE(policy.fresh(5000, 4500, true)); // pending changes always force a refresh

	// zero tolerance: only the exact moment is fresh
	FreshnessPolicy strict{0};
	CHECK(strict.fresh(5000, 5000, false));
	CHECK_FALSE(strict.fresh(5001, 5000, false));
}
