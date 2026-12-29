#pragma once

#include <cstddef>
#include <cstdint>

// what the networked variables' tables on the client, on the server and in a demo share (the public SDK's
// dt_common.h).
namespace p2sr::sdk {

	// what a networked variable is sent as. a flag, a handle and a colour are integers.
	enum SendPropType : std::uint32_t {
		DPT_Int       = 0,
		DPT_Float     = 1,
		DPT_Vector    = 2,
		DPT_VectorXY  = 3,
		DPT_String    = 4,
		DPT_Array     = 5,
		DPT_DataTable = 6,
		DPT_Int64     = 7,
	};

	// how it is packed.
	inline constexpr std::uint32_t SPROP_UNSIGNED{ 1u << 0 };
	inline constexpr std::uint32_t SPROP_COORD{ 1u << 1 };
	inline constexpr std::uint32_t SPROP_NOSCALE{ 1u << 2 };
	inline constexpr std::uint32_t SPROP_NORMAL{ 1u << 5 };
	inline constexpr std::uint32_t SPROP_EXCLUDE{ 1u << 6 };
	inline constexpr std::uint32_t SPROP_INSIDEARRAY{ 1u << 8 };
	inline constexpr std::uint32_t SPROP_COLLAPSIBLE{ 1u << 11 };
	inline constexpr std::uint32_t SPROP_COORD_MP{ 1u << 12 };
	inline constexpr std::uint32_t SPROP_COORD_MP_LOWPRECISION{ 1u << 13 };
	inline constexpr std::uint32_t SPROP_COORD_MP_INTEGRAL{ 1u << 14 };
	inline constexpr std::uint32_t SPROP_CELL_COORD{ 1u << 15 };
	inline constexpr std::uint32_t SPROP_CELL_COORD_LOWPRECISION{ 1u << 16 };
	inline constexpr std::uint32_t SPROP_CELL_COORD_INTEGRAL{ 1u << 17 };
	inline constexpr std::uint32_t SPROP_CHANGES_OFTEN{ 1u << 18 };

	// how many of these flags network protocol 2001 sends.
	inline constexpr std::size_t SPROP_NUMFLAGBITS_NETWORKED{ 19 };

	// the bits of a string's length, and the most letters it can have with its nul.
	inline constexpr std::size_t DT_MAX_STRING_BITS{ 9 };
	inline constexpr std::size_t DT_MAX_STRING_BUFFERSIZE{ 1u << DT_MAX_STRING_BITS };

	// where a variable stands in its class's order, the lowest first: any one, and one that changes often (the Alien
	// Swarm SDK's dt_send.h).
	inline constexpr std::uint32_t SENDPROP_DEFAULT_PRIORITY{ 128 };
	inline constexpr std::uint32_t SENDPROP_CHANGES_OFTEN_PRIORITY{ 64 };

}
