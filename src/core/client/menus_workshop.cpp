#include "menus_part.h"

#include "run_part.h"
#include "text.h"
#include "workshop/map_files.h"

#include <cstdio>
#include <string>

// workshop maps: what the Workshop page works with, and what the panel at a map's end does.
namespace p2sr {
	// -- the page --

	void MenusPart::install_workshop_page( ) {
		const bool installed = m_workshop_page.install( workshop_sources( ) );

		m_client->require( installed, "the Workshop page couldn't start: the UI refused its document or data" );
	}

	// at the first frame: the client starts before the game's modules, which tell the game's folder and hold Steam's
	// functions.
	void MenusPart::connect_workshop_page( ) {
		if( !m_workshop_page.available( ) )
			return;

		connect_workshop_maps( );

		// without them the page still shows the maps on this PC, and says that Steam can't be reached.
		const bool lists = m_workshop_lists.install( m_workshop_page, m_workshop_here, workshop::find_steam_functions( ) );

		m_client->require( lists, "the Workshop page has no lists: Steam's library lacks a function" );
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

		// the maps on this PC.
		sources.m_pb        = menus_callback< &MenusPart::workshop_pb >;
		sources.m_find_file = menus_callback< &MenusPart::m_workshop_here, &workshop::LocalMaps::file >;
		sources.m_play      = menus_callback< &MenusPart::play_workshop_map >;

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

		return sources;
	}

	workshop::map_names_t MenusPart::workshop_names( ) const {
		return { menus_callback< &MenusPart::m_workshop_here, &workshop::LocalMaps::name >, m_client };
	}

	// each version of a map has a PB of its own, under its whole path.
	std::int32_t MenusPart::workshop_pb( const workshop::map_t& map ) const {
		chamber_stats_t stats{ };
		const bool      played = m_client->store( ).chamber( lowercase( map.m_file ).c_str( ), workshop::category, stats );

		return played ? stats.m_pb_ticks : no_time;
	}

	std::int64_t MenusPart::workshop_last_played( const std::string& file ) const {
		chamber_stats_t stats{ };
		const bool      played = m_client->store( ).chamber( lowercase( file ).c_str( ), workshop::category, stats );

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
	}

	void MenusPart::stop_workshop( ) {
		m_workshop_lists.stop( );
		m_workshop_here.stop( );
	}

	bool MenusPart::play_workshop_map( const char* map ) {
		play_in_run_mode( );

		return start_checked( menus_callback< &MenusPart::start_workshop_map >, map );
	}

	bool MenusPart::start_workshop_map( const char* map, const char* ) {
		return end_run_after( m_client->run( ).start_map( map, false ) );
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
	}

	bool MenusPart::play_next_workshop_map( ) {
		bool                         more{ };
		const workshop::map_t* const map = m_workshop_page.next( more );

		return map && start_checked( menus_callback< &MenusPart::start_next_workshop_map >, map->m_file.c_str( ) );
	}

	// it stays in the mode the player is in.
	bool MenusPart::start_next_workshop_map( const char* map, const char* ) {
		// the game has to run again before it can change the map.
		if( !resume_game( ) || !start_workshop_map( map, nullptr ) )
			return false;

		m_workshop_page.went_on( map );
		return true;
	}
}
