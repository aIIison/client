#pragma once

#include <string>

// the first-party mods a build ships (#979): each one's id and the SHA-256 of
// its library, taken by the build from its own outputs
// (cmake/first_party_mods.cmake). Only a native mod whose library hashes to
// its entry is first-party; any other is unverified wherever it sits.
namespace p2sr::mods {
	struct first_party_mod_t {
		const char* m_id;      // null ends a list
		const char* m_sha256;  // lowercase hex
	};

	// the build's list, generated at build time.
	const first_party_mod_t* build_first_party_mods( ) noexcept;

	// the list has the mod with this id and library hash.
	bool first_party( const first_party_mod_t* list, const std::string& id, const std::string& sha256 ) noexcept;
}
