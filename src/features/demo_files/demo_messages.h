#pragma once

#include "demo_bits.h"

#include <cstddef>
#include <cstdint>

// the network messages in a demo's packet and sign-on frames, network
// protocol 2001. each starts with a 6-bit type; docs/re/coop.md
// ("Reading a coop demo's messages") has every type's layout, from
// engine.dll's readers. for the files in this folder only.
namespace p2sr::demos {
	// the bits of a message's type, and of the server info's fields before the player's slot (docs/re/ghost.md).
	inline constexpr std::size_t message_type_bits{ 6 };
	inline constexpr std::size_t bits_before_slot{ 162 };

	enum net_message_type_t : std::uint32_t {
		net_tick                = 4,
		net_server_info         = 8,
		net_print               = 16,
		net_create_string_table = 12,
		net_update_string_table = 13,
		net_user_message        = 23,
		net_packet_entities     = 26,
	};

	// what a message holds that a reader needs; the rest is skipped.
	struct net_message_t {
		std::uint32_t m_type;

		// a tick's: the server's.
		std::uint32_t m_tick;

		// a server info's: the recording player's slot, the most players, the tick's length.
		std::uint32_t m_slot;
		std::uint32_t m_players;
		float         m_tick_interval;

		// a user message's type (the order server.dll registers them).
		std::uint32_t m_user_type;

		// how many entities, or a string table's entries, there can be and
		// how many changed; and whether entities change an earlier packet's.
		std::uint32_t m_max_entries;
		std::uint32_t m_updated;
		bool          m_delta;

		// a string table's: a created one's name, an updated one's place in the
		// order they were created, and whether its entries' data has a fixed size.
		char          m_table_name[ 32 ];
		std::uint32_t m_table;
		bool          m_fixed_size;

		// a user message's, the changed entities' or a string table's entries' bits.
		message_bits_t m_data;
	};

	// returns false to stop the walk.
	using net_visit_fn_t = bool ( * )( void* context, const net_message_t& message );

	// calls visit for each message of a packet's or sign-on's body. false
	// for a body whose messages can't all be read: an unknown type, or one
	// that runs past the end.
	bool walk_messages( const std::uint8_t* body, std::size_t size, net_visit_fn_t visit, void* context );

	// the whole-number base 2 logarithm: how the game sizes an index's bits
	// (one more than this).
	std::uint32_t floor_log2( std::uint32_t value ) noexcept;
}
