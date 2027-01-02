#include "workshop_screen.h"

#include "client.h"
#include "client_callbacks.h"
#include "coop/coop_lobby_screen.h"
#include "coop/workshop_partner.h"
#include "fullgame/fullgame.h"
#include "local_maps.h"
#include "map_download.h"
#include "map_files.h"
#include "menus/game_menu.h"
#include "run/map_start.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"

// starting a map from the Workshop page: at the menu, from the pause menu of another map, and as the next one of the list.
namespace p2sr::workshop {
	bool WorkshopScreen::play_map( const char* map ) {
		if( client( ).game_state( ).m_map[ 0 ] )
			return change_map( map );

		get< run_mode::RunMode >( ).play_in_run_mode( );

		// a download that ends now doesn't make room with it.
		get< MapDownload >( ).played( map );

		// a map for two goes to the lobby, which has Solo Co-op too.
		const bool lobby = get< LocalMaps >( ).for_two( map ) && get< coop_lobby::CoopLobbyScreen >( ).on( );
		if( lobby && get< coop_lobby::CoopLobbyScreen >( ).open( map ) )
			return true;

		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &WorkshopScreen::start_map >,
		                                                           map );
	}

	// from the pause menu of a map: in its session and mode, as Select chamber's official ones.
	bool WorkshopScreen::change_map( const char* map ) {
		if( const char* const problem = change_problem( map ) ) {
			warn( problem );
			return true;
		}

		get< MapDownload >( ).played( map );

		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &WorkshopScreen::start_next_map >,
		                                                           map );
	}

	// why the map can't start in this session; null when it can.
	const char* WorkshopScreen::change_problem( const char* map ) const {
		const bool for_two = get< LocalMaps >( ).for_two( map );

		if( !client( ).game_state( ).online_host( ) ) {
			const bool alone = client( ).game_state( ).m_coop_role == coop_role_t::none;
			return for_two && alone ? "That map is for two: start it from the main menu, where you can pick your partner" : nullptr;
		}

		if( !for_two )
			return "That map is for one player: leave the session to play it";

		// it starts for both only when the partner has it too.
		switch( get< coop::WorkshopPartner >( ).partner_has( map_number( map ) ) ) {
		case coop::partner_map_t::unknown:
			return "Asking whether your partner has that map: press Play again in a moment";
		case coop::partner_map_t::missing:
			return "Your partner doesn't have that map yet: start it from the coop lobby";
		case coop::partner_map_t::no_client:
			return "Your partner plays without this client: start that map from the coop lobby";
		default:
			return nullptr;
		}
	}

	// a map for two starts in split screen; with a partner, the coop lobby starts it.
	bool WorkshopScreen::start_map( const char* map, const char* ) {
		if( get< LocalMaps >( ).for_two( map ) )
			return get< fullgame::Timer >( ).end_run_after( get< map_start::MapStart >( ).start_solo_coop( map ) );

		return get< fullgame::Timer >( ).end_run_after( get< map_start::MapStart >( ).start_map( map, false ) );
	}

	// it stays in the mode the player is in.
	bool WorkshopScreen::start_next_map( const char* map, const char* ) {
		// the game has to run again before it can change the map.
		if( !get< menu::GameMenu >( ).resume_game( ) )
			return false;

		// with a partner the session goes on to it.
		const bool hosts   = client( ).game_state( ).online_host( );
		const bool started = hosts ? get< fullgame::Timer >( ).end_run_after( get< map_start::MapStart >( ).start_map( map, false ) )
		                           : start_map( map, nullptr );
		if( !started )
			return false;

		went_on( map );
		return true;
	}
}
