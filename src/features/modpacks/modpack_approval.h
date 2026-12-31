#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// which modpacks Run mode mounts: one that holds only allowed textures, or one approved by its content. that is by a list
// compiled into the client (approved_modpacks.cpp): every file's path and BLAKE3 hash is as listed, or its VPKs are the
// community's verified ones.
namespace p2sr::modpacks {
	// one file of a modpack: its path relative to the modpack's folder as normalize_path spells it (a
	// VPK that is a modpack of its own: its file name), and the BLAKE3 hash of its bytes as 64
	// lowercase hex digits; empty when it couldn't be read. m_crc is a VPK's CRC-32, 0 for any other file.
	struct manifest_file_t {
		std::string   m_path;
		std::string   m_hash;
		std::uint32_t m_crc{ };
	};

	// a modpack's files, sorted by path.
	using manifest_t = std::vector< manifest_file_t >;

	// the BLAKE3 hash, as hex, of a manifest's lines ("<path> <hash>\n" each, in path order): one value
	// that names the modpack's whole content.
	std::string manifest_hash( const manifest_t& manifest );

	// one file of an approved modpack.
	struct approved_file_t {
		const char* m_path;
		const char* m_hash;
	};

	// an approved modpack: its name, for the reason a changed copy isn't approved, and its files in
	// path order.
	struct approved_pack_t {
		const char*            m_name;  // null ends a list
		const approved_file_t* m_files;
		std::size_t            m_count;
	};

	// the client's list (approved_modpacks.cpp).
	const approved_pack_t* approved_modpacks( ) noexcept;

	// whether a modpack named name with this manifest is on list, and if not, why (left empty when it
	// is): "isn't on the approved list", or for a modpack of an approved one's name, the first file
	// that differs.
	bool approved( const approved_pack_t* list, const std::string& name, const manifest_t& manifest, std::string& why );

	// whether a VPK whose bytes have this CRC-32 is one of the community's verified modpacks.
	bool verified_vpk( std::uint32_t crc ) noexcept;

	// whether a modpack is made of verified_vpk( )s, with nothing loose beside them but allowed textures.
	bool verified_pack( const manifest_t& manifest ) noexcept;

	// whether a file a modpack supplies, its path as normalize_path spells it, is on the rules' list of
	// allowed custom textures (allowed_textures.cpp): a modpack of only those needs no approval.
	bool allowed_texture( const std::string& path ) noexcept;

	// a manifest as an entry of approved_modpacks.cpp's list, ready to paste
	// there once the moderators approve the modpack: one line per element.
	std::vector< std::string > approved_entry( const std::string& name, const manifest_t& manifest );
}
