#include "hud_movement.h"

#include "hud_elements.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace p2sr::hud {
	namespace {
		// the movement stats: the jump's values in jump_t's order,
		// then how they show, as the readouts do.
		constexpr option_t jump_table[]{
		    on( "gain", "Speed gain" ),
		    on( "takeoff", "Takeoff speed" ),
		    on( "distance", "Distance" ),
		    on( "height", "Height" ),
		    readout_title,
		    readout_labels,
		    readout_layout,
		};

		constexpr option_t sync_table[]{ readout_title };

		// the sample the editor's preview shows before any jump.
		constexpr jump_t       sample_jump{ 312.0f, 18.0f, 248.6f, 45.3f };
		constexpr std::int32_t sample_sync{ 82 };

		float horizontal_speed( const vector_t& velocity ) noexcept {
			return std::hypot( velocity.m_x, velocity.m_y );
		}

		float horizontal_distance( const vector_t& from, const vector_t& to ) noexcept {
			return std::hypot( to.m_x - from.m_x, to.m_y - from.m_y );
		}
	}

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

		const bool     first  = !m_seen;
		const bool     was_on = m_grounded;
		const vector_t was_at = m_position;
		const float    turn   = first ? 0.0f : yaw_turn( m_yaw, player.m_angles.m_y );
		const float    speed  = horizontal_speed( player.m_velocity );
		m_seen                = true;
		m_tick                = tick;
		m_grounded            = player.m_grounded;
		m_yaw                 = player.m_angles.m_y;
		m_position            = player.m_position;

		if( first )
			return false;

		// back on the ground: the jump is done.
		if( m_jumping && player.m_grounded ) {
			m_jumping = false;
			m_landed  = true;

			const float height = std::max( m_peak - m_takeoff.m_z, 0.0f );
			m_last             = { m_takeoff_speed, m_air_speed - m_takeoff_speed,
			                       horizontal_distance( m_takeoff, player.m_position ), height };
			m_last_sync        = m_sync;

			return true;
		}

		// off the ground going up: a jump (walking off a ledge isn't one).
		const bool takeoff = !m_jumping && was_on && !player.m_grounded && player.m_velocity.m_z > 0.0f;
		if( takeoff ) {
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

		const bool strafing = std::fabs( player.m_side_move ) >= strafe_dead_zone;
		const bool turning  = std::fabs( turn ) > turn_dead_zone;
		if( strafing || turning ) {
			++m_sync.m_counted;

			// yaw grows turning left; a positive side move is to the right.
			if( strafing && turning && ( turn > 0.0f ) == ( player.m_side_move < 0.0f ) )
				++m_sync.m_synced;
		}

		const sync_t& shown_after = sync( );
		return sync_percent( shown_after ) != sync_percent( shown_before );
	}

	bool read_gain( readout_axis_t& shown, float gain, bool known, bool force ) noexcept {
		if( !read_axis( shown, gain, known, 0, force ) )
			return false;

		if( shown.m_steps > 0 ) {
			char number[ sizeof( shown.m_text ) ];
			copy_text( number, shown.m_text );
			shown.m_text[ 0 ] = '+';
			copy_text( shown.m_text + 1, sizeof( shown.m_text ) - 1, number );
		}

		return true;
	}

	bool read_percent( readout_axis_t& shown, std::int32_t percent, bool force ) noexcept {
		if( !read_axis( shown, static_cast< float >( percent ), percent >= 0, 0, force ) )
			return false;

		if( shown.m_steps != no_reading ) {
			const std::size_t length = std::strlen( shown.m_text );
			copy_text( shown.m_text + length, sizeof( shown.m_text ) - length, "%" );
		}

		return true;
	}

	bool show_movement( movement_view_t& view, const jump_t* jump, std::int32_t sync, bool force,
	                    double now ) noexcept {
		const bool  known = jump != nullptr;
		const float values[ jump_value_count ]{ known ? jump->m_gain : 0.0f, known ? jump->m_takeoff_speed : 0.0f,
		                                        known ? jump->m_distance : 0.0f, known ? jump->m_height : 0.0f };
		bool changed = false;

		if( read_gain( view.m_jump[ 0 ], values[ 0 ], known, force ) ) {
			changed          = true;
			view.m_gain_up   = view.m_jump[ 0 ].m_steps > 0;
			view.m_gain_down = view.m_jump[ 0 ].m_steps < 0 && view.m_jump[ 0 ].m_steps != no_reading;
			fit_axis( view.m_jump[ 0 ], now, force );
		}

		for( std::size_t value = 1; value < jump_value_count; ++value ) {
			if( read_axis( view.m_jump[ value ], values[ value ], known, value == 1 ? 0 : 1, force ) ) {
				changed = true;
				fit_axis( view.m_jump[ value ], now, force );
			}
		}

		if( read_percent( view.m_sync, sync, force ) ) {
			changed = true;
			fit_axis( view.m_sync, now, force );
		}

		if( known != view.m_jumped ) {
			changed       = true;
			view.m_jumped = known;
		}

		return changed;
	}

	const option_table_t jump_options{ jump_table, std::size( jump_table ) };
	const option_table_t sync_options{ sync_table, std::size( sync_table ) };

	// one row, so both elements take one of the model's values.
	void Hud::bind_movement( model_binder_t& bind ) {
		m_jumps.clear( );
		m_movement      = { };
		m_movement_live = false;

		const std::size_t jump = offsetof( movement_view_t, m_jump );
		const ui_field_t  fields[]{
            number_text( "gain", jump ),
            number_text( "takeoff", jump + sizeof( readout_axis_t ) ),
            number_text( "distance", jump + 2 * sizeof( readout_axis_t ) ),
            number_text( "height", jump + 3 * sizeof( readout_axis_t ) ),
            number_text( "sync", offsetof( movement_view_t, m_sync ) ),
            number_width( "gain_width", jump ),
            number_width( "takeoff_width", jump + sizeof( readout_axis_t ) ),
            number_width( "distance_width", jump + 2 * sizeof( readout_axis_t ) ),
            number_width( "height_width", jump + 3 * sizeof( readout_axis_t ) ),
            number_width( "sync_width", offsetof( movement_view_t, m_sync ) ),
            { "gain_up", ui_value_t::toggle, offsetof( movement_view_t, m_gain_up ), 0 },
            { "gain_down", ui_value_t::toggle, offsetof( movement_view_t, m_gain_down ), 0 },
            { "jumped", ui_value_t::toggle, offsetof( movement_view_t, m_jumped ), 0 },
        };
		static_assert( jump_value_count == 4, "a field per jump value" );
		bind.list( "movement", fields, &m_movement, m_movement_rows );
	}

	void Hud::push_movement( bool force, bool sample ) {
		const bool    landed = m_jumps.landed( );
		const jump_t* jump   = landed ? &m_jumps.last( ) : sample ? &sample_jump : nullptr;
		if( show_movement( m_movement, jump, landed || !sample ? sync_percent( m_jumps.sync( ) ) : sample_sync, force,
		                   m_clock ) ) {
			push( "movement" );
			m_widths_moved = true;
		}
	}

	void Hud::update_movement( const player_state_t& player, std::int32_t tick ) {
		// nothing at all unless an element shows (in Practice: the practice
		// layout alone shows them); they start afresh each time they come on.
		const bool shown = m_practice_mode && ( element_shown( jump_element ) || element_shown( sync_element ) );
		if( !shown ) {
			m_movement_live = false;
			return;
		}

		const bool start = !m_movement_live;
		if( start )
			m_jumps.clear( );

		m_movement_live = true;

		if( m_jumps.sample( player, tick ) || start )
			push_movement( start, false );
	}
}
