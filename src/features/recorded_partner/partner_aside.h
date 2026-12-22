#pragma once

#include "partner_body.h"

#include <cstdint>

// the partner beside its path (docs/recorded_partner.md, "Beside its
// path"): the runner's portal is on the recorded wall, floor or ceiling, but
// further along it than the run's opening. the partner walks beside its path to
// where the portal is, comes out of where the other one is, and walks back. the
// place it is at is its recorded one and an offset, always level, which changes by
// walk_step a tick at most. pure: it asks our game through body_world_t only, and
// nothing in it allocates.
namespace p2sr::recorded_partner {
	// the game's walking speed, a tick.
	inline constexpr float walk_step{ 175.0f / 60.0f };
	// one that stands before a portal asks for its way again this often, in server ticks.
	inline constexpr std::int32_t ask_again{ 30 };

	// the next portal trip of the track.
	struct trip_t {
		const body_item_t* m_item{ };      // null: none
		std::int32_t       m_until{ -1 };  // m_clear_after of the trip behind it
		vector_t           m_in{ };        // how far the live entry is beside the recorded one
		vector_t           m_out{ };       // and the live exit
		bool               m_there{ };     // a pair serves it, or a moved one
	};

	struct aside_step_t {
		vector_t m_off;    // the offset after the step
		bool     m_walks;  // the track stands and the partner walks: there is too little time on the way
	};

	trip_t next_trip( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;

	// the offset the step from a tick to the next ends at: as late as walking
	// speed allows it is trip.m_in where the body is last clear of the entry's
	// plane, and 0 where it shoots or uses something before that.
	aside_step_t aside_step( const replay_demo_t& demo, std::int32_t tick, const vector_t& off,
	                         const trip_t& trip ) noexcept;

	// the whole way from there through the next trip and back onto the path is
	// free. where it isn't, stop says what is wrong at which tick, for the log.
	bool way_free( const replay_demo_t& demo, std::int32_t tick, vector_t off, const body_world_t& world,
	               way_stop_t* stop = nullptr ) noexcept;

	// what the partner on a tick of its track does about its offset on the step to
	// the next: go, stand (aside: it walks; portals: before a trip it can't make) or, in
	// the air, release. fills the world's m_aside and m_way_free for next_step.
	body_step_t go_aside( const replay_demo_t& demo, std::int32_t tick, std::int32_t server_tick, aside_state_t& state,
	                      body_world_t& world ) noexcept;
}
