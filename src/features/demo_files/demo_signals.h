#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the player who recorded a coop demo said without words (#856): their
// pings, countdowns and taunts, on the server's clock. docs/re/coop.md ("A
// recorded partner's pings and taunts") has where each comes from: the
// pings the game sent everyone as AddLocator messages, the pointing and
// taunting the server marks on the player's entity, and the taunt's name
// there. a ping the game sent only to the other player has no place in the
// demo, only the moment.
namespace p2sr::demos {
	enum class signal_kind_t : std::uint8_t {
		ping,   // a ping the demo has whole: a countdown, or one with a delay
		point,  // a ping whose place the demo doesn't have
		taunt,
	};

	struct demo_signal_t {
		std::int32_t  m_tick;  // the server's
		signal_kind_t m_kind;
		char          m_name[ 64 ];  // the ping's or the taunt's
		float         m_delay;       // a ping's seconds before it shows
		vector_t      m_position;    // a ping's
		vector_t      m_normal;
	};

	// the AddLocator user message's type: the order server.dll registers it.
	inline constexpr std::uint32_t add_locator_message{ 40 };
	// the recording player's conditions: taunting and pointing.
	inline constexpr std::int64_t condition_taunting{ 1 };
	inline constexpr std::int64_t condition_pointing{ 2 };
	// a ping the demo has whole is the pointing within this many ticks.
	inline constexpr std::int32_t ping_window{ 6 };

	// the recording player's signals, in tick order; empty for a single
	// player demo or one whose messages can't be read. false when the demo
	// isn't a coop one that could be read to its end.
	bool read_signals( const std::uint8_t* bytes, std::size_t size, std::vector< demo_signal_t >& signals );

	// a name the game takes for a ping or a taunt: letters, digits and '_',
	// up to 63.
	bool signal_name( const char* name ) noexcept;
}
