#include "run/start_moment.h"

#include "text.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace p2sr::instant_restart {
	namespace {
		// no elevator or lift lets the player this far from the spawn.
		constexpr float free_distance{ 48.0f };

		// over the ground: an elevator moves the player only up and down.
		float walked( const vector_t& from, const vector_t& to ) noexcept {
			return std::hypot( to.m_x - from.m_x, to.m_y - from.m_y );
		}

		bool ends_with( std::string_view text, std::string_view end ) noexcept {
			return text.size( ) >= end.size( ) && text.substr( text.size( ) - end.size( ) ) == end;
		}
	}

	// the game's maps write an input's name in any case.
	bool lets_go( const entity_input_event_t& event ) noexcept {
		const std::string_view target{ event.m_target_name };
		const char* const      input = event.m_input_name;

		// the arrival elevator's door.
		if( equal_without_case( input, "Trigger" ) )
			return ends_with( target, "arrival_elevator-open" );

		// old Aperture's lift.
		if( equal_without_case( input, "Open" ) )
			return target.find( "entrance_lift_door" ) != target.npos && ends_with( target, "_movelinear" );

		// a view that froze the player.
		return equal_without_case( input, "Disable" ) && std::string_view{ event.m_class_name } == "point_viewcontrol";
	}

	void StartMoment::forget( ) noexcept {
		m_ticks    = unknown;
		m_watching = false;
	}

	void StartMoment::watch( bool drops ) noexcept {
		m_watching = true;
		m_drops    = drops;
		m_spawned  = false;
		m_run_tick = unknown;
	}

	void StartMoment::stop( ) noexcept {
		m_watching = false;
	}

	void StartMoment::frame( const player_state_t& player, std::int32_t spawn_tick ) noexcept {
		if( !m_watching || !player.m_known )
			return;

		// the player came in.
		if( !m_spawned ) {
			m_spawned    = true;
			m_spawn_tick = spawn_tick;
			m_spawn      = player.m_position;
			m_last       = player.m_position;

			return;
		}

		// the game puts a robot in its tube before it drops.
		if( m_drops )
			return;

		// that far in one frame is a teleport, which says nothing about this start.
		if( walked( m_last, player.m_position ) >= free_distance ) {
			stop( );
			return;
		}

		m_last = player.m_position;

		// they walked away, so nothing held them.
		if( walked( m_spawn, player.m_position ) >= free_distance )
			found( 0 );
	}

	void StartMoment::input( const entity_input_event_t& event ) noexcept {
		if( m_watching && m_spawned && !m_drops && lets_go( event ) )
			found( event.m_tick - m_spawn_tick );
	}

	void StartMoment::run_started( std::int32_t tick ) noexcept {
		if( m_watching && m_drops )
			m_run_tick = tick;
	}

	void StartMoment::drop( std::int32_t tick ) noexcept {
		if( !m_watching || !m_spawned || !m_drops )
			return;

		m_run_ticks = ( m_run_tick != unknown ? m_run_tick : tick ) - m_spawn_tick;
		found( tick - m_spawn_tick );
	}

	void StartMoment::found( std::int32_t ticks ) noexcept {
		m_ticks    = ticks;
		m_watching = false;
	}

	std::int32_t landing_ticks( std::int32_t moment, std::int32_t lead ) noexcept {
		return ( std::max )( moment - lead, 0 );
	}
}
