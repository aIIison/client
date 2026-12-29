#include "boards.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/demos_part.h"
#include "client/game_part.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "client/settings_part.h"
#include "find_or_add.h"
#include "settings/button_row.h"

#include <cstdint>

// what the boards ask of the client, and who the player is on them.
namespace p2sr::boards {
	namespace {
		constexpr const char* import_row{ "tool_board_import" };
	}

	// the worker starts here, but asks nothing until a screen wants a board.
	void Boards::install( ) {
		Leaderboard& worker  = client( ).menus( ).m_leaderboard;
		const bool   started = worker.install( config( ), store( ), client( ).user_data( ).c_str( ) );

		if( !started || !install( client_sources( ) ) ) {
			fail( "the board worker couldn't start or no room for its frame listener" );
			return;
		}

		// find out who "you" are, at the main menu or at the first level start; also while the boards are off.
		const bool asks_steam =
		    events( ).add_listener< frame_event_t >( member_callback< &Boards::ask_steam_id >, this );

		client( ).require( asks_steam,
		                   "the boards learn your Steam ID only once a map loads: no room for their frame listener" );

		const bool hears_levels =
		    events( ).add_listener< level_start_event_t >( member_callback< &Boards::take_level_steam_id >, this );

		client( ).require( hears_levels, "level starts go unheard: the boards don't know your Steam ID" );
		client( ).require( add_import_row( ), "the leaderboards' import row couldn't be added" );
	}

	// Import has a row that brings the player's own data over from the boards again.
	bool Boards::add_import_row( ) {
		const setting_info_t row =
		    settings::button_row( import_row, "Import times", "Leaderboards", "Your PBs, their history and golds." );

		settings::row_tool_t tool{ };
		tool.m_setting     = import_row;
		tool.m_labels[ 0 ] = "Import…";
		tool.m_act         = component_callback< &Boards::press_import >;

		return find_or_add( config( ), row ) != invalid_setting && client( ).settings( ).add_tool_row( tool );
	}

	void Boards::press_import( std::int32_t ) {
		import_again( );
	}

	boards_sources_t Boards::client_sources( ) const {
		boards_sources_t sources{ };

		// what the boards work with.
		sources.m_leaderboard = &client( ).menus( ).m_leaderboard;
		sources.m_events      = &events( );
		sources.m_config      = &config( );
		sources.m_store       = &store( );
		sources.m_user_data   = client( ).user_data( ).c_str( );

		// a run's demo plays through the browser's watch flow, a video in the web browser.
		sources.m_actions.m_play          = member_callback< &Client::demos, &DemosPart::m_cm_watch, &DemoWatch::play >;
		sources.m_actions.m_play_problem  = engine_callback< &EngineBridge::demo_problem >;
		sources.m_actions.m_switch        = member_callback< &Client::demos, &DemosPart::switch_demo >;
		sources.m_actions.m_play_local_pb = member_callback< &Client::demos, &DemosPart::play_local_pb >;
		sources.m_actions.m_context       = &client( );

		// the first start imports the player's data once the game told their Steam ID.
		sources.m_first_import  = true;
		sources.m_toast         = member_callback< &Client::ui, &Ui::toast >;
		sources.m_toast_context = &client( );

		return sources;
	}

	// "you" on the boards is the account the game runs as, which it knows in the main menu.
	void Boards::ask_steam_id( const frame_event_t& event ) {
		// does the game know its account yet?
		const std::uint64_t steam_id = game( ).steam_account_id( );

		if( steam_id )
			set_steam_id( steam_id );

		// stop asking once it answered, or a map loaded: the level start tells it then.
		const bool map_loaded = event.m_state->m_map[ 0 ] != '\0';

		if( steam_id || map_loaded )
			events( ).remove_listener< frame_event_t >( member_callback< &Boards::ask_steam_id >, this );
	}

	void Boards::take_level_steam_id( const level_start_event_t& ) {
		set_steam_id( game( ).local_steam_id( ) );
	}
}
