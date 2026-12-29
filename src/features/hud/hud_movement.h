#pragma once

#include "game_state.h"
#include "hud_readouts.h"

#include <cstdint>

// what hud_jump_stats.h and hud_strafe_sync.h show: each jump's speed gain, distance and height, and how much of the time
// in the air the view turned the way the strafe key pushed. worked out from the game state's ticks. pure functions and
// plain data, so the tests feed it recorded ticks.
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
		// the player's state at a tick. an unknown player, or a tick before the last one (a load, a demo seeking
		// back), drops a jump in the air unfinished. true when what the stats show changed: a jump finished, or the
		// sync shown moved.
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

	// a speed change as shown: whole units, "+" before a gain ("+18", "-7", "0"); the em dash when not known. like
	// read_axis: true, and formatted, only when it reads differently.
	bool read_gain( readout_axis_t& shown, float gain, bool known ) noexcept;

	// a percentage as shown: "82%"; the em dash for -1.
	bool read_percent( readout_axis_t& shown, std::int32_t percent ) noexcept;
}
