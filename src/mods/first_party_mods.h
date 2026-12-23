#pragma once

#include <string>

// the mods that leave a run verified, by hash. a native one: the first-party mods a build ships, each one's id and the
// SHA-256 of its library, taken from the build's own outputs (cmake/first_party_mods.cmake). a content one: the
// approved list (approved_content_mods.cpp).
namespace p2sr::mods {
	struct first_party_mod_t {
		const char* m_id;      // null ends a list
		const char* m_sha256;  // lowercase hex
	};

	// the build's list, generated at build time.
	const first_party_mod_t* build_first_party_mods( ) noexcept;

	// the list has the mod with this id and library hash.
	bool first_party( const first_party_mod_t* list, const std::string& id, const std::string& sha256 ) noexcept;

	struct approved_content_t {
		const char* m_id;    // null ends a list
		const char* m_hash;  // of all its files (content_files.h), lowercase hex
	};

	// the client's list.
	const approved_content_t* approved_content_mods( ) noexcept;

	// the list has the mod with this id and hash; an empty hash, a mod that couldn't be read, never is on it.
	bool approved_content( const approved_content_t* list, const std::string& id, const std::string& hash ) noexcept;
}
