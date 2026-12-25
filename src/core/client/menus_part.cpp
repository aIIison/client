#include "menus_part.h"

#include "config.h"
#include "coop_part.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_modules.h"
#include "game_part.h"
#include "os.h"
#include "run_part.h"
#include "settings_part.h"
#include "shell.h"
#include "text.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

// the leaderboards behind the menus, the main menu, and what every menu asks of the game.
namespace p2sr {

	// -- the boards --

	// the worker starts here, but asks nothing until a screen wants a board.
	void MenusPart::install_boards( ) {
		const boards::boards_sources_t sources = boards_sources( );

		// start the worker, then what shows its answers.
		const bool worker_started = m_leaderboard.install( m_client->config( ), m_client->store( ),
		                                                   m_client->user_data( ).c_str( ) );
		const bool installed      = worker_started && m_boards.install( sources );

		m_client->require( feature_t::leaderboards, installed,
		                   "leaderboards unavailable: the board worker couldn't start or no room for its frame "
		                   "listener" );

		// find out who "you" are, at the main menu or at the first level start.
		const bool asks_steam =
		    m_client->events( ).add_listener< frame_event_t >( menus_callback< &MenusPart::ask_steam_id >, m_client );

		m_client->require( asks_steam,
		                   "the boards learn your Steam ID only once a map loads: no room for their frame listener" );

		const bool hears_levels = m_client->events( ).add_listener< level_start_event_t >(
		    menus_callback< &MenusPart::take_level_steam_id >, m_client );

		m_client->require( hears_levels, "level starts go unheard: the boards don't know your Steam ID" );
	}

	boards::boards_sources_t MenusPart::boards_sources( ) {
		boards::boards_sources_t sources{ };

		// what the boards work with.
		sources.m_leaderboard = &m_leaderboard;
		sources.m_events      = &m_client->events( );
		sources.m_config      = &m_client->config( );
		sources.m_store       = &m_client->store( );
		sources.m_user_data   = m_client->user_data( ).c_str( );

		// a run's demo plays through the browser's watch flow, a video in the web browser.
		sources.m_actions.m_play          = member_callback< &Client::demos, &DemosPart::m_cm_watch, &boards::DemoWatch::play >;
		sources.m_actions.m_switch        = member_callback< &Client::demos, &DemosPart::switch_demo >;
		sources.m_actions.m_open_url      = []( void*, const char* url ) { return os::open_url( url ); };
		sources.m_actions.m_play_local_pb = member_callback< &Client::demos, &DemosPart::play_local_pb >;
		sources.m_actions.m_context       = m_client;

		// the first start imports the player's data once the game told their Steam ID.
		sources.m_first_import  = true;
		sources.m_toast         = member_callback< &Client::ui, &Ui::toast >;
		sources.m_toast_context = m_client;

		return sources;
	}

	// "you" on the boards is the account the game runs as, which it knows in the main menu.
	void MenusPart::ask_steam_id( const frame_event_t& event ) {
		// does the game know its account yet?
		const std::uint64_t steam_id = m_client->game( ).m_engine.steam_account_id( );

		if( steam_id )
			m_boards.set_steam_id( steam_id );

		// stop asking once it answered, or a map loaded: the level start tells it then.
		const bool map_loaded = event.m_state->m_map[ 0 ] != '\0';

		if( steam_id || map_loaded )
			m_client->events( ).remove_listener< frame_event_t >( menus_callback< &MenusPart::ask_steam_id >,
			                                                      m_client );
	}

	void MenusPart::take_level_steam_id( const level_start_event_t& ) {
		m_boards.set_steam_id( m_client->game( ).m_engine.local_steam_id( ) );
	}

	// -- the main menu --

	// it shows whenever the game is at its own menu, which hide_stock_menu keeps from drawing.
	void MenusPart::install_menu( ) {
		install_player_card( );

		m_client->require_ui( feature_t::main_menu, menu::MenuScreen::document,
		                      []( Client& client ) { return client.menus( ).start_menu( ); } );
	}

	bool MenusPart::start_menu( ) {
		menu::MenuScreen::sources_t sources{ };

		// what the menu works with.
		sources.m_ui      = &m_client->ui( );
		sources.m_store   = &m_client->store( );
		sources.m_config  = &m_client->config( );
		sources.m_events  = &m_client->events( );
		sources.m_actions = menu_actions( );

		// the player's standing on the boards and speedrun.com.
		sources.m_player_card = &m_player_card;

		// a friend's coop invite, kept by the coop lobby.
		sources.m_invite_card = &m_client->coop( ).m_coop_lobby.invite_card( );

		return m_menu.install( sources );
	}

	menu::menu_actions_t MenusPart::menu_actions( ) const {
		menu::menu_actions_t actions{ };
		actions.m_context = m_client;

		// the menu's entries and rows.
		actions.m_open         = menus_callback< &MenusPart::open_screen >;
		actions.m_open_chamber = menus_callback< &MenusPart::open_chamber >;
		actions.m_open_setting = menus_callback< &MenusPart::open_setting >;
		actions.m_set_mode     = member_callback< &Client::set_mode >;
		actions.m_quit         = menus_callback< &MenusPart::quit_game >;

		// the Continue card, with its WR and gap.
		actions.m_resume         = menus_callback< &MenusPart::continue_chamber >;
		actions.m_world_record   = menus_callback< &MenusPart::world_record >;
		actions.m_board_revision = boards_callback< &boards::Boards::revision >;
		actions.m_board_pending  = menus_callback< &MenusPart::world_record_pending >;

		return actions;
	}

	void MenusPart::install_workshop_page( ) {
		workshop::page_sources_t sources{ };
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_pb      = menus_callback< &MenusPart::workshop_pb >;
		sources.m_context = m_client;

		// what comes from Steam.
		using lists_t       = workshop::SteamLists;
		sources.m_tick      = menus_callback< &MenusPart::m_workshop_lists, &lists_t::tick >;
		sources.m_stop      = menus_callback< &MenusPart::m_workshop_lists, &lists_t::stop >;
		sources.m_missing   = menus_callback< &MenusPart::m_workshop_lists, &lists_t::missing >;
		sources.m_ask       = menus_callback< &MenusPart::m_workshop_lists, &lists_t::ask >;
		sources.m_subscribe = menus_callback< &MenusPart::m_workshop_lists, &lists_t::subscribe >;
		sources.m_vote      = menus_callback< &MenusPart::m_workshop_lists, &lists_t::vote >;
		sources.m_read_vote = menus_callback< &MenusPart::m_workshop_lists, &lists_t::read_vote >;

		const bool installed = m_workshop_page.install( sources );

		m_client->require( installed, "the Workshop page couldn't start: the UI refused its document or data" );

		// without them the page still shows the maps on this PC, and says that Steam can't be reached.
		const bool lists = m_workshop_lists.install( m_workshop_page, workshop::find_steam_functions( ) );
		const bool steam = os::find_module( sdk::module_files::steam_api ) != 0;

		m_client->require( lists || !steam, "the Workshop page has no lists: Steam's library lacks a function" );
	}

	// each version of a map has a PB of its own, under its whole path.
	std::int32_t MenusPart::workshop_pb( const workshop::map_t& map ) const {
		chamber_stats_t stats{ };
		const bool      played = m_client->store( ).chamber( lowercase( map.m_file ).c_str( ), workshop::category, stats );

		return played ? stats.m_pb_ticks : no_time;
	}

	void MenusPart::install_player_card( ) {
		m_client->require( m_player_card.install( player_card_sources( ) ),
		                   "player card unavailable: the UI refused its data" );
	}

	menu::player_card_sources_t MenusPart::player_card_sources( ) const {
		menu::player_card_sources_t sources{ };
		sources.m_ui        = &m_client->ui( );
		sources.m_config    = &m_client->config( );
		sources.m_events    = &m_client->events( );
		sources.m_context   = m_client;
		sources.m_user_data = m_client->user_data( ).c_str( );

		// what the boards and Steam know of the player.
		sources.m_standing         = boards_callback< &boards::Boards::standing >;
		sources.m_standing_pending = boards_callback< &boards::Boards::standing_pending >;
		sources.m_board_revision   = boards_callback< &boards::Boards::revision >;
		sources.m_steam_id         = menus_callback< &MenusPart::player_steam_id >;
		sources.m_avatar           = coop_callback< &CoopPart::m_match_lobby, &MatchLobby::medium_avatar >;

		// its rows and its button.
		sources.m_open_profile  = menus_callback< &MenusPart::open_profile >;
		sources.m_open_browser  = menus_callback< &MenusPart::open_browser >;
		sources.m_open_category = menus_callback< &MenusPart::open_fullgame_board >;
		sources.m_open_setting  = menus_callback< &MenusPart::open_setting >;

		return sources;
	}

	// the account "you" is on the boards, remembered from the last start.
	std::uint64_t MenusPart::player_steam_id( ) const {
		return std::strtoull( m_boards.profile( ), nullptr, 10 );
	}

	// false until the player's account is known.
	bool MenusPart::open_profile( ) {
		return os::open_url( m_leaderboard.profile_page( m_boards.profile( ) ).c_str( ) );
	}

	bool MenusPart::open_browser( ) {
		return open_screen( cm::CmScreen::screen_id );
	}

	bool MenusPart::open_fullgame_board( const char* category ) {
		return_to_browser( );

		return m_fullgame_menu.open_board( category );
	}

	bool MenusPart::open_screen( const char* screen ) {
		const std::string_view wanted = screen;

		// every screen but Practice starts sessions that go back to the browser.
		if( wanted != practice::PracticeScreen::screen_id )
			return_to_browser( );

		// open the one it names.
		if( wanted == settings::SettingsScreen::screen_id )
			return open_settings( );

		if( wanted == cm::CmScreen::screen_id )
			return m_cm.open( );

		if( wanted == fullgame::FullgameScreen::screen_id )
			return m_fullgame_menu.open( );

		if( wanted == practice::PracticeScreen::screen_id )
			return m_practice.open( );

		if( wanted == workshop::WorkshopScreen::screen_id )
			return m_workshop_page.open( );

		if( wanted == demos::DemosScreen::screen_id )
			return m_client->demos( ).m_demos_screen.open( );

		if( wanted == coop_lobby::CoopLobbyScreen::screen_id )
			return m_client->feature_active( feature_t::coop_lobby ) && m_client->coop( ).m_coop_lobby.open( );

		return false;
	}

	// a match of Settings' search whose row is set on another screen: that screen, for a section one has. in a map they
	// would leave it, so nothing opens there.
	bool MenusPart::open_elsewhere( const char* section ) {
		if( m_client->game_state( ).m_map[ 0 ] )
			return false;

		const std::string_view wanted = section;
		const char*            screen{ };

		if( wanted == settings::run_section )
			screen = cm::CmScreen::screen_id;
		else if( wanted == settings::fullgame_run_section )
			screen = fullgame::FullgameScreen::screen_id;
		else if( wanted == settings::savestates_section || wanted == settings::recorded_partner_section )
			screen = practice::PracticeScreen::screen_id;

		return screen && open_screen( screen );
	}

	// a Recent PBs row opens the challenge mode browser at its chamber.
	bool MenusPart::open_chamber( const char* map ) {
		const std::int32_t index = cm::map_index( map );

		return_to_browser( );

		// is it a chamber, and can the browser open?
		if( index < 0 || !m_cm.open( ) )
			return false;

		// go to its chapter, then to the chamber.
		m_cm.select_chapter( cm::chapter_of( map ) );
		m_cm.select_chamber( index );

		return true;
	}

	// a status item opens Settings at its row, as the search finds it.
	bool MenusPart::open_setting( const char* label ) {
		if( !open_settings( ) )
			return false;

		// search for the row's label.
		settings::SettingsScreen& settings = m_client->settings( ).m_settings;
		settings.set_query( label );

		// go to the first row found.
		const settings::search_result_t* first = settings.search( ).first_match( );

		if( first && settings.open_result( static_cast< std::size_t >( first->m_index ) ) )
			return true;

		// no such row: Settings stays open without the search.
		settings.end_search( );
		return true;
	}

	// Continue starts the chamber in challenge mode.
	bool MenusPart::continue_chamber( const char* map ) {
		return_to_browser( );

		return m_client->run( ).play_chamber( map );
	}

	// what the boards know, else their cache.
	bool MenusPart::world_record( const char* map, std::int32_t& ticks ) {
		cm::board_entry_t entry{ no_time, 0 };

		if( !m_boards.peek( map, entry ) )
			return false;

		ticks = entry.m_world_record_ticks;
		return true;
	}

	bool MenusPart::world_record_pending( const char* map ) const {
		return m_boards.pending( map );
	}

	// -- what every menu asks of the game --

	bool MenusPart::resume_game( ) {
		return m_client->run_command( "gameui_hide" );
	}

	// pauses as the stock scoreboard does (docs/re/frontend.md). without the takeover the stock
	// pause menu would open over the client's panel, so then the game runs on.
	bool MenusPart::pause_game( ) {
		if( !m_pause_takeover.hooked( ) )
			return false;

		return m_client->run_command( "gameui_activate" );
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

	bool MenusPart::open_settings( ) {
		return m_client->feature_active( feature_t::settings_screen ) && m_client->settings( ).m_settings.open( );
	}

	void MenusPart::play_in_run_mode( ) {
		m_client->set_mode( run_mode_t::run );
	}

	bool MenusPart::in_run_mode( ) const {
		return m_client->mode( ) == run_mode_t::run;
	}

	bool MenusPart::online_coop( ) const {
		const game_state_t& state = m_client->game_state( );

		return state.m_coop_role != coop_role_t::none && !state.m_splitscreen;
	}

	bool MenusPart::partner_offered( ) const {
		// a partner who is here plays the other robot.
		if( online_coop( ) )
			return false;

		return m_client->coop( ).m_recorded_partner.installed( ) &&
		       m_client->feature_available( feature_t::recorded_partner ) &&
		       m_client->feature( feature_t::recorded_partner ) != 0;
	}

	bool MenusPart::partner_here( ) const {
		const coop_role_t    role    = m_client->game_state( ).m_coop_role;
		const coop_partner_t partner = m_client->game( ).m_engine.coop_partner( );

		return cm::coop_partner_ready( role, partner );
	}

	void MenusPart::return_to_browser( ) {
		m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
	}
}
