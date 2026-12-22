#include "robot_switch.h"

#include <cstdio>
#include <cstring>

namespace p2sr::coop {
	const char* switch_refusal( bool splitscreen, run_mode_t mode, bool solo_category ) noexcept {
		if( !splitscreen )
			return "[p2sr] switch robot: only in splitscreen coop, both robots on this computer";
		if( mode == run_mode_t::run && !solo_category )
			return "[p2sr] switch robot: in run mode only for Solo Co-op runs; practice mode allows it anywhere";
		return nullptr;
	}

	RobotSwitch::~RobotSwitch( ) {
		remove( );
	}

	bool RobotSwitch::install( const robot_switch_sources_t& sources ) {
		if( m_installed )
			return true;
		if( !sources.m_events || !sources.m_run || !sources.m_splitscreen || !sources.m_solo_category ||
		    !sources.m_mode || !sources.m_cheats || !sources.m_release )
			return false;

		m_sources   = sources;
		m_installed = sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this );
		return m_installed;
	}

	void RobotSwitch::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_events->remove_listener< map_loaded_event_t >( &on_map_loaded, this );
		m_installed = false;
		m_user      = 0;
		m_cheats_on = false;
	}

	void RobotSwitch::say( const char* why ) {
		if( m_sources.m_print )
			m_sources.m_print( m_sources.m_print_context, why );
	}

	bool RobotSwitch::request( ) {
		if( !m_installed )
			return false;

		void* const context = m_sources.m_context;
		if( const char* why = switch_refusal( m_sources.m_splitscreen( context ), m_sources.m_mode( context ),
		                                      m_sources.m_solo_category( context ) ) ) {
			say( why );
			return false;
		}
		if( !m_sources.m_cheats( context ) ) {
			if( !m_sources.m_run( context, "sv_cheats 1" ) ) {
				say( "[p2sr] switch robot: sv_cheats couldn't be turned on, which the game needs for it" );
				return false;
			}
			m_cheats_on = true;
		}

		// what the robot held stays with it otherwise: let go first.
		m_sources.m_release( context );
		const std::int32_t next = m_user == 0 ? 1 : 0;
		char               command[ 32 ];
		std::snprintf( command, sizeof( command ), "in_forceuser %d", static_cast< int >( next ) );
		if( !m_sources.m_run( context, command ) )
			return false;

		m_user = next;
		return true;
	}

	// a map load starts with the first robot again, as a new splitscreen
	// game does; a map that isn't coop puts sv_cheats back off if the key
	// turned it on. the partner isn't known yet at the load, so the map's
	// name decides: every coop map's starts with mp_coop.
	void RobotSwitch::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto&       robot  = *static_cast< RobotSwitch* >( context );
		void* const caller = robot.m_sources.m_context;
		if( robot.m_user != 0 )
			robot.m_sources.m_run( caller, "in_forceuser 0" );
		robot.m_user = 0;
		if( robot.m_cheats_on && ( !event.m_map || std::strncmp( event.m_map, "mp_coop", 7 ) != 0 ) ) {
			robot.m_sources.m_run( caller, "sv_cheats 0" );
			robot.m_cheats_on = false;
		}
	}
}
