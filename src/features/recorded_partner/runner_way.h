#pragma once

#include "demo_files/demo_robot_track.h"
#include "demos/demo_values.h"
#include "game_state.h"

#include <cstdint>
#include <vector>

// where the run's runner (their moments) was with the partner on a tick of its track, and whether ours is
// as far: in_time is the question the body and the ties ask. nothing in it allocates.
namespace p2sr::recorded_partner {
	// the runner is in place this near a place of the run's runner.
	inline constexpr float ready_reach{ 128.0f };

	// between their packets too: they are up to 11 ticks apart. on a trip they are on the way into the
	// one portal, then on from the other. false off their track.
	bool runner_place( const std::vector< demos::track_moment_t >& moments, std::int32_t tick,
	                   vector_t& place ) noexcept;
	// the last tick up to one that a packet of theirs is of: how far along they
	// were is only known there. the tick itself off their track.
	std::int32_t known_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept;
	// and how far a place is from there; the largest float off their track.
	float away_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick,
	               const vector_t& place ) noexcept;

	// the place is within reach of one a robot had from one tick to another
	// (its moments): a person waits where the run's robot went, not where it
	// was as the wait began.
	bool was_near( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t to,
	               const vector_t& place, float reach ) noexcept;

	// how long a robot hasn't moved when it is still.
	inline constexpr std::int32_t still_ticks{ 10 };

	// a robot (its moments) hadn't moved for still_ticks up to a tick. off the ground that is no jump, whose top it is
	// only a moment at: it hangs in a funnel, or stands in a portal's hole.
	bool was_still( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept;

	// the tick of the partner's track at which the run's runner was where ours
	// is: the nearest place of the first stretch between two ticks that is in
	// ready_reach of them, the last of equal ones. -1 for none.
	std::int32_t along( const std::vector< demos::track_moment_t >& moments, std::int32_t first, std::int32_t last,
	                    const vector_t& place ) noexcept;

	// a place is on the run's runner's way from one tick to another, and not on
	// their way there, where it may come by near it: up to a second before they
	// were nowhere nearer to it, by more than spare.
	bool got_to( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t last,
	             const vector_t& place, float spare ) noexcept;

	// the runner got to where the run's was from a tick to a last one, or is less
	// than slack ticks behind it at the first, and then doesn't stand if the run's was
	// moving: what the partner does at that tick isn't that much too early for them.
	bool in_time( const std::vector< demos::track_moment_t >& moments, std::int32_t tick, std::int32_t last,
	              std::int32_t slack, const player_state_t& runner ) noexcept;
}
