#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>

// one networked value as a send prop packs it, and how an update says which
// prop comes next; for demo_entities.h's own files only.
namespace p2sr::demos {
	// a send prop's flags (19 bits in network protocol 2001).
	inline constexpr std::uint32_t flag_unsigned      = 1u << 0;
	inline constexpr std::uint32_t flag_coord         = 1u << 1;
	inline constexpr std::uint32_t flag_no_scale      = 1u << 2;
	inline constexpr std::uint32_t flag_normal        = 1u << 5;
	inline constexpr std::uint32_t flag_exclude       = 1u << 6;
	inline constexpr std::uint32_t flag_inside_array  = 1u << 8;
	inline constexpr std::uint32_t flag_collapsible   = 1u << 11;
	inline constexpr std::uint32_t flag_coord_mp      = 1u << 12;
	inline constexpr std::uint32_t flag_coord_mp_low  = 1u << 13;
	inline constexpr std::uint32_t flag_coord_mp_int  = 1u << 14;
	inline constexpr std::uint32_t flag_cell          = 1u << 15;
	inline constexpr std::uint32_t flag_cell_low      = 1u << 16;
	inline constexpr std::uint32_t flag_cell_int      = 1u << 17;
	inline constexpr std::uint32_t flag_changes_often = 1u << 18;
	inline constexpr std::size_t   flag_bits{ 19 };

	// reads one prop's value; false for a type it doesn't know.
	bool read_prop( message_bits_t& bits, const send_prop_t& prop, prop_value_t& value ) noexcept;

	// which prop follows the last one in an update; -1 at its end. new_way:
	// the update starts with the bit for short steps.
	std::int32_t read_field( message_bits_t& bits, std::int32_t last, bool new_way ) noexcept;
}
