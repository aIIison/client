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
#include "shell.h"
#include "steam_details.h"
#include "steam_lists.h"
#include "workshop_run.h"

// what the Workshop page asks of the client: the maps, Steam's lists, and starting a map.
namespace p2sr::workshop {
	void WorkshopScreen::install( ) {
		install( client_sources( ) );
	}

	page_sources_t WorkshopScreen::client_sources( ) const {
		page_sources_t sources{ };
		sources.m_context = &client( );

		// downloads.
		sources.m_download      = component_callback< &MapDownload::start >;
		sources.m_cancel        = component_callback< &MapDownload::cancel >;
		sources.m_read_download = component_callback< &MapDownload::read >;

		// the maps on this PC.
		sources.m_pb        = component_callback< &WorkshopScreen::pb >;
		sources.m_find_file = component_callback< &LocalMaps::file >;
		sources.m_play      = component_callback< &WorkshopScreen::play_map >;
		sources.m_paused    = component_callback< &menu::GameMenu::over_pause >;

		// deleting them.
		sources.m_ours        = component_callback< &LocalMaps::ours >;
		sources.m_delete      = component_callback< &WorkshopScreen::delete_from_disk >;
		sources.m_open_folder = component_callback< &WorkshopScreen::open_folder >;

		// what comes from Steam.
		sources.m_tick          = component_callback< &WorkshopScreen::tick_lists >;
		sources.m_stop          = component_callback< &WorkshopScreen::stop_lists >;
		sources.m_missing       = component_callback< &SteamLists::missing >;
		sources.m_ask           = component_callback< &WorkshopScreen::ask_lists >;
		sources.m_is_subscribed = component_callback< &SteamLists::subscribed >;
		sources.m_subscribe     = component_callback< &SteamLists::subscribe >;
		sources.m_vote          = component_callback< &SteamLists::vote >;
		sources.m_read_vote     = component_callback< &SteamLists::read_vote >;
		sources.m_read_details  = component_callback< &SteamDetails::read >;

		return sources;
	}

	bool WorkshopScreen::delete_from_disk( std::uint64_t number ) {
		const game_state_t& state = client( ).game_state( );

		return !state.m_loading && map_number( state.m_map ) != number && get< LocalMaps >( ).delete_map( number );
	}

	bool WorkshopScreen::open_folder( std::uint64_t number ) const {
		return os::open_folder( get< LocalMaps >( ).folder( number ).c_str( ) );
	}

	// each version of a map has a PB of its own, under its whole path.
	std::int32_t WorkshopScreen::pb( const map_t& map ) const {
		chamber_stats_t stats{ };
		const bool      played = read_stats( store( ), map.m_file.c_str( ), stats );

		return played ? stats.m_pb_ticks : no_time;
	}

	bool WorkshopScreen::ask_lists( const request_t& request ) {
		if( request.m_page == 1 )
			get< SteamLists >( ).names( ).leave_list( );

		if( request.m_list == list_t::on_this_pc )
			return get< LocalMaps >( ).ask( request );

		// which of Steam's maps are here may have changed too.
		if( request.m_page == 1 )
			get< LocalMaps >( ).refresh( );

		return get< SteamLists >( ).ask( request );
	}

	// the maps on this PC first: they tell Steam's part which names are missing.
	void WorkshopScreen::tick_lists( float seconds ) {
		get< LocalMaps >( ).tick( );
		get< SteamLists >( ).tick( seconds );
		get< SteamDetails >( ).tick( seconds );
	}

	void WorkshopScreen::stop_lists( ) {
		get< SteamLists >( ).stop( );
		get< SteamDetails >( ).stop( );
		get< LocalMaps >( ).stop( );
	}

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
