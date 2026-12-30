#include "split_triggers.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "console.h"
#include "report.h"
#include "run/timer.h"
#include "trigger_tools.h"
#include "ui.h"

#include <cstdio>

namespace p2sr::triggers {

	SplitTriggers::SplitTriggers( ) : Feature{ "triggers", "split chambers with mtriggers (custom split triggers)" } {
		row( "Triggers", "Split triggers", "Splits a chamber where the set for its map says." );
		needs< timer::Timer >( );
	}

	void SplitTriggers::install( ) {
		// rules name a robot, so the matcher needs to know whose the player's is.
		const robot_source_t robot{ engine_callback< &EngineBridge::robot >, &client( ) };

		const bool matches = m_matcher.install( events( ), timer_listener( get< timer::Timer >( ) ), robot );

		// switched off it hears the maps too: then none has a set.
		const bool follows =
		    events( ).add_listener< map_loaded_event_t >( member_callback< &SplitTriggers::on_map_loaded >, this );

		if( !matches || !follows )
			fail( "there is no room for its listeners" );
	}

	void SplitTriggers::remove( ) {
		m_matcher.remove( );
	}

	// the matcher has no switch: off, it holds no set, and the next map load reads one again.
	void SplitTriggers::set_enabled( bool enabled ) {
		if( !enabled )
			m_matcher.clear( );
	}

	std::string SplitTriggers::status( ) const {
		const char* const set = m_matcher.status( );

		return std::string{ "triggers: " } + ( set[ 0 ] ? set : "no map loaded" );
	}

	void SplitTriggers::report( Report& report ) const {
		const char* word = "no_set";

		if( !on( ) )
			word = state_word( );
		else if( m_matcher.running( ) )
			word = "matching";
		else if( m_matcher.active( ) )
			word = "waiting";

		report.state( "triggers", word );
		report.value( "set", m_matcher.origin( ) );
		report.value( "digest", m_matcher.digest( ) );
	}

	void SplitTriggers::reload( ) {
		load( client( ).game_state( ).m_map );
		get< TriggerTools >( ).refresh_view( );
	}

	void SplitTriggers::on_map_loaded( const map_loaded_event_t& event ) {
		load( event.m_map );
	}

	// reads the map's set from the disk, so never during the level.
	void SplitTriggers::load( const char* map ) {
		const char* const user_data = client( ).user_data( ).c_str( );
		const bool        coop      = client( ).game_state( ).m_coop_role != coop_role_t::none;

		if( m_matcher.load_map( user_data, on( ) ? map : nullptr, coop, timer::cm_category ) )
			return;

		// a broken file is the player's to fix, so they hear about it.
		console_print( "[p2sr] triggers: %s\n", m_matcher.status( ) );

		char toast[ 192 ];
		std::snprintf( toast, sizeof( toast ), "This map's split triggers couldn't be read: %s", m_matcher.status( ) );
		ui( ).toast( toast, toast_t::warning );
	}
}
