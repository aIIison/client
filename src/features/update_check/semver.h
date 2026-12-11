#pragma once

#include <cstdint>
#include <string>

// release versions and their order (semver 2.0.0), shared by the update
// check and the boot binary, which applies a staged update only when it is
// newer than itself.
namespace p2sr::update_check {
	// a semantic version: 1.2.3 or 1.2.3-rc.1, with or without a leading v.
	// build metadata (+...) is ignored.
	struct version_t {
		std::uint32_t m_major{ };
		std::uint32_t m_minor{ };
		std::uint32_t m_patch{ };
		std::string   m_pre;  // the pre-release after '-', empty for a release
	};

	// false for anything that isn't a version.
	bool parse_version( const char* text, version_t& out );

	// < 0, 0 or > 0 as a is older than, the same as or newer than b, by
	// semver's precedence: a pre-release comes before its release, and its
	// dot-separated parts compare numerically when they are digits.
	int compare_versions( const version_t& a, const version_t& b );

	// whether version a is newer than version b; false when either isn't one.
	bool newer_version( const char* a, const char* b );

	// a build that isn't a release (0.0.0-dev, or anything unreadable): it
	// never asks, never nags and never installs.
	bool is_dev_build( const char* version );
}
