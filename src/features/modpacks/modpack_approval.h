#pragma once

#include <cstddef>
#include <string>
#include <vector>

// which modpacks Run mode mounts (#1013, #1338): any modpack loads in
// Practice; in Run mode one the speedrun moderators approved, or one whose
// every file is a texture on the rules' allowed list. a modpack is
// approved by its content, never by its name: a manifest of every file in
// its folder (or of the VPK that is the modpack, with its archives), each
// file's path and BLAKE3 hash, must be exactly one on the approved list. a file
// changed, added or removed is no longer the approved modpack. the list is
// compiled into the client (approved_modpacks.cpp), so the demos' checksum of
// the client's binaries covers it, as #979's list of first-party mods.
namespace p2sr::modpacks {
	// one file of a modpack: its path relative to the modpack's folder as
	// normalize_path spells it (a VPK that is a modpack of its own: its file
	// name), and the BLAKE3 hash of its bytes as 64 lowercase hex digits; empty
	// when it couldn't be read.
	struct manifest_file_t {
		std::string m_path;
		std::string m_hash;
	};

	// a modpack's files, sorted by path.
	using manifest_t = std::vector< manifest_file_t >;

	// the BLAKE3 hash, as hex, of a manifest's lines ("<path> <hash>\n" each, in
	// path order): one value that names the modpack's whole content.
	std::string manifest_hash( const manifest_t& manifest );

	// one file of an approved modpack.
	struct approved_file_t {
		const char* m_path;
		const char* m_hash;
	};

	// an approved modpack: its name, for the reason a changed copy isn't
	// approved, and its files in path order.
	struct approved_pack_t {
		const char*            m_name;  // null ends a list
		const approved_file_t* m_files;
		std::size_t            m_count;
	};

	// the client's list (approved_modpacks.cpp).
	const approved_pack_t* approved_modpacks( ) noexcept;

	// whether a modpack named name with this manifest is on list, and if not,
	// why not (why is left empty when it is): "isn't on the approved list", or
	// for a modpack of an approved one's name, the first file that differs.
	bool approved( const approved_pack_t* list, const std::string& name, const manifest_t& manifest, std::string& why );

	// whether a file a modpack supplies, its path in the game's layout as
	// normalize_path spells it, is a texture on the rules' list of allowed
	// custom textures (allowed_textures.cpp, #1338): a modpack that supplies
	// only those loads in Run mode without the moderators' approval.
	bool allowed_texture( const std::string& path ) noexcept;

	// a manifest as an entry of approved_modpacks.cpp's list, ready to paste
	// there once the moderators approve the modpack: one line per element.
	std::vector< std::string > approved_entry( const std::string& name, const manifest_t& manifest );
}
