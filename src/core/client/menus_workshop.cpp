#include "menus_part.h"

#include "challenge_mode/cm_model.h"
#include "coop_part.h"
#include "game_part.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "shell.h"
#include "text.h"
#include "user_data.h"
#include "workshop/map_files.h"
#include "workshop/map_picture.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

// workshop maps: what the Workshop page works with, and what the panel at a map's end does.
namespace p2sr {
	namespace {
		// how much the client's own workshop maps may take, in GB.
		constexpr std::int32_t  default_limit{ 5 };
		constexpr std::int32_t  largest_limit{ 100 };
		constexpr std::uint64_t gigabyte{ 1024ull * 1024 * 1024 };
	}

	// -- the page --

	void MenusPart::install_workshop_page( ) {
		install_workshop_download( );

		const bool installed = m_workshop_page.install( workshop_sources( ) );

		m_client->require( installed, "the Workshop page couldn't start: the UI refused its document or data" );
	}

	// at the first frame: the client starts before the game's modules, which tell the game's folder and hold Steam's
	// functions.
	void MenusPart::connect_workshop_page( ) {
		if( !m_workshop_page.available( ) )
			return;

		connect_workshop_maps( );

		// no map of ours, no search path: a player without one has no lookup more.
		std::error_code error;
		if( std::filesystem::exists( std::filesystem::u8path( m_client->user_data( ) ) / "workshop" / "maps", error ) )
			m_client->require( use_own_workshop_maps( ), "downloaded workshop maps can't be played: the game can't read "
			                                             "the client's data folder" );

		m_client->require( m_workshop_download.connect( workshop::find_download_functions( ) ),
		                   "workshop maps can't be downloaded: Steam's library lacks a function" );

		// without them the page still shows the maps on this PC, and says that Steam can't be reached.
		const workshop::steam_functions_t steam = workshop::find_steam_functions( );
		const bool                        lists = m_workshop_lists.install( m_workshop_page, m_workshop_here, steam );

		m_client->require( lists, "the Workshop page has no lists: Steam's library lacks a function" );

		if( lists )
			m_workshop_details.install( m_workshop_page, m_workshop_lists, steam );
	}

	void MenusPart::connect_workshop_maps( ) {
		m_workshop_here.install( m_workshop_page, Client::game_root( ) + "/portal2", m_client->user_data( ) );
		m_workshop_here.set_last_played( menus_callback< &MenusPart::workshop_last_played >, m_client );
	}

	workshop::page_sources_t MenusPart::workshop_sources( ) {
		workshop::page_sources_t sources{ };
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_context = m_client;

		// downloads.
		sources.m_download      = menus_callback< &MenusPart::m_workshop_download, &workshop::MapDownload::start >;
		sources.m_cancel        = menus_callback< &MenusPart::m_workshop_download, &workshop::MapDownload::cancel >;
		sources.m_read_download = menus_callback< &MenusPart::m_workshop_download, &workshop::MapDownload::read >;

		// the maps on this PC.
		sources.m_pb        = menus_callback< &MenusPart::workshop_pb >;
		sources.m_find_file = menus_callback< &MenusPart::m_workshop_here, &workshop::LocalMaps::file >;
		sources.m_play      = menus_callback< &MenusPart::play_workshop_map >;
		sources.m_paused    = menus_callback< &MenusPart::over_pause >;

		// deleting them.
		sources.m_ours        = menus_callback< &MenusPart::m_workshop_here, &workshop::LocalMaps::ours >;
		sources.m_delete      = menus_callback< &MenusPart::delete_workshop_map >;
		sources.m_open_folder = menus_callback< &MenusPart::open_workshop_folder >;

		// what comes from Steam.
		using lists_t           = workshop::SteamLists;
		sources.m_tick          = menus_callback< &MenusPart::tick_workshop >;
		sources.m_stop          = menus_callback< &MenusPart::stop_workshop >;
		sources.m_missing       = menus_callback< &MenusPart::m_workshop_lists, &lists_t::missing >;
		sources.m_ask           = menus_callback< &MenusPart::ask_workshop_list >;
		sources.m_is_subscribed = menus_callback< &MenusPart::m_workshop_lists, &lists_t::subscribed >;
		sources.m_subscribe     = menus_callback< &MenusPart::m_workshop_lists, &lists_t::subscribe >;
		sources.m_vote          = menus_callback< &MenusPart::m_workshop_lists, &lists_t::vote >;
		sources.m_read_vote     = menus_callback< &MenusPart::m_workshop_lists, &lists_t::read_vote >;
		sources.m_read_details  = menus_callback< &MenusPart::m_workshop_details, &workshop::SteamDetails::read >;

		return sources;
	}

	workshop::map_names_t MenusPart::workshop_names( ) const {
		using maps_t = workshop::LocalMaps;

		return { menus_callback< &MenusPart::m_workshop_here, &maps_t::name >, m_client,
		         menus_callback< &MenusPart::m_workshop_here, &maps_t::author > };
	}

	bool MenusPart::workshop_picture( const char* map, image_t& behind ) const {
		return workshop::read_picture_behind( Client::game_root( ) + "/portal2", m_client->user_data( ) + "/workshop", map,
		                                      behind );
	}

	bool MenusPart::delete_workshop_map( std::uint64_t number ) {
		const game_state_t& state = m_client->game_state( );

		return !state.m_loading && workshop::map_number( state.m_map ) != number && m_workshop_here.delete_map( number );
	}

	bool MenusPart::open_workshop_folder( std::uint64_t number ) const {
		return os::open_folder( m_workshop_here.folder( number ).c_str( ) );
	}

	// -- downloads --

	void MenusPart::install_workshop_download( ) {
		setting_info_t limit{ };
		limit.m_name        = "workshop_maps_gb";
		limit.m_owner       = "client";
		limit.m_section     = "Workshop";
		limit.m_label       = "Downloaded workshop maps (GB)";
		limit.m_description = "The ones not played for longest go first.";
		limit.m_type        = setting_type_t::integer;
		limit.m_default     = default_limit;
		limit.m_minimum     = 1;
		limit.m_maximum     = largest_limit;
		m_workshop_limit    = m_client->config( ).add( limit );

		workshop::MapDownload::sources_t sources{ };
		sources.m_events  = &m_client->events( );
		sources.m_folder  = m_client->user_data( ) + "/workshop";
		sources.m_usable  = menus_callback< &MenusPart::use_own_workshop_maps >;
		sources.m_limit   = menus_callback< &MenusPart::workshop_limit >;
		sources.m_arrived = menus_callback< &MenusPart::m_workshop_here, &workshop::LocalMaps::arrived >;
		sources.m_context = m_client;
		m_workshop_download.install( sources );
	}

	std::uint64_t MenusPart::workshop_limit( ) const {
		return static_cast< std::uint64_t >( m_client->config( ).integer( m_workshop_limit ) ) * gigabyte;
	}

	// false when the game can't open the folder: its path is too long, or has letters the game can't read.
	bool MenusPart::use_own_workshop_maps( ) {
		const std::string own = m_client->user_data( ) + "/workshop";
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( own ), error );

		const std::string folder = os::game_path( own );

		return m_client->game( ).m_engine.search_paths( ).use_workshop( folder.c_str( ) );
	}

	// each version of a map has a PB of its own, under its whole path.
	std::int32_t MenusPart::workshop_pb( const workshop::map_t& map ) const {
		chamber_stats_t stats{ };
		const bool      played = workshop::read_stats( m_client->store( ), map.m_file.c_str( ), stats );

		return played ? stats.m_pb_ticks : no_time;
	}

	std::int64_t MenusPart::workshop_last_played( const std::string& file ) const {
		chamber_stats_t stats{ };
		const bool      played = workshop::read_stats( m_client->store( ), file.c_str( ), stats );

		return played ? stats.m_last_attempt_at : 0;
	}

	bool MenusPart::ask_workshop_list( const workshop::request_t& request ) {
		if( request.m_list == workshop::list_t::on_this_pc )
			return m_workshop_here.ask( request );

		// which of Steam's maps are here may have changed too.
		if( request.m_page == 1 )
			m_workshop_here.refresh( );

		return m_workshop_lists.ask( request );
	}

	// the maps on this PC first: they tell Steam's part which names are missing.
	void MenusPart::tick_workshop( float seconds ) {
		m_workshop_here.tick( );
		m_workshop_lists.tick( seconds );
		m_workshop_details.tick( seconds );
	}

	void MenusPart::stop_workshop( ) {
		m_workshop_lists.stop( );
		m_workshop_details.stop( );
		m_workshop_here.stop( );
	}

	bool MenusPart::play_workshop_map( const char* map ) {
		if( m_client->game_state( ).m_map[ 0 ] )
			return change_workshop_map( map );

		play_in_run_mode( );

		// a download that ends now doesn't make room with it.
		m_workshop_download.played( map );

		// a map for two goes to the lobby, which has Solo Co-op too.
		const bool lobby = coop_map( map ) && m_client->feature_active( feature_t::coop_lobby );
		if( lobby && m_client->coop( ).m_coop_lobby.open( map ) )
			return true;

		return start_checked( menus_callback< &MenusPart::start_workshop_map >, map );
	}

	// from the pause menu of a map: in its session and mode, as Select chamber's official ones.
	bool MenusPart::change_workshop_map( const char* map ) {
		if( const char* const problem = change_problem( map ) ) {
			m_workshop_page.warn( problem );
			return true;
		}

		m_workshop_download.played( map );

		return start_checked( menus_callback< &MenusPart::start_next_workshop_map >, map );
	}

	// why the map can't start in this session; null when it can.
	const char* MenusPart::change_problem( const char* map ) const {
		const bool for_two = coop_map( map );

		if( !online_host( ) ) {
			const bool alone = m_client->game_state( ).m_coop_role == coop_role_t::none;
			return for_two && alone ? "That map is for two: start it from the main menu, where you can pick your partner" : nullptr;
		}

		if( !for_two )
			return "That map is for one player: leave the session to play it";

		// it starts for both only when the partner has it too.
		switch( m_client->coop( ).m_workshop_partner.partner_has( workshop::map_number( map ) ) ) {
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
	bool MenusPart::start_workshop_map( const char* map, const char* ) {
		if( coop_map( map ) )
			return end_run_after( m_client->coop( ).start_solo_coop( map ) );

		return end_run_after( m_client->run( ).start_map( map, false ) );
	}

	bool MenusPart::workshop_map_here( const char* map ) const {
		return workshop::map_is_here( Client::game_root( ), m_client->user_data( ) + "/workshop", map );
	}

	bool MenusPart::coop_map( const char* map ) const {
		return cm::coop_map( map ) || ( map && m_workshop_here.coop( map ) );
	}

	bool MenusPart::from_workshop_page( ) const {
		return m_workshop_page.played( m_client->game_state( ).m_map );
	}

	// -- the panel at a map's end --

	void MenusPart::install_workshop_finish( ) {
		workshop::finish_actions_t actions{ };
		pause_behind( actions );

		// its buttons.
		actions.m_restart   = menus_callback< &MenusPart::restart_workshop_map >;
		actions.m_leave     = menus_callback< &MenusPart::leave_workshop_map >;
		actions.m_read_next = menus_callback< &MenusPart::next_workshop_map >;
		actions.m_next      = menus_callback< &MenusPart::play_next_workshop_map >;
		actions.m_names     = workshop_names( );

		const bool installed = m_workshop_finish.install( &m_client->ui( ), &m_client->events( ), actions );

		m_client->require( installed,
		                   "the panel at a workshop map's end couldn't start: the UI refused its document or data" );
	}

	// the panel may still hold the pause.
	bool MenusPart::restart_workshop_map( ) {
		return m_client->run( ).request_restart( RunPart::restart_t::resume_and_reload );
	}

	// a map started from the page goes back to it, any other to the main menu.
	bool MenusPart::leave_workshop_map( ) {
		const bool to_page = from_workshop_page( );

		return leave_map( ) && ( !to_page || m_workshop_page.open_after_leaving( ) );
	}

	void MenusPart::next_workshop_map( workshop::next_map_t& next ) const {
		if( m_client->game_state( ).m_coop_role == coop_role_t::guest ) {
			copy_text( next.m_note, "Your host picks the next map." );
			return;
		}

		if( !from_workshop_page( ) )
			return;

		bool                         more{ };
		const workshop::map_t* const map = m_workshop_page.next( more );

		if( more )
			copy_text( next.m_note, "The list goes on: press Back and scroll down to load more maps." );

		if( !map )
			return;

		next.m_here = !map->m_file.empty( );

		if( !next.m_here )
			std::snprintf( next.m_note, sizeof( next.m_note ), "The next map isn't on this PC yet: %.120s",
			               map->m_name.c_str( ) );
		else if( online_host( ) )
			ask_partner_for_next( *map, next );
	}

	bool MenusPart::online_host( ) const {
		const game_state_t& state = m_client->game_state( );
		return state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
	}

	// it starts for both only when the partner has it too.
	void MenusPart::ask_partner_for_next( const workshop::map_t& map, workshop::next_map_t& next ) const {
		const std::uint64_t number = workshop::map_number( map.m_file.c_str( ) );
		const char*         note{ };

		switch( m_client->coop( ).m_workshop_partner.partner_has( number ) ) {
		case coop::partner_map_t::here:
			return;
		case coop::partner_map_t::unknown:
			note = "Asking whether your partner has the next map";
			break;
		case coop::partner_map_t::missing:
			note = "Press Back and play the next map from the lobby, your partner doesn't have it yet";
			break;
		case coop::partner_map_t::no_client:
			note = "Press Back and start the next map from the lobby, your partner plays without this client";
			break;
		}

		next.m_here = false;
		std::snprintf( next.m_note, sizeof( next.m_note ), "%s: %.80s", note, map.m_name.c_str( ) );
	}

	bool MenusPart::play_next_workshop_map( ) {
		bool                         more{ };
		const workshop::map_t* const map = m_workshop_page.next( more );

		return map && start_checked( menus_callback< &MenusPart::start_next_workshop_map >, map->m_file.c_str( ) );
	}

	// it stays in the mode the player is in.
	bool MenusPart::start_next_workshop_map( const char* map, const char* ) {
		// the game has to run again before it can change the map.
		if( !resume_game( ) )
			return false;

		// with a partner the session goes on to it.
		RunPart&   run     = m_client->run( );
		const bool started = online_host( ) ? end_run_after( run.start_map( map, false ) ) : start_workshop_map( map, nullptr );
		if( !started )
			return false;

		m_workshop_page.went_on( map );
		return true;
	}
}
