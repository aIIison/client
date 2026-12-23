#include "run/start_moment.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace p2sr::instant_restart {
	namespace {
		// no elevator or lift lets the player this far from the spawn.
		constexpr float free_distance{ 48.0f };

		bool ends_with( std::string_view text, std::string_view end ) noexcept {
			return text.size( ) >= end.size( ) && text.substr( text.size( ) - end.size( ) ) == end;
		}
	}

	bool lets_go( const entity_input_event_t& event ) noexcept {
		const std::string_view target{ event.m_target_name };
		const std::string_view input{ event.m_input_name };

		// the arrival elevator's door.
		if( input == "Trigger" )
			return ends_with( target, "arrival_elevator-open" );

		// old Aperture's lift.
		if( input == "Open" )
			return target.find( "entrance_lift_door" ) != target.npos && ends_with( target, "_movelinear" );

		// a view that froze the player.
		return input == "Disable" && std::string_view{ event.m_class_name } == "point_viewcontrol";
	}

	void StartMoment::forget( ) noexcept {
		m_ticks    = unknown;
		m_watching = false;
	}

	void StartMoment::watch( ) noexcept {
		m_watching = true;
		m_spawned  = false;
	}

	void StartMoment::stop( ) noexcept {
		m_watching = false;
	}

	void StartMoment::frame( const game_state_t& state ) noexcept {
		const player_state_t& player = state.m_player;
		if( !m_watching || !player.m_known )
			return;

		// the player came in.
		if( !m_spawned ) {
			m_spawned    = true;
			m_spawn_tick = state.m_tick;
			m_spawn      = player.m_position;

			return;
		}

		// they walked away, so nothing held them. an elevator moves them only up and down.
		const float east  = player.m_position.m_x - m_spawn.m_x;
		const float north = player.m_position.m_y - m_spawn.m_y;

		if( std::hypot( east, north ) >= free_distance )
			found( 0 );
	}

	void StartMoment::input( const entity_input_event_t& event ) noexcept {
		if( m_watching && m_spawned && lets_go( event ) )
			found( event.m_tick - m_spawn_tick );
	}

	void StartMoment::found( std::int32_t ticks ) noexcept {
		m_ticks    = ticks;
		m_watching = false;
	}

	std::int32_t landing_ticks( std::int32_t moment, std::int32_t lead ) noexcept {
		return ( std::max )( moment - lead, 0 );
	}
}
