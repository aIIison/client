#include "menus_part.h"

#include "config.h"
#include "coop_part.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_hud.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "run_part.h"
#include "screen_input.h"
#include "settings_part.h"
#include "shell.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr {

	namespace {
		// every screen but Practice starts sessions that go back to the browser.
		bool menu_opens( void* context, const char* screen ) {
			auto& client = *static_cast< Client* >( context );
			if( std::strcmp( screen, practice::PracticeScreen::screen_id ) != 0 )
				client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			if( std::strcmp( screen, settings::SettingsScreen::screen_id ) == 0 )
				return client.feature_active( feature_t::settings_screen ) && client.settings( ).m_settings.open( );
			if( std::strcmp( screen, cm::CmScreen::screen_id ) == 0 )
				return client.menus( ).m_cm.open( );
			if( std::strcmp( screen, fullgame::FullgameScreen::screen_id ) == 0 )
				return client.menus( ).m_fullgame_menu.open( );
			if( std::strcmp( screen, practice::PracticeScreen::screen_id ) == 0 )
				return client.menus( ).m_practice.open( );
			if( std::strcmp( screen, demos::DemosScreen::screen_id ) == 0 )
				return client.demos( ).m_demos_screen.open( );
			if( std::strcmp( screen, coop_lobby::CoopLobbyScreen::screen_id ) == 0 )
				return client.feature_active( feature_t::coop_lobby ) && client.coop( ).m_coop_lobby.open( );

			return false;
		}

		// a Recent PBs row opens the challenge mode browser at its chamber.
		bool open_chamber( void* context, const char* map ) {
			auto&              client = *static_cast< Client* >( context );
			const std::int32_t index  = cm::map_index( map );
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			if( index < 0 || !client.menus( ).m_cm.open( ) )
				return false;

			client.menus( ).m_cm.select_chapter( cm::chapter_of( map ) );
			client.menus( ).m_cm.select_chamber( index );
			return true;
		}

		// a status item opens Settings at its row, as the search finds it.
		bool open_setting( void* context, const char* label ) {
			auto& client = *static_cast< Client* >( context );
			if( !client.feature_active( feature_t::settings_screen ) || !client.settings( ).m_settings.open( ) )
				return false;

			client.settings( ).m_settings.set_query( label );
			const settings::search_result_t* first = client.settings( ).m_settings.search( ).first_match( );
			if( first && client.settings( ).m_settings.open_result( static_cast< std::size_t >( first->m_index ) ) )
				return true;

			client.settings( ).m_settings.end_search( );
			return true;
		}

		// what the main menu asks of the client, and the menu.
		bool start_menu( Client& client ) {
			menu::menu_actions_t actions{ };
			actions.m_context = &client;
			// Continue starts the chamber in challenge mode, a session whose
			// chamber list is the browser's.
			actions.m_resume = []( void* context, const char* map ) {
				auto& client = *static_cast< Client* >( context );
				client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
				return client.run( ).play_chamber( map );
			};
			actions.m_open     = &menu_opens;
			actions.m_set_mode = member_callback< &Client::set_mode >;
			actions.m_quit     = member_callback< &Client::menus, &MenusPart::quit_game >;
			// Continue's WR and gap: what the boards know, else their cache.
			actions.m_world_record = []( void* context, const char* map, std::int32_t& ticks ) {
				cm::board_entry_t entry{ no_time, 0 };
				if( !static_cast< Client* >( context )->menus( ).m_boards.peek( map, entry ) )
					return false;

				ticks = entry.m_world_record_ticks;
				return true;
			};
			actions.m_board_revision =
			    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::revision >;
			actions.m_board_pending = []( void* context, const char* map ) {
				return static_cast< Client* >( context )->menus( ).m_boards.pending( map );
			};
			actions.m_open_chamber = &open_chamber;
			actions.m_open_setting = &open_setting;

			menu::MenuScreen::sources_t sources{ };
			sources.m_ui      = &client.ui( );
			sources.m_store   = &client.store( );
			sources.m_config  = &client.config( );
			sources.m_events  = &client.events( );
			sources.m_actions = actions;
			// a friend's coop invite, kept by the coop lobby.
			sources.m_invite_card = &client.coop( ).m_coop_lobby.invite_card( );
			return client.menus( ).m_menu.install( sources );
		}

		// "you" on the boards is the Steam ID the game runs as: the signed-in
		// account from the Steam API as soon as the game initialised Steam,
		// in the main menu. the frame listener asks only until it
		// knows, or until a map loads, where the level start's local player
		// takes over for a game without the Steam API's answer.
		void steam_id_frame( void* client, const frame_event_t& event ) {
			auto&               self     = *static_cast< Client* >( client );
			const std::uint64_t steam_id = self.game( ).m_engine.steam_account_id( );
			if( steam_id )
				self.menus( ).m_boards.set_steam_id( steam_id );
			if( steam_id || event.m_state->m_map[ 0 ] )
				self.events( ).remove_listener< frame_event_t >( &steam_id_frame, client );
		}
	}

	// the boards: the leaderboard's worker starts here but asks nothing
	// until a screen wants a board (the CM browser, when it shows a
	// chamber; the menu only reads the cache). a board run's demo plays
	// through the CM browser's watch flow, a video opens in the browser.
	void MenusPart::install_boards( ) {
		boards::boards_sources_t boards_sources{ };
		boards_sources.m_leaderboard = &m_leaderboard;
		boards_sources.m_events      = &m_client->events( );
		boards_sources.m_config      = &m_client->config( );
		boards_sources.m_actions     = {
            member_callback< &Client::demos, &DemosPart::m_cm_watch, &boards::DemoWatch::play >,
            member_callback< &Client::demos, &DemosPart::switch_demo >,
            []( void*, const char* url ) { return os::open_url( url ); },
            member_callback< &Client::demos, &DemosPart::play_local_pb >, m_client };
		boards_sources.m_store     = &m_client->store( );
		boards_sources.m_user_data = m_client->user_data( ).c_str( );

		// the first start imports the player's data once the game told their
		// Steam ID, with a toast when it starts and ends.
		boards_sources.m_toast         = member_callback< &Client::ui, &Ui::toast >;
		boards_sources.m_toast_context = m_client;
		boards_sources.m_first_import  = true;

		m_client->require(
		    feature_t::leaderboards,
		    m_leaderboard.install( m_client->config( ), m_client->store( ), m_client->user_data( ).c_str( ) ) &&
		        m_boards.install( boards_sources ),
		    "leaderboards unavailable: the board worker couldn't start or no room for its frame listener" );

		m_client->require( m_client->events( ).add_listener< frame_event_t >( &steam_id_frame, m_client ),
		                   "the boards learn your Steam ID only once a map loads: no room for their frame listener" );

		m_client->require( m_client->events( ).add_listener< level_start_event_t >(
		                       []( void* client, const level_start_event_t& ) {
			                       auto& self = *static_cast< Client* >( client );
			                       self.menus( ).m_boards.set_steam_id( self.game( ).m_engine.local_steam_id( ) );
		                       },
		                       m_client ),
		                   "level starts go unheard: the boards don't know your Steam ID" );
	}

	bool MenusPart::resume_game( ) {
		return m_client->run_command( "gameui_hide" );
	}

	bool MenusPart::leave_map( ) {
		// by choice: the main menu after it, not the coop lobby.
		m_client->coop( ).m_coop_lobby.note_left( );
		return m_client->run_command( "disconnect" );
	}

	bool MenusPart::quit_game( ) {
		// the settings go first, should the game end before the shutdown runs.
		m_client->config( ).save( );
		return m_client->run_command( "quit" );
	}

	bool MenusPart::partner_offered( void* context ) {
		const auto& client = *static_cast< const Client* >( context );
		return client.coop( ).m_recorded_partner.installed( ) &&
		       client.feature_available( feature_t::recorded_partner ) &&
		       client.feature( feature_t::recorded_partner ) != 0;
	}

	void MenusPart::play_in_run_mode( void* context ) {
		static_cast< Client* >( context )->set_mode( run_mode_t::run );
	}

	void MenusPart::install_menu( ) {
		// the main menu shows whenever the game is at its own menu (#16 stops
		// the game drawing that one). what it asks of the game goes through
		// the engine bridge.
		m_client->require_ui( feature_t::main_menu, menu::MenuScreen::document, &start_menu );
	}
}
