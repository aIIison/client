#pragma once

#include "game_state.h"
#include "hud_readouts.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the practice HUD's movement stats (#615): each jump's speed gained or lost
// in the air, its distance and height, and the strafe sync, how much of the
// time in the air the view turned the way the strafe key pushed. Worked out
// from the game state's ticks, so it needs no hook. Pure functions and plain
// data with fixed storage, so the tests feed it recorded ticks.
namespace p2sr::hud {
	// a strafe key counts as held past this share of the analog side move.
	inline constexpr float strafe_dead_zone{ 0.1f };

	// a view turn smaller than this, in degrees, is no turn.
	inline constexpr float turn_dead_zone{ 1e-4f };

	// one finished jump: from the last tick on the ground before the player
	// left it going up, to the first tick back on the ground.
	struct jump_t {
		float m_takeoff_speed;  // horizontal speed on the first tick in the air, u/s
		float m_gain;           // horizontal speed on the last tick in the air minus m_takeoff_speed
		float m_distance;       // horizontal units from where the player left the ground to where they landed
		float m_height;         // the highest point in the air above where they left the ground
	};

	// a jump's strafe sync: of the ticks in the air where a strafe key was
	// held or the view turned, those where both happened the same way
	// (turning left with the left key, right with the right).
	struct sync_t {
		std::int32_t m_synced;
		std::int32_t m_counted;
	};

	// the sync in percent, rounded; -1 without a counted tick.
	std::int32_t sync_percent( const sync_t& sync ) noexcept;

	// a yaw change from before to after in degrees, the short way round:
	// -180 to 180, positive turning left.
	float yaw_turn( float before, float after ) noexcept;

	// follows the player's jumps one tick at a time. a frame that sees the
	// same tick again changes nothing, so it can be fed every frame.
	class JumpTracker {
	public:
		// the player's state at a tick. an unknown player, or a tick before
		// the last one (a load, a demo seeking back), drops a jump in the
		// air unfinished. true when what the stats show changed: a jump
		// finished, or the sync shown moved.
		bool sample( const player_state_t& player, std::int32_t tick ) noexcept;

		// forgets every jump: a new level, or the stats coming on.
		void clear( ) noexcept;

		// a jump finished since the last clear( ), and the last one.
		bool landed( ) const noexcept {
			return m_landed;
		}

		const jump_t& last( ) const noexcept {
			return m_last;
		}

		// the sync of the jump in the air once it counted a tick, else of the last jump.
		const sync_t& sync( ) const noexcept {
			return m_jumping && m_sync.m_counted > 0 ? m_sync : m_last_sync;
		}

		bool jumping( ) const noexcept {
			return m_jumping;
		}

	private:
		// the previous tick seen.
		bool         m_seen{ };
		std::int32_t m_tick{ };
		bool         m_grounded{ };
		float        m_yaw{ };
		vector_t     m_position{ };

		// the jump in the air: where it left the ground, its takeoff speed,
		// the highest point so far, the speed on its last tick in the air.
		bool     m_jumping{ };
		vector_t m_takeoff{ };
		float    m_takeoff_speed{ };
		float    m_peak{ };
		float    m_air_speed{ };
		sync_t   m_sync{ };

		bool   m_landed{ };
		jump_t m_last{ };
		sync_t m_last_sync{ };
	};

	// a speed change as shown: whole units, "+" before a gain ("+18", "-7",
	// "0"); the em dash when not known. like read_axis: formatted only when
	// the number shown changed (or force).
	bool read_gain( readout_axis_t& shown, float gain, bool known, bool force ) noexcept;

	// a percentage as shown: "82%"; the em dash for -1.
	bool read_percent( readout_axis_t& shown, std::int32_t percent, bool force ) noexcept;

	// the jump's values the jump stats element shows, in jump_t's order:
	// gain, takeoff speed, distance, height.
	inline constexpr std::size_t jump_value_count{ 4 };

	// what both elements show: one row, which the HUD's model binds as a
	// list so the two elements take one of its values.
	struct movement_view_t {
		std::array< readout_axis_t, jump_value_count > m_jump{ };
		readout_axis_t                                 m_sync{ };
		bool                                           m_gain_up{ };    // the gain shown is a gain
		bool                                           m_gain_down{ };  // or a loss
		bool                                           m_jumped{ };     // a jump is shown: the values have their units (#875)
	};

	// the view of a jump (null before the first) and a sync percentage (-1
	// for none): speeds in whole units, distance and height to a tenth.
	// true when anything shown changed (everything is formatted with force).
	// each value's width (#1206) follows its text, at now; at once with force.
	bool show_movement( movement_view_t& view, const jump_t* jump, std::int32_t sync, bool force, double now = 0.0 ) noexcept;
}
