#pragma once

#include "recorded_partner/run_demo.h"
#include "store.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the points of a run a player can take over from: its splits, doors, fizzlers, portals, pickups, portal trips and
// stops. call find_points( ) once the run's demo is read, on the thread that read it, never per frame.
namespace p2sr::takeover {
	// what happens at a point. of two at about the same time, the kind that comes first here is kept.
	enum class point_kind_t : std::uint8_t {
		split,
		door,     // it opens
		fizzler,  // it goes off
		portal,   // the run's player placed one
		pickup,   // they picked something up
		trip,     // the last moment before they went through a portal
		stop,     // they come to a stop
	};

	struct run_point_t {
		std::int32_t m_tick;   // the run's server tick, as a Replay counts them
		std::int32_t m_ticks;  // since the run's start
		point_kind_t m_kind;

		// what a list calls it: "Blue portal", or "Blue portal 2" when the run has several; a split's own name.
		char m_name[ max_store_split_name ];
	};

	// the most points a run has.
	inline constexpr std::size_t max_points{ 32 };

	// points this near each other, in ticks, become one: a third of a second.
	inline constexpr std::int32_t merge_ticks{ static_cast< std::int32_t >( ticks_per_second ) / 3 };

	// no point is nearer to the run's end than this: half a second.
	inline constexpr std::int32_t end_ticks{ static_cast< std::int32_t >( ticks_per_second ) / 2 };

	// how long the player stands still to make a stop, and the speed that still counts as standing, in units a second.
	inline constexpr std::int32_t stop_ticks{ static_cast< std::int32_t >( ticks_per_second ) / 2 };
	inline constexpr float        stop_speed{ 10.0f };

	// the runner has left the start once they are this far from it, in units across: out of the arrival elevator,
	// however far that rode. a stop before then is the start itself, no point.
	inline constexpr float start_reach{ 128.0f };

	// a run's points in the order they happen. final_ticks is the run's time, splits its splits
	// (triggers::replay_splits), none when they aren't known. a run with more than max_points merges points that
	// are further apart.
	std::vector< run_point_t > find_points( const recorded_partner::replay_demo_t& demo, std::int32_t final_ticks,
	                                        const split_t* splits, std::size_t split_count );

	// a player isn't handed over this soon after a portal trip, in ticks: they would still be turned round by it.
	inline constexpr std::int32_t trip_ticks{ 10 };

	// the run's server tick a player takes over on for a point there: the same, or just before a portal trip they
	// have barely come out of.
	std::int32_t takeover_tick( const recorded_partner::replay_demo_t& demo, std::int32_t tick );
}
