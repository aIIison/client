#include "sample_viewsnaps.h"

#include "callback.h"
#include "files.h"
#include "hud/share_code.h"
#include "settings/row_conditions.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::sandbox {
	SampleViewsnaps::SampleViewsnaps( Ui& ui, Config& config, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_config( config ), m_settings( settings ) {
	}

	SampleViewsnaps::~SampleViewsnaps( ) {
		m_settings_page.remove( );

		if( !m_user_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_user_folder ), error );
		}
	}

	bool SampleViewsnaps::open_named( const char* name ) {
		for( std::size_t row = 0; row < m_page.row_count( ); ++row ) {
			if( std::strcmp( m_page.rows( )[ row ].m_name, name ) == 0 )
				return m_page.open_route( row );
		}

		return false;
	}

	bool SampleViewsnaps::start( const std::string& state ) {
		// the shipped base set; the sandbox's own routes stay in memory.
		m_base_folder = ( std::filesystem::path{ __FILE__ }.parent_path( ).parent_path( ).parent_path( ) / "src" /
		                  "features" / "viewsnaps" / "base" )
		                    .u8string( );

		if( state == "menu" )
			m_map.clear( );

		if( state == "empty" )
			m_map = "sp_a1_intro1";

		// the page needs routes of the player's own.
		const bool page = state.rfind( "page", 0 ) == 0;

		if( page || state == "unread" )
			write_own_routes( );

		if( state == "page-broken" )
			write_broken_routes( );

		// the end of the map's own file is missing.
		if( state == "unread" )
			write_file( m_user_folder + "/sp_a3_crazy_box.viewsnaps.json", "{ \"version\": 3, \"routes\": [ {" );

		if( !install_viewsnaps( ) )
			return false;

		if( page )
			return show_page( state );

		// the map's load finds the route that arms there.
		if( !m_map.empty( ) )
			m_events.dispatch( level_start_event_t{ m_map.c_str( ), 1 } );

		return show_panel( state );
	}

	// the page: a file of the player's own for Crazy Box, made from its base routes.
	void SampleViewsnaps::write_own_routes( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		m_user_folder         = ( std::filesystem::temp_directory_path( error ) /
                          ( "p2sr_ui_sandbox_viewsnaps_" + std::to_string( stamp ) ) )
		                    .u8string( );

		// the base routes of Crazy Box, renamed as the player's own.
		for( const viewsnaps::route_file_t& file : viewsnaps::read_route_files( m_base_folder, true ) ) {
			if( file.m_map != "sp_a3_crazy_box" )
				continue;

			// a copy to change.
			viewsnaps::route_file_t mine = file;

			for( viewsnaps::snap_route_t& route : mine.m_routes )
				route.m_name += " (mine)";

			viewsnaps::write_route_file( m_user_folder, mine );
		}
	}

	// one from a newer client and one with a typo.
	void SampleViewsnaps::write_broken_routes( ) {
		write_file( m_user_folder + "/sp_a1_intro4.viewsnaps.json", "{ \"version\": 4, \"routes\": [ ] }" );
		write_file( m_user_folder + "/sp_a2_bts4.viewsnaps.json", "{ \"version\": 3, \"routes\": [ {" );
	}

	bool SampleViewsnaps::install_viewsnaps( ) {
		viewsnaps::sources_t sources{ };

		// the sandbox's stand-ins for the game.
		sources.m_user_folder = m_user_folder.empty( ) ? nullptr : m_user_folder.c_str( );
		sources.m_events      = &m_events;
		sources.m_config      = &m_config;
		sources.m_context     = this;
		sources.m_base_folder = m_base_folder.c_str( );
		sources.m_run         = []( void*, const char* ) { return true; };
		sources.m_cvar        = []( void*, const char*, float& ) { return false; };
		sources.m_held        = &m_held;
		sources.m_toast       = member_callback< &SampleViewsnaps::toast >;
		sources.m_where       = member_callback< &SampleViewsnaps::where >;
		sources.m_view        = member_callback< &SampleViewsnaps::view >;

		// the panel sits over them.
		return m_viewsnaps.install( sources ) && m_page.install( { &m_ui, &m_viewsnaps, nullptr, nullptr, nullptr } );
	}

	void SampleViewsnaps::toast( const char* text, bool warning ) {
		m_ui.toast( text, warning ? toast_t::warning : toast_t::info );
	}

	void SampleViewsnaps::where( settings::here_t& here, bool& challenge, std::string& category ) const {
		here.m_possible = settings::only_in::single_player | settings::only_in::challenge_mode;
		here.m_map      = m_map;
		challenge       = true;
		category        = "sp_cm";
	}

	bool SampleViewsnaps::view( float& pitch, float& yaw ) const {
		pitch = m_pitch;
		yaw   = m_yaw;

		return !m_map.empty( );
	}

	// the Viewsnaps page in Settings; page-revert asks before the player's own file is deleted.
	bool SampleViewsnaps::show_page( const std::string& state ) {
		// what the page reads.
		viewsnaps::page_sources_t sources{ };
		sources.m_ui        = &m_ui;
		sources.m_events    = &m_events;
		sources.m_settings  = &m_settings;
		sources.m_config    = &m_config;
		sources.m_viewsnaps = &m_viewsnaps;
		m_events.dispatch( level_start_event_t{ m_map.c_str( ), 1 } );

		// open it over a level that has just started.
		if( !m_settings_page.install( sources ) || !m_settings_page.open( ) )
			return false;

		m_settings_page.refresh( );

		if( state != "page-revert" )
			return true;

		// ask about the first of the player's own.
		for( std::size_t index = 0; index < m_settings_page.row_count( ); ++index ) {
			if( m_settings_page.rows( )[ index ].m_yours )
				return m_settings_page.ask_revert( index );
		}

		return true;
	}

	// the route editor's panel, in the state asked for.
	bool SampleViewsnaps::show_panel( const std::string& state ) {
		// open a route or record one first, as the state asks.
		if( state == "builtin" )
			open_named( "Crazy Box" );

		if( state == "edit" || state == "long" || state == "reset" || state == "import-own" )
			record_snap( );

		// one state at a time.
		if( state == "long" )
			m_page.rename( std::string( 47, 'W' ).c_str( ) );

		if( state == "reset" )
			m_page.ask_reset( );

		if( state == "share" )
			m_page.share_panel( ).open( share::panel_mode_t::exporting );

		if( state == "import" || state == "import-own" )
			preview_import( );

		if( state == "record" ) {
			m_page.add( );
			m_page.record( );
		}

		if( state == "left" )
			m_page.set_panel_left( true );

		// then show the panel.
		const bool shown = m_page.open( );

		if( state == "collapsed" )
			m_page.set_collapsed( true );

		return shown;
	}

	// Crazy Box's first route, then a snap recorded from straight down
	// to the shot: the edit makes the base routes the player's own.
	void SampleViewsnaps::record_snap( ) {
		open_named( "Crazy Box" );
		m_page.record( );
		m_pitch = -12.375f;
		m_yaw   = 134.25f;
		m_page.record( );
	}

	// someone's two routes for Crazy Box, pasted.
	void SampleViewsnaps::preview_import( ) {
		std::vector< viewsnaps::snap_route_t > theirs;

		for( const char* name : { "Safe route", "Fast route" } ) {
			theirs.push_back( *m_viewsnaps.map_set( ).front( ) );
			theirs.back( ).m_name = name;
			theirs.back( ).m_choice.clear( );
			theirs.back( ).m_variant.clear( );
		}

		share::SharePanel& panel = m_page.share_panel( );
		panel.open( share::panel_mode_t::importing );
		panel.load( share::encode( share::kind_t::viewsnap_routes, viewsnaps::file_version,
		                           viewsnaps::route_file_text( theirs, { } ) ) );
	}
}
