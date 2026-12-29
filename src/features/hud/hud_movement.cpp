#include "hud_movement.h"

#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace p2sr::hud {
	std::int32_t sync_percent( const sync_t& sync ) noexcept {
		if( sync.m_counted <= 0 )
			return -1;

		return static_cast< std::int32_t >( std::lround( 100.0 * sync.m_synced / sync.m_counted ) );
	}

	float yaw_turn( float before, float after ) noexcept {
		return static_cast< float >( std::remainder( static_cast< double >( after ) - before, 360.0 ) );
	}

	void JumpTracker::clear( ) noexcept {
		*this = JumpTracker{ };
	}

	bool JumpTracker::sample( const player_state_t& player, std::int32_t tick ) noexcept {
		// the same tick again.
		if( m_seen && player.m_known && tick == m_tick )
			return false;

		// nothing to follow, or time went back: start over from this tick.
		if( !player.m_known || ( m_seen && tick < m_tick ) ) {
			const bool dropped = m_jumping && m_sync.m_counted > 0;
			m_jumping          = false;
			m_seen             = player.m_known;
			m_tick             = tick;
			m_grounded         = player.m_grounded;
			m_yaw              = player.m_angles.m_y;
			m_position         = player.m_position;

			return dropped;
		}

		// how the player moved since the last tick.
		const bool     first  = !m_seen;
		const bool     was_on = m_grounded;
		const vector_t was_at = m_position;
		const float    turn   = first ? 0.0f : yaw_turn( m_yaw, player.m_angles.m_y );
		const float    speed  = across( player.m_velocity );

		// remember this tick for the next.
		m_seen     = true;
		m_tick     = tick;
		m_grounded = player.m_grounded;
		m_yaw      = player.m_angles.m_y;
		m_position = player.m_position;

		if( first )
			return false;

		// back on the ground: the jump is done.
		if( m_jumping && player.m_grounded ) {
			m_jumping = false;
			m_landed  = true;

			// what the jump came to.
			m_last.m_takeoff_speed = m_takeoff_speed;
			m_last.m_gain          = m_air_speed - m_takeoff_speed;
			m_last.m_distance      = across( m_takeoff, player.m_position );
			m_last.m_height        = std::max( m_peak - m_takeoff.m_z, 0.0f );
			m_last_sync            = m_sync;

			return true;
		}

		// off the ground going up: a jump (walking off a ledge isn't one).
		const bool left_ground = was_on && !player.m_grounded;
		if( !m_jumping && left_ground && player.m_velocity.m_z > 0.0f ) {
			m_jumping       = true;
			m_takeoff       = was_at;
			m_takeoff_speed = speed;
			m_peak          = player.m_position.m_z;
			m_sync          = { };
		}

		if( !m_jumping )
			return false;

		// a tick in the air, the takeoff's included.
		const sync_t shown_before = sync( );
		m_peak                    = std::max( m_peak, player.m_position.m_z );
		m_air_speed               = speed;

		// did the view turn the way the strafe key pushed?
		const bool strafing = std::fabs( player.m_side_move ) >= strafe_dead_zone;
		const bool turning  = std::fabs( turn ) > turn_dead_zone;
		if( strafing || turning ) {
			++m_sync.m_counted;

			// yaw grows turning left; a positive side move is to the right.
			if( strafing && turning && ( turn > 0.0f ) == ( player.m_side_move < 0.0f ) )
				++m_sync.m_synced;
		}

		// does the sync shown read differently now?
		const sync_t& shown_after = sync( );
		return sync_percent( shown_after ) != sync_percent( shown_before );
	}

	bool read_gain( readout_axis_t& shown, float gain, bool known ) noexcept {
		if( !read_axis( shown, gain, known, 0 ) )
			return false;

		// a gain gets its plus sign.
		if( shown.m_steps > 0 ) {
			char number[ sizeof( shown.m_text ) ];
			copy_text( number, shown.m_text );
			shown.m_text[ 0 ] = '+';
			copy_text( shown.m_text + 1, sizeof( shown.m_text ) - 1, number );
		}

		return true;
	}

	bool read_percent( readout_axis_t& shown, std::int32_t percent ) noexcept {
		if( !read_axis( shown, static_cast< float >( percent ), percent >= 0, 0 ) )
			return false;

		if( shown.m_steps != no_reading ) {
			const std::size_t length = std::strlen( shown.m_text );
			copy_text( shown.m_text + length, sizeof( shown.m_text ) - length, "%" );
		}

		return true;
	}
}
