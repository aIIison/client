#include "run_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "cm_maps.h"
#include "console.h"
#include "coop_part.h"
#include "demos/demo_start.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "demos/stamp_summary.h"
#include "feature_table.h"
#include "game_maps.h"
#include "game_options/old_keys.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import_part.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "loading/resume.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "settings_part.h"
#include "shell.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

namespace p2sr {

	// challenge mode starts the way the game's challenge mode menu does.
	// without that path (p2sr_status says why), and for every other start,
	// the map loads and sv_bonus_challenge is set once it started
	// (level_started): a level load recomputes it from the match session,
	// and one left from a challenge mode run could otherwise keep it on.
	bool RunPart::start_map( const char* map, bool challenge ) {
		if( !map || ( challenge ? !find_cm_map( map ) : !find_cm_map( map ) && !find_transition_map( map ) ) )
			return false;

		// a coop map never starts in single player: only the host of
		// a coop session with its partner there starts one, and changelevel
		// keeps the partner where disconnect and the challenge mode menu's
		// path would drop them.
		const bool coop = cm::coop_map( map );
		if( coop &&
		    !cm::coop_partner_ready( m_client->game_state( ).m_coop_role, m_client->game( ).m_engine.coop_partner( ) ) )
			return false;

		// the game's own challenge mode session keeps it on by itself.
		if( !coop && challenge && m_client->game( ).m_engine.start_challenge_mode( map ) ) {
			m_start_map[ 0 ] = '\0';
			m_client->game( ).m_engine.challenge_at_level_init( nullptr, false );
			return true;
		}

		// a map command straight from a challenge mode session ends in a
		// fatal error in client.dll (seen in game); leaving the map
		// first doesn't. at the menu it does nothing.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", coop ? "changelevel" : "disconnect; map", map );
		if( !m_client->game( ).m_engine.run_command( command ) )
			return false;

		copy_text( m_start_map, map );
		m_start_challenge = challenge;

		// a coop map's end flags need it before the level spawns.
		m_client->game( ).m_engine.challenge_at_level_init( coop ? map : nullptr, challenge );
		return true;
	}

	bool RunPart::play_chamber( const char* map ) {
		return m_client->menus( ).m_preflight.start( { []( void* context, const char* target, const char* ) {
			                                              return static_cast< Client* >( context )->run( ).start_map(
			                                                  target, true );
		                                              },
		                                               m_client, map, nullptr } );
	}

	bool RunPart::request_restart( bool resume ) {
		static constexpr auto restart = []( void* context, const char*, const char* ) {
			return static_cast< Client* >( context )->run( ).m_restart.request( );
		};
		static constexpr auto resume_restart = []( void* context, const char*, const char* ) {
			auto& client = *static_cast< Client* >( context );
			return client.menus( ).resume_game( ) && client.run( ).m_restart.request( );
		};

		// nothing to restart: the restart says why, and nothing waits.
		if( m_restart.plan( ).m_kind == restart::reset_kind_t::unavailable )
			return m_restart.request( );

		return m_client->menus( ).m_preflight.start(
		    { resume ? +resume_restart : +restart, m_client, nullptr, nullptr } );
	}

	void RunPart::level_started( const char* map ) {
		m_client->coop( ).clear_session_cheats( map );
		m_client->settings( ).remember_options( );
		m_client->settings( ).restore_options( true );
		m_client->settings( ).m_cvar_rows.level_started( );

		// the client's old key settings become game binds
		// once. not on the first frame: the game runs its config,
		// which starts with unbindall, a little later (a game run saw a
		// bind made then wiped), and by a level start it surely has.
		if( !m_client->settings( ).m_old_keys_moved ) {
			m_client->settings( ).m_old_keys_moved = true;
			game_options::sources_t binds{ };
			binds.m_binding = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
			binds.m_command = member_callback< &Client::run_command >;
			binds.m_context = m_client;
			game_options::move_old_commands( binds );
			const std::size_t moved = game_options::move_old_keys( m_client->config( ), binds );
			if( moved > 0 )
				console_detail( "[p2sr] binds: %u keys of the client's old key settings are game binds now (the "
				                "Controls page lists them)\n",
				                static_cast< unsigned >( moved ) );
		}

		// Practice's Edit triggers started this map: that editor opens now.
		if( m_client->tools( ).m_edit_triggers_map[ 0 ] ) {
			const bool edit = map && std::strcmp( map, m_client->tools( ).m_edit_triggers_map ) == 0;
			m_client->tools( ).m_edit_triggers_map[ 0 ] = '\0';
			if( edit )
				m_client->tools( ).open_trigger_editor( );
		}
		if( !m_start_map[ 0 ] )
			return;

		// every start of that level, a restart too, since a level load
		// resets it; another map ends it.
		if( map && std::strcmp( map, m_start_map ) == 0 )
			m_client->game( ).m_engine.run_command( m_start_challenge ? "sv_bonus_challenge 1"
			                                                          : "sv_bonus_challenge 0" );
		else {
			m_start_map[ 0 ] = '\0';
			m_client->game( ).m_engine.challenge_at_level_init( nullptr, false );
		}
	}

	// once per map load, never during the level: the set is read from disk here.
	void RunPart::map_loaded( const char* map ) {
		// a recorded partner's session doesn't go on out of challenge mode. a
		// map started here gets it for sure only at its level start (level_started).
		const bool started = map && std::strcmp( map, m_start_map ) == 0;
		if( m_client->coop( ).m_recorded_partner.session( ) &&
		    !( started ? m_start_challenge : m_client->game_state( ).m_challenge_mode ) )
			m_client->coop( ).m_recorded_partner.stop( );

		// a cfg the player ran by hand bound imported keys again.
		m_client->imports( ).keep_imported_binds( );
		const bool coop = m_client->game_state( ).m_coop_role != coop_role_t::none;
		if( m_client->tools( ).m_triggers.load_map( m_client->user_data( ).c_str( ),
		                                            m_client->feature_active( feature_t::triggers ) ? map : nullptr,
		                                            coop, timer::cm_category ) )
			return;

		// a broken file is the player's to fix, so they hear about it.
		console_print( "[p2sr] triggers: %s\n", m_client->tools( ).m_triggers.status( ) );
		char toast[ 192 ];
		std::snprintf( toast, sizeof( toast ), "This map's split triggers couldn't be read: %s",
		               m_client->tools( ).m_triggers.status( ) );
		m_client->ui( ).toast( toast, toast_t::warning );
	}
}
