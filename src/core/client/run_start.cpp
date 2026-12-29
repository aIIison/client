#include "run_part.h"

#include "cm_maps.h"
#include "console.h"
#include "feature_table.h"
#include "game_maps.h"
#include "game_options/old_keys.h"
#include "game_part.h"
#include "game_state.h"
#include "import/sar_import.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "recorded_partner/recorded_partner.h"
#include "run/instant_restart.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "settings_part.h"
#include "text.h"
#include "tools_part.h"
#include "workshop/local_maps.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

// starting a map and restarting a run, and what happens when a map loads and its level starts.
namespace p2sr {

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

	// -- starting a map --

	bool RunPart::start_map( const char* map, bool challenge ) {
		// is it an official map, or a workshop map on this PC? those have no challenge mode either.
		if( !can_start( map, challenge ) && ( challenge || !m_client->get< workshop::LocalMaps >( ).here( map ) ) )
			return false;

		EngineBridge& engine = m_client->game( ).m_engine;
		const bool    coop   = m_client->get< workshop::LocalMaps >( ).for_two( map );

		// a coop map never starts in single player.
		if( coop && !partner_ready( ) )
			return false;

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
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", coop ? "changelevel" : "disconnect; map", map );

		if( !engine.run_command( command ) )
			return false;

		// a level load resets challenge mode, so its start sets it (keep_challenge_mode).
		copy_text( m_start_map, map );
		m_start_challenge = challenge;

		// a coop map's end flags need it before the level spawns.
		engine.challenge_at_level_init( coop ? map : nullptr, challenge );
		return true;
	}

	// only the host starts a coop map, with its partner there.
	bool RunPart::partner_ready( ) const {
		const coop_role_t    role    = m_client->game_state( ).m_coop_role;
		const coop_partner_t partner = m_client->game( ).m_engine.coop_partner( );

		return cm::coop_partner_ready( role, partner );
	}

	bool RunPart::start_solo_coop( const char* map, bool challenge ) {
		const workshop::LocalMaps& maps = m_client->get< workshop::LocalMaps >( );

		if( !map || !maps.for_two( map ) )
			return false;

		// a workshop map has no challenge mode, and its file may be gone.
		const bool official = cm::coop_map( map );
		if( !official && ( challenge || !maps.here( map ) ) )
			return false;

		const game_state_t& state = m_client->game_state( );

		// a Solo Co-op session changes its level: leaving it first loads the map and never joins it.
		if( state.m_map[ 0 ] && state.m_splitscreen )
			return m_client->menus( ).resume_game( ) && start_map( map, challenge );

		// any other session is left first, as in start_map.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "disconnect; ss_map %s", map );

		if( !m_client->run_command( command ) )
			return false;

		// challenge mode is set once the level starts, and before it spawns for the end flags.
		copy_text( m_start_map, map );
		m_start_challenge = challenge;
		m_client->game( ).m_engine.challenge_at_level_init( map, challenge );

		return true;
	}

	void RunPart::forget_start_map( ) {
		m_start_map[ 0 ] = '\0';
		m_client->game( ).m_engine.challenge_at_level_init( nullptr, false );
	}

	bool RunPart::play_chamber( const char* map ) {
		// the check starts it once nothing holds the run.
		preflight::start_t start{ };
		start.m_run     = run_callback< &RunPart::start_chamber >;
		start.m_context = m_client;
		start.m_target  = map;

		return m_client->get< preflight::PreflightScreen >( ).start( start );
	}

	bool RunPart::start_chamber( const char* map, const char* ) {
		return start_map( map, true );
	}

	// -- restarting --

	bool RunPart::request_restart( restart_t how ) {
		// the key again, while the level goes back to its start.
		if( m_client->get< instant_restart::InstantRestart >( ).busy( ) )
			return true;

		restart::Restart&           restart = m_client->get< restart::Restart >( );
		const restart::reset_kind_t kind    = restart.plan( ).m_kind;

		// nothing to restart: the restart says why, and nothing waits.
		if( kind == restart::reset_kind_t::unavailable )
			return restart.request( );

		// Reload level leaves a full game run alone and says so.
		if( how == restart_t::reload && restart::resets_run( kind ) )
			return restart.request_reload( );

		// the check restarts it once nothing holds the run.
		preflight::start_t start{ };
		start.m_context = m_client;

		switch( how ) {
		case restart_t::quick:
			start.m_run = run_callback< &RunPart::restart_now >;
			break;
		case restart_t::reload:
			start.m_run = run_callback< &RunPart::reload_now >;
			break;
		case restart_t::resume_and_reload:
			start.m_run = run_callback< &RunPart::resume_and_restart >;
			break;
		}

		return m_client->get< preflight::PreflightScreen >( ).start( start );
	}

	bool RunPart::restart_now( const char*, const char* ) {
		return m_client->get< restart::Restart >( ).request_quick( );
	}

	bool RunPart::reload_now( const char*, const char* ) {
		return m_client->get< restart::Restart >( ).request_reload( );
	}

	bool RunPart::resume_and_restart( const char*, const char* ) {
		return m_client->menus( ).resume_game( ) && m_client->get< restart::Restart >( ).request( );
	}

	// -- a level starts --

	void RunPart::level_started( const char* map ) {
		SettingsPart& settings = m_client->settings( );

		// a clean level takes the session's cheat mark away.
		m_client->get< MatchLobby >( ).clear_cheats_at( map );

		// the player's options, which the level start may have reset.
		settings.remember_options( );
		settings.restore_options( true );
		settings.m_cvar_rows.level_started( );

		// what waited for this start.
		move_old_keys_once( );
		open_awaited_editor( map );
		keep_challenge_mode( map );
	}

	// the client's old key settings become game binds, and a first start gives Restart its key. at the first frame it
	// would be too early: the game's config runs a second time a little later and starts with unbindall.
	void RunPart::move_old_keys_once( ) {
		SettingsPart& settings = m_client->settings( );

		// once per session.
		if( settings.m_old_keys_moved )
			return;

		settings.m_old_keys_moved = true;

		// how to read a bind and set one.
		game_options::sources_t binds{ };
		binds.m_context = m_client;
		binds.m_binding = engine_callback< &EngineBridge::key_binding >;
		binds.m_command = member_callback< &Client::run_command >;

		// move them.
		game_options::move_old_commands( binds );
		const std::size_t moved = game_options::move_old_keys( m_client->config( ), binds );

		// tell the player how many keys changed.
		if( moved > 0 )
			console_detail( "[p2sr] binds: %u key%s got the client's commands (the Keys & mouse page lists them)\n",
			                static_cast< unsigned >( moved ), moved == 1 ? "" : "s" );
	}

	// Practice's Edit triggers started a map: its editor opens there. any other map ends the wait.
	void RunPart::open_awaited_editor( const char* map ) {
		ToolsPart& tools = m_client->tools( );

		// is an editor waiting for its map?
		if( !tools.m_edit_triggers_map[ 0 ] )
			return;

		// it waits for one map load only.
		const bool arrived = same_map( map, tools.m_edit_triggers_map );

		tools.m_edit_triggers_map[ 0 ] = '\0';

		// this is the map: open it.
		if( arrived )
			tools.open_trigger_editor( );
	}

	// every start of the map from start_map sets challenge mode again, a restart too. another map ends that.
	void RunPart::keep_challenge_mode( const char* map ) {
		// did start_map load a map?
		if( !m_start_map[ 0 ] )
			return;

		// another map: it is over.
		if( !same_map( map, m_start_map ) ) {
			forget_start_map( );
			return;
		}

		// the same map: set it again.
		const char* command = m_start_challenge ? "sv_bonus_challenge 1" : "sv_bonus_challenge 0";

		m_client->game( ).m_engine.run_command( command );
	}

	// -- a map loads --

	void RunPart::map_loaded( const char* map ) {
		// the partner leaves when challenge mode ends.
		end_partner_session( map );

		// a cfg the player ran by hand may have bound imported keys again.
		m_client->get< sar_import::SarImport >( ).keep_imported_binds( );
	}

	// a recorded partner's session doesn't go on out of challenge mode.
	void RunPart::end_partner_session( const char* map ) {
		recorded_partner::RecordedPartner& partner = m_client->get< recorded_partner::RecordedPartner >( );

		// is there a session to end? a full run's is never in challenge mode.
		if( !partner.session( ) || partner.full_run( ) )
			return;

		// a map from start_map gets challenge mode only at its level start.
		const bool started   = same_map( map, m_start_map );
		const bool challenge = started ? m_start_challenge : m_client->game_state( ).m_challenge_mode;

		// without challenge mode the partner goes.
		if( !challenge )
			partner.stop( );
	}
}
