#include "robot_switch.h"

#include "challenge_mode/cm_model.h"
#include "report.h"

#include <cstdio>

// the Switch robot key of splitscreen coop.
namespace p2sr::coop {
	const char* switch_refusal( bool splitscreen, bool loading, run_mode_t mode, bool solo_category ) noexcept {
		if( !splitscreen )
			return "[p2sr] switch robot: only in splitscreen coop, both robots on this computer";

		if( loading )
			return "[p2sr] switch robot: not while the level loads";

		if( mode == run_mode_t::run && !solo_category )
			return "[p2sr] switch robot: in run mode only for Solo Co-op runs; practice mode allows it anywhere";

		return nullptr;
	}

	RobotSwitch::RobotSwitch( ) : SelfAdding{ "robot_switch", stage_t::run } {
	}

	RobotSwitch::~RobotSwitch( ) {
		remove( );
	}

	bool RobotSwitch::install( const robot_switch_sources_t& sources ) {
		if( m_installed )
			return true;

		// every part of it is needed.
		const bool game   = sources.m_events && sources.m_run && sources.m_release;
		const bool level  = sources.m_splitscreen && sources.m_loading;
		const bool robots = sources.m_controlled && sources.m_own && sources.m_run_plays;
		const bool rules  = sources.m_solo_category && sources.m_mode;
		const bool cheats = sources.m_cheats != nullptr;
		if( !game || !level || !robots || !rules || !cheats )
			return false;

		m_sources = sources;

		const auto map_loaded = member_callback< &RobotSwitch::on_map_loaded >;
		m_installed           = sources.m_events->add_listener< map_loaded_event_t >( map_loaded, this );

		return m_installed;
	}

	void RobotSwitch::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_events->remove_listener< map_loaded_event_t >( member_callback< &RobotSwitch::on_map_loaded >,
		                                                           this );
		m_installed = false;
		m_cheats_on = false;
	}

	void RobotSwitch::report( Report& report ) const {
		if( !m_installed ) {
			report.state( "ss_robot_switch", "unavailable" );
			return;
		}

		void* const      context     = m_sources.m_context;
		const bool       splitscreen = m_sources.m_splitscreen( context );
		const bool       loading     = m_sources.m_loading( context );
		const run_mode_t mode        = m_sources.m_mode( context );
		const char*      why         = switch_refusal( splitscreen, loading, mode, m_sources.m_solo_category( context ) );

		// a switch lets go of every held button first.
		report.state( "ss_robot_switch", why ? "blocked" : "ready" );
		report.value( "controls", m_sources.m_controlled( context ) == 0 ? "blue" : "orange" );
		report.value( "own", m_sources.m_own( context ) == 0 ? "blue" : "orange" );
		report.value( "cheats_by_it", m_cheats_on );
	}

	void RobotSwitch::say( const char* why ) {
		if( m_sources.m_print )
			m_sources.m_print( m_sources.m_print_context, why );
	}

	bool RobotSwitch::request( ) {
		if( !m_installed )
			return false;

		// is it allowed here?
		void* const      context     = m_sources.m_context;
		const bool       splitscreen = m_sources.m_splitscreen( context );
		const bool       loading     = m_sources.m_loading( context );
		const run_mode_t mode        = m_sources.m_mode( context );
		const bool       solo        = m_sources.m_solo_category( context );
		if( const char* why = switch_refusal( splitscreen, loading, mode, solo ) ) {
			say( why );
			return false;
		}

		// a run plays on with the player on their own robot, which they still get at its level's start.
		if( m_sources.m_run_plays( context ) && m_sources.m_controlled( context ) == m_sources.m_own( context ) ) {
			say( "[p2sr] switch robot: wait until the takeover gives you the controls" );
			return false;
		}

		// the game's command needs sv_cheats.
		if( !m_sources.m_cheats( context ) ) {
			if( !m_sources.m_run( context, "sv_cheats 1" ) ) {
				say( "[p2sr] switch robot: sv_cheats couldn't be turned on, which the game needs for it" );
				return false;
			}

			m_cheats_on = true;
		}

		// what the robot held stays with it otherwise: let go first.
		m_sources.m_release( context );

		// then the other one.
		const std::int32_t next = m_sources.m_controlled( context ) == 0 ? 1 : 0;
		char               command[ 32 ];
		std::snprintf( command, sizeof( command ), "in_forceuser %d", static_cast< int >( next ) );

		return m_sources.m_run( context, command );
	}

	void RobotSwitch::level_restarts( ) {
		void* const context = m_sources.m_context;

		if( m_installed && m_sources.m_controlled( context ) != m_sources.m_own( context ) )
			m_sources.m_release( context );
	}

	// a map load starts with the first robot again, and turns sv_cheats back off outside coop. the
	// partner isn't known yet at the load, so the map's name decides: every coop map's starts with
	// mp_coop.
	void RobotSwitch::on_map_loaded( const map_loaded_event_t& event ) {
		level_restarts( );

		if( m_sources.m_controlled( m_sources.m_context ) != 0 )
			m_sources.m_run( m_sources.m_context, "in_forceuser 0" );

		if( m_cheats_on && !cm::coop_map( event.m_map ) ) {
			m_sources.m_run( m_sources.m_context, "sv_cheats 0" );
			m_cheats_on = false;
		}
	}
}
