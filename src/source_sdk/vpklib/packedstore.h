#pragma once

#include <cstddef>
#include <cstdint>

// a VPK's directory file (docs/re/modpacks.md). the public SDK's packedstore.h has no names for these: they are ours.
namespace p2sr::sdk {

	inline constexpr std::uint32_t vpk_mark{ 0x55aa1234 };

	// the header's size in version 1, which the game reads, and in version 2.
	inline constexpr std::uint32_t vpk_header_v1_size{ 12 };
	inline constexpr std::uint32_t vpk_header_v2_size{ 28 };

	// ends every entry, after its CRC, preload bytes, archive index, offset and length.
	inline constexpr std::uint16_t vpk_entry_end{ 0xffff };

}
