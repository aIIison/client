#include "menus_part.h"

#include "config.h"
#include "coop_part.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "demos_part.h"
#include "feature_table.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "mod_loader.h"
#include "os.h"
#include "run_part.h"
#include "settings/feature_settings.h"
#include "shell.h"
#include "text.h"
#include "tools_part.h"
#include "update_check/update_check.h"
#include "version.h"

#include <string>

namespace p2sr {

	namespace {
		// in Run mode each start goes through the pre-run check, which may
		// hold it first; Practice switches the mode before, so it
		// never does.
		bool start_run( void* context, const char* map, const char* ) {
			return static_cast< Client* >( context )->run( ).start_map( map, false );
		}

		bool load_run( void* context, const char* save, const char* ) {
			char command[ 96 ];
			return fullgame::load_line( save, command, sizeof( command ) ) &&
			       static_cast< Client* >( context )->run_command( command );
		}

		bool coop_run( void* context, const char* map, const char* category ) {
			auto& client = *static_cast< Client* >( context );
			if( cm::coop_partner_ready( client.game_state( ).m_coop_role, client.game( ).m_engine.coop_partner( ) ) ) {
				if( client.coop( ).m_match_lobby.state( ).m_role == lobby_role_t::host )
					client.coop( ).m_match_lobby.host( map, lobby_mode_t::campaign );
				return client.run( ).start_map( map, false );
			}
			return client.feature_active( feature_t::coop_lobby ) && client.coop( ).m_coop_lobby.open( map, category );
		}

		bool solo_coop_run( void* context, const char* map, const char* ) {
			return static_cast< Client* >( context )->coop( ).start_solo_coop( map );
		}

		// a coop map outside a coop session starts as Solo Co-op, in
		// challenge mode when the screen's switch is on.
		// its sessions go back to it.
		bool start_practice( void* context, const char* map, bool challenge ) {
			auto& client = *static_cast< Client* >( context );
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::practice );
			client.set_mode( run_mode_t::practice );
			client.coop( ).m_recorded_partner.stop( );
			if( cm::practice_solo_coop( map, client.game_state( ).m_coop_role ) )
				return client.coop( ).start_solo_coop( map, challenge );
			return client.run( ).start_map( map, challenge );
		}
	}

	void MenusPart::install_fullgame( ) {
		// the Fullgame and Practice screens follow the menu's row too. Play
		// starts the category's run in Run mode from its start: its first map, out of
		// challenge mode, so the fullgame timer's start rule fires, or a
		// run save in the client folder's saves/, which the save redirect
		// serves; Practice switches to practice mode first. Both end the
		// fullgame run going as a reset. Continue loads the game's
		// newest save; the game's save folder is only read. Saves load out
		// of challenge mode (fullgame::load_line). A
		// coop category's map is a campaign run: the host of a session
		// with its partner there starts it at once, its online session
		// switched to the campaign first (else a coop_challenge session
		// would load it in challenge mode); without a partner the coop
		// lobby hosts the campaign on it.
		fullgame::FullgameScreen::sources_t fullgame_sources{ };
		fullgame_sources.m_ui           = &m_client->ui( );
		fullgame_sources.m_store        = &m_client->store( );
		fullgame_sources.m_config       = &m_client->config( );
		fullgame_sources.m_events       = &m_client->events( );
		m_client->run( ).m_saves_folder = folder_of( os::executable_path( ) ) + "/portal2/SAVE";
		fullgame_sources.m_saves        = m_client->run( ).m_saves_folder.c_str( );
		fullgame_sources.m_timer        = &m_client->run( ).m_fullgame;

		fullgame_sources.m_actions = {
		    []( void* context, const char* map, bool practice ) {
			    auto& client = *static_cast< Client* >( context );
			    if( practice )
				    client.set_mode( run_mode_t::practice );
			    return client.menus( ).m_preflight.start( { &start_run, context, map, nullptr } );
		    },
		    []( void* context, const char* save, bool practice ) {
			    auto& client = *static_cast< Client* >( context );
			    if( practice )
				    client.set_mode( run_mode_t::practice );
			    // Continue's save goes on with a run that is going; Play has
			    // reset it by now.
			    return client.menus( ).m_preflight.start(
			        { &load_run, context, save, nullptr,
			          client.run( ).m_fullgame.state( ) == timer::timer_state_t::running } );
		    },
		    []( void* context, const char* map, const char* category, bool practice ) {
			    auto& client = *static_cast< Client* >( context );
			    if( !practice )
				    return client.menus( ).m_preflight.start( { &coop_run, context, map, category } );
			    if( !coop_run( context, map, category ) )
				    return false;
			    client.set_mode( run_mode_t::practice );
			    return true;
		    },
		    m_client };

		fullgame_sources.m_actions.m_run_mode = &play_in_run_mode;

		// Solo Co-op: a splitscreen game of its own on the category's map.
		fullgame_sources.m_actions.m_splitscreen = []( void* context, const char* map, bool practice ) {
			auto& client = *static_cast< Client* >( context );
			if( !cm::coop_map( map ) )
				return false;
			if( practice )
				client.set_mode( run_mode_t::practice );
			return client.menus( ).m_preflight.start( { &solo_coop_run, context, map, nullptr } );
		};

		// the Board tab: speedrun.com's fullgame boards, cached in
		// the user data folder; a run's demos play through the client's
		// playback, and the screen comes back after them. The recorded
		// partner's actions come with the partner screen (RP7).
		fullgame_sources.m_user_data           = m_client->user_data( ).c_str( );
		fullgame_sources.m_user_agent          = user_agent( );
		fullgame_sources.m_game_root           = &Client::game_root;
		fullgame_sources.m_actions.m_play_demo = member_callback< &Client::demos, &DemosPart::play_demo >;
		fullgame_sources.m_actions.m_demo_ends =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::demo_ends >;
		fullgame_sources.m_actions.m_demo_tick =
		    member_callback< &Client::demos, &DemosPart::m_demo_start_engine, &demos::EngineStartFix::playback_tick >;
		fullgame_sources.m_actions.m_open_url = []( void*, const char* url ) { return os::open_url( url ); };

		// the bundled run saves; the screen keeps its own copy.
		const std::string run_saves  = Client::run_saves_folder( );
		fullgame_sources.m_run_saves = run_saves.c_str( );

		m_client->require( m_fullgame_menu.install( fullgame_sources ),
		                   "the Fullgame screen couldn't start: the UI refused its document or data" );
	}

	void MenusPart::install_practice( ) {
		practice::PracticeScreen::sources_t practice_sources{ };
		practice_sources.m_ui     = &m_client->ui( );
		practice_sources.m_config = &m_client->config( );
		practice_sources.m_events = &m_client->events( );

		practice_sources.m_actions = { &start_practice, m_client };

		// Edit triggers starts the map the same way, then opens its trigger editor.
		practice_sources.m_actions.m_edit_triggers = []( void* context, const char* map, bool challenge ) {
			auto& client = *static_cast< Client* >( context );
			copy_text( client.tools( ).m_edit_triggers_map, map );
			if( start_practice( context, map, challenge ) )
				return true;

			client.tools( ).m_edit_triggers_map[ 0 ] = '\0';
			return false;
		};

		// with a recorded partner, a session that follows its chamber changes.
		practice_sources.m_actions.m_start_partner = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::practice );
			return client.coop( ).start_partner( map );
		};
		practice_sources.m_actions.m_partner_offered = &partner_offered;

		// the card shows the run the partner would play: the Board
		// tab's chosen run, else the WR, and its partner's demo.
		practice_sources.m_actions.m_partner_run = []( void* context, const char* map, practice::partner_run_t& run ) {
			auto&              client = *static_cast< Client* >( context );
			timer::board_run_t board{ };
			run.m_player = client.coop( ).m_recorded_partner.player_robot( );
			run.m_demo   = client.coop( ).m_recorded_partner.demo( map );
			if( client.menus( ).m_boards.board_run( map, timer::comparison_t::board_run, board ) ) {
				run.m_ticks = board.m_ticks;
				copy_text( run.m_runners, board.m_label );
			}
		};
		practice_sources.m_actions.m_set_player_robot =
		    member_callback< &Client::coop, &CoopPart::m_recorded_partner,
		                     &recorded_partner::RecordedPartner::set_player_robot >;
		practice_sources.m_actions.m_retry_partner =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::retry_partner_demo >;
		practice_sources.m_actions.m_partner_revision = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.menus( ).m_boards.revision( ) + client.menus( ).m_boards.runs_revision( );
		};

		m_client->require( m_practice.install( practice_sources ),
		                   "the Practice screen couldn't start: the UI refused its document or data" );
	}
}
