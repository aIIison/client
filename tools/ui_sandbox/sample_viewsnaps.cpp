#include "sample_viewsnaps.h"

#include "settings/row_conditions.h"
#include "text.h"

#include <cstring>
#include <chrono>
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

		// the page: a file of the player's own for Crazy Box, made from its base routes.
		const bool page = state.rfind( "page", 0 ) == 0;
		if( page ) {
			std::error_code error;
			const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
			m_user_folder         = ( std::filesystem::temp_directory_path( error ) /
                              ( "p2sr_ui_sandbox_viewsnaps_" + std::to_string( stamp ) ) )
			                    .u8string( );

			for( const viewsnaps::route_file_t& file : viewsnaps::read_route_files( m_base_folder, true ) ) {
				if( file.m_map != "sp_a3_crazy_box" )
					continue;

				std::vector< viewsnaps::snap_route_t > mine = file.m_routes;
				for( viewsnaps::snap_route_t& route : mine ) {
					route.m_name += " (mine)";
					route.m_builtin = false;
				}

				viewsnaps::write_route_file( m_user_folder, file.m_map, mine );
			}
		}

		viewsnaps::sources_t sources{ };
		sources.m_user_folder = m_user_folder.empty( ) ? nullptr : m_user_folder.c_str( );
		sources.m_events      = &m_events;
		sources.m_config      = &m_config;
		sources.m_context     = this;
		sources.m_base_folder = m_base_folder.c_str( );
		sources.m_run         = []( void*, const char* ) { return true; };
		sources.m_cvar        = []( void*, const char*, float& ) { return false; };
		sources.m_toast       = []( void* context, const char* text, bool warning ) {
            static_cast< SampleViewsnaps* >( context )->m_ui.toast( text, warning ? toast_t::warning : toast_t::info );
		};

		sources.m_where = []( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
			const auto& self = *static_cast< SampleViewsnaps* >( context );
			here.m_possible  = settings::only_in::single_player | settings::only_in::challenge_mode;
			here.m_map       = self.m_map;
			challenge        = true;
			category         = "sp_cm";
		};

		sources.m_view = []( void* context, float& pitch, float& yaw ) {
			const auto& self = *static_cast< SampleViewsnaps* >( context );
			pitch            = self.m_pitch;
			yaw              = self.m_yaw;

			return !self.m_map.empty( );
		};

		if( !m_viewsnaps.install( sources ) || !m_page.install( { &m_ui, &m_viewsnaps, nullptr, nullptr, nullptr } ) )
			return false;

		if( page ) {
			viewsnaps::page_sources_t page_sources{ };
			page_sources.m_ui          = &m_ui;
			page_sources.m_events      = &m_events;
			page_sources.m_settings    = &m_settings;
			page_sources.m_config      = &m_config;
			page_sources.m_viewsnaps   = &m_viewsnaps;
			page_sources.m_base_folder = m_base_folder.c_str( );
			page_sources.m_user_folder = m_user_folder.c_str( );
			page_sources.m_state       = &m_state;
			copy_text( m_state.m_map, m_map.c_str( ) );
			m_events.dispatch( level_start_event_t{ m_map.c_str( ), 1 } );

			if( !m_settings_page.install( page_sources ) || !m_settings_page.open( ) )
				return false;

			m_settings_page.refresh( );

			if( state == "page-revert" ) {
				for( std::size_t index = 0; index < m_settings_page.row_count( ); ++index ) {
					if( m_settings_page.rows( )[ index ].m_yours && m_settings_page.rows( )[ index ].m_first )
						return m_settings_page.ask_revert( index );
				}
			}

			return true;
		}

		// the map's load finds the route that arms there.
		if( !m_map.empty( ) )
			m_events.dispatch( level_start_event_t{ m_map.c_str( ), 1 } );

		if( state == "builtin" )
			open_named( "Crazy Box" );

		if( state == "edit" || state == "reset" ) {
			// Crazy Box's first route, then a snap recorded from straight down
			// to the shot: the edit makes the base routes the player's own.
			open_named( "Crazy Box" );
			m_page.record( );
			m_pitch = -12.375f;
			m_yaw   = 134.25f;
			m_page.record( );
		}

		if( state == "reset" )
			m_page.ask_reset( );

		if( state == "share" )
			m_page.share_panel( ).open( share::panel_mode_t::exporting );

		if( state == "record" ) {
			m_page.add( );
			m_page.record( );
		}

		if( state == "left" )
			m_page.set_panel_left( true );

		const bool shown = m_page.open( );

		if( state == "collapsed" )
			m_page.set_collapsed( true );

		return shown;
	}
}
