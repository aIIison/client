#pragma once

#include "game_state.h"
#include "partner_relations.h"

#include <cstdint>
#include <vector>

// what a press of the partner's drops for the player: a cube or a ball out of a dropper, in the run and in our game
// (docs/recorded_partner.md, "The player's next try").
namespace p2sr::recorded_partner {
	struct next_try_t;
	struct replay_demo_t;

	// what the run's runner took out of a dropper that a press of the partner's set off, added to its touches.
	void add_given( const replay_demo_t& demo, std::vector< touch_t >& touches );

	// the tick an object of the run was no more; the largest one when it stayed.
	std::int32_t given_ended( const replay_demo_t& demo, const touch_t& touch ) noexcept;

	// ours of the run's object of an entity falls.
	void drop_given( const replay_demo_t& demo, std::int32_t entity, std::int32_t ours, next_try_t& next ) noexcept;

	// one that they catch as it comes by went by without them: it lies at a place now, at a tick of the partner's track.
	bool not_caught( const touch_t& touch, std::int32_t track, const vector_t& place ) noexcept;

	// they take one of ours where they stand.
	void take_given( const replay_demo_t& demo, const player_state_t& runner, std::int32_t ours,
	                 next_try_t& next ) noexcept;
}
