#include "map_start.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "cm_maps.h"
#include "console.h"
#include "game_maps.h"
#include "menus/game_menu.h"
#include "preflight_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "restart.h"
#include "text.h"
#include "workshop/local_maps.h"

#include <cstring>
#include <string>

namespace p2sr::map_start {
	namespace {
		// an official map; challenge mode has only its chambers.
		bool can_start( const char* map, bool challenge ) {
			if( !map )
				return false;

			// every chamber is official.
			if( find_cm_map( map ) )
				return true;

			// so are the maps between them, but they have no challenge mode.
			return !challenge && find_transition_map( map );
		}

		bool same_map( const char* map, const char* other ) {
			return map && std::strcmp( map, other ) == 0;
		}
	}

	// -- in --

	MapStart::MapStart( ) : SelfAdding{ "map_start", stage_t::fullgame } {
	}

	void MapStart::install( ) {
		m_map[ 0 ] = '\0';

		listen< &MapStart::on_map_loaded >( );
		listen< &MapStart::on_level_start >( );
		listen< &MapStart::on_frame >( );
	}

	// -- starting a map --

	bool MapStart::start_map( const char* map, bool challenge ) {
		// is it an official map, or a workshop map on this PC? those have no challenge mode either.
		if( !can_start( map, challenge ) && ( challenge || !get< workshop::LocalMaps >( ).here( map ) ) )
			return false;

		EngineBridge& engine = game( );
		const bool    coop   = get< workshop::LocalMaps >( ).for_two( map );

		// a coop map never starts in single player.
		if( coop && !partner_ready( ) )
			return false;

		get< restart::Restart >( ).drop( );
		m_after_online.clear( );

		// the game's own challenge mode session keeps challenge mode on by itself.
		if( !coop && challenge && engine.start_challenge_mode( map ) ) {
			forget_start_map( );
			return true;
		}

		// changelevel looks for the map before its load begins.
		if( coop )
			engine.search_paths( ).change_level( map );

		// changelevel keeps the partner. alone, the map is left first: a map command
		// straight from a challenge mode session ends in a fatal error in client.dll.
		const std::string name{ map };
		const bool        loads = coop ? engine.run_command( ( "changelevel " + name ).c_str( ) ) : leave_for( "map " + name );
		if( !loads )
			return false;

		// a level load resets challenge mode, so its start sets it (on_level_start).
		copy_text( m_map, map );
		m_challenge = challenge;

		// a coop map's end flags need it before the level spawns.
		engine.challenge_at_level_init( coop ? map : nullptr, challenge );
		return true;
	}

	// only the host starts a coop map, with its partner there.
	bool MapStart::partner_ready( ) const {
		const coop_role_t    role    = client( ).game_state( ).m_coop_role;
		const coop_partner_t partner = game( ).coop_partner( );

		return cm::coop_partner_ready( role, partner );
	}

	bool MapStart::start_solo_coop( const char* map, bool challenge ) {
		const workshop::LocalMaps& maps = get< workshop::LocalMaps >( );

		if( !map || !maps.for_two( map ) )
			return false;

		// a workshop map has no challenge mode, and its file may be gone.
		const bool official = cm::coop_map( map );
		if( !official && ( challenge || !maps.here( map ) ) )
			return false;

		const game_state_t& state = client( ).game_state( );

		// a Solo Co-op session changes its level: leaving it first loads the map and never joins it.
		if( state.m_map[ 0 ] && state.m_splitscreen )
			return get< menu::GameMenu >( ).resume_game( ) && start_map( map, challenge );

		get< restart::Restart >( ).drop( );
		m_after_online.clear( );

		// any other session is left first, as in start_map.
		if( !leave_for( std::string{ "ss_map " } + map ) )
			return false;

		// challenge mode is set once the level starts, and before it spawns for the end flags.
		copy_text( m_map, map );
		m_challenge = challenge;
		game( ).challenge_at_level_init( map, challenge );

		return true;
	}

	// the end of an online session disconnects once more, after this line, and would stop the new map too
	// (docs/re/coop.md). so from an online level it loads once the game is at its menu.
	bool MapStart::leave_for( const std::string& load ) {
		if( !client( ).game_state( ).online_coop( ) )
			return client( ).run_command( ( "disconnect; " + load ).c_str( ) );

		return get< menu::GameMenu >( ).leave_map( ) && m_after_online.queue( load.c_str( ) );
	}

	void MapStart::on_frame( const frame_event_t& event ) {
		const bool        at_menu = !event.m_state->m_map[ 0 ] && !event.m_state->m_loading;
		const menu_step_t step    = m_after_online.frame( at_menu );

		if( step == menu_step_t::start )
			client( ).run_command( m_after_online.name( ) );

		if( step == menu_step_t::expired ) {
			console_print( "[p2sr] the game didn't reach its menu, so this didn't run: %s\n", m_after_online.name( ) );
			forget_start_map( );
		}
	}

	void MapStart::forget_start_map( ) {
		m_map[ 0 ] = '\0';
		game( ).challenge_at_level_init( nullptr, false );
	}

	bool MapStart::play_chamber( const char* map ) {
		// the check starts it once nothing holds the run.
		preflight::start_t start{ };
		start.m_run     = component_callback< &MapStart::start_chamber >;
		start.m_context = &client( );
		start.m_target  = map;

		return get< preflight::PreflightScreen >( ).start( start );
	}

	bool MapStart::start_chamber( const char* map, const char* ) {
		return start_map( map, true );
	}

	// -- what waits for the load --

	// every start of the map from start_map sets challenge mode again, a restart too. another map ends that.
	void MapStart::on_level_start( const level_start_event_t& event ) {
		// did start_map load a map?
		if( !m_map[ 0 ] )
			return;

		// another map: it is over.
		if( !same_map( event.m_map, m_map ) ) {
			forget_start_map( );
			return;
		}

		// the same map: set it again.
		const char* command = m_challenge ? "sv_bonus_challenge 1" : "sv_bonus_challenge 0";

		game( ).run_command( command );
	}

	// a recorded partner's session doesn't go on out of challenge mode.
	void MapStart::on_map_loaded( const map_loaded_event_t& event ) {
		recorded_partner::RecordedPartner& partner = get< recorded_partner::RecordedPartner >( );

		// is there a session to end? a full run's is never in challenge mode.
		if( !partner.session( ) || partner.full_run( ) )
			return;

		// a map from start_map gets challenge mode only at its level start.
		const bool started   = same_map( event.m_map, m_map );
		const bool challenge = started ? m_challenge : client( ).game_state( ).m_challenge_mode;

		// without challenge mode the partner goes.
		if( !challenge )
			partner.stop( );
	}
}
