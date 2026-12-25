#include "run_part.h"

#include "cm_maps.h"
#include "console.h"
#include "coop_part.h"
#include "feature_table.h"
#include "game_maps.h"
#include "game_options/old_keys.h"
#include "game_part.h"
#include "game_state.h"
#include "import_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "settings_part.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "workshop/map_files.h"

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

		// a single player map in a workshop folder; it has no challenge mode either.
		bool can_start_workshop( const Client& client, const char* map, bool challenge ) {
			return !challenge &&
			       workshop::map_is_here( Client::game_root( ), client.user_data( ) + "/workshop", map );
		}

		bool same_map( const char* map, const char* other ) {
			return map && std::strcmp( map, other ) == 0;
		}
	}

	// -- starting a map --

	bool RunPart::start_map( const char* map, bool challenge ) {
		// is it an official map, or a workshop map on this PC?
		if( !can_start( map, challenge ) && !can_start_workshop( *m_client, map, challenge ) )
			return false;

		EngineBridge& engine = m_client->game( ).m_engine;
		const bool    coop   = cm::coop_map( map );

		// a coop map never starts in single player.
		if( coop && !partner_ready( ) )
			return false;

		// the game's own challenge mode session keeps challenge mode on by itself.
		if( !coop && challenge && engine.start_challenge_mode( map ) ) {
			forget_start_map( );
			return true;
		}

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

		return m_client->menus( ).m_preflight.start( start );
	}

	bool RunPart::start_chamber( const char* map, const char* ) {
		return start_map( map, true );
	}

	// -- restarting --

	bool RunPart::request_restart( restart_t how ) {
		// the key again, while the level goes back to its start.
		if( m_instant_restart.busy( ) )
			return true;

		const restart::reset_kind_t kind = m_restart.plan( ).m_kind;

		// nothing to restart: the restart says why, and nothing waits.
		if( kind == restart::reset_kind_t::unavailable )
			return m_restart.request( );

		// Reload level leaves a full game run alone and says so.
		if( how == restart_t::reload && restart::resets_run( kind ) )
			return m_restart.request_reload( );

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

		return m_client->menus( ).m_preflight.start( start );
	}

	bool RunPart::restart_now( const char*, const char* ) {
		return m_restart.request_quick( );
	}

	bool RunPart::reload_now( const char*, const char* ) {
		return m_restart.request_reload( );
	}

	bool RunPart::resume_and_restart( const char*, const char* ) {
		return m_client->menus( ).resume_game( ) && m_restart.request( );
	}

	// -- a level starts --

	void RunPart::level_started( const char* map ) {
		SettingsPart& settings = m_client->settings( );

		// a clean level takes the session's cheat mark away.
		m_client->coop( ).clear_session_cheats( map );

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
		m_client->imports( ).keep_imported_binds( );

		// the map's split triggers.
		load_triggers( map );
	}

	// a recorded partner's session doesn't go on out of challenge mode.
	void RunPart::end_partner_session( const char* map ) {
		recorded_partner::RecordedPartner& partner = m_client->coop( ).m_recorded_partner;

		// is there a session to end?
		if( !partner.session( ) )
			return;

		// a map from start_map gets challenge mode only at its level start.
		const bool started   = same_map( map, m_start_map );
		const bool challenge = started ? m_start_challenge : m_client->game_state( ).m_challenge_mode;

		// without challenge mode the partner goes.
		if( !challenge )
			partner.stop( );
	}

	// reads the map's set from disk, so only here, never during the level.
	void RunPart::load_triggers( const char* map ) {
		triggers::Matcher& triggers  = m_client->tools( ).m_triggers;
		const char*        user_data = m_client->user_data( ).c_str( );

		// with the row off, no map has a set.
		const bool active = m_client->feature_active( feature_t::triggers );
		const bool coop   = m_client->game_state( ).m_coop_role != coop_role_t::none;

		// read it.
		if( triggers.load_map( user_data, active ? map : nullptr, coop, timer::cm_category ) )
			return;

		// a broken file is the player's to fix, so they hear about it.
		console_print( "[p2sr] triggers: %s\n", triggers.status( ) );

		char toast[ 192 ];
		std::snprintf( toast, sizeof( toast ), "This map's split triggers couldn't be read: %s", triggers.status( ) );
		m_client->ui( ).toast( toast, toast_t::warning );
	}
}
