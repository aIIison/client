#include "sample_viewsnaps.h"

#include "settings/row_conditions.h"

#include <cstring>
#include <filesystem>

namespace p2sr::sandbox {
	SampleViewsnaps::SampleViewsnaps( Ui& ui, Config& config )
	    : m_ui( ui ), m_config( config ) {
	}

	bool SampleViewsnaps::open_named( const char* name, bool builtin ) {
		for( std::size_t row = 0; row < m_page.row_count( ); ++row ) {
			if( std::strcmp( m_page.rows( )[ row ].m_name, name ) == 0 && m_page.rows( )[ row ].m_builtin == builtin )
				return m_page.open_route( row );
		}

		return false;
	}

	bool SampleViewsnaps::start( const std::string& state ) {
		// srconfigs' routes as the tests have them (tests/fixtures/sar_import/srconfigs).
		m_routes_file = ( std::filesystem::path{ __FILE__ }.parent_path( ).parent_path( ).parent_path( ) / "tests" / "fixtures" / "sar_import" / "srconfigs" / "srconfigs" / "viewsnap.cfg" ).u8string( );
		if( state == "menu" )
			m_map.clear( );
		if( state == "empty" )
			m_map = "sp_a1_intro1";
		if( state == "run" )
			m_mode = run_mode_t::run;

		viewsnaps::sources_t sources{ };
		sources.m_events      = &m_events;
		sources.m_config      = &m_config;
		sources.m_context     = this;
		sources.m_routes_file = m_routes_file.c_str( );
		sources.m_run         = []( void*, const char* ) { return true; };
		sources.m_cvar        = []( void*, const char*, float& ) { return false; };
		sources.m_toast       = []( void* context, const char* text, bool warning ) {
            static_cast< SampleViewsnaps* >( context )->m_ui.toast( text, warning ? toast_t::warning : toast_t::info );
		};
		sources.m_mode = []( void* context ) {
			return static_cast< SampleViewsnaps* >( context )->m_mode;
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
		if( !m_viewsnaps.install( sources ) || !m_page.install( { &m_ui, &m_viewsnaps, nullptr, nullptr } ) )
			return false;
		// the map's load finds the route that arms there.
		if( !m_map.empty( ) )
			m_events.dispatch( level_start_event_t{ m_map.c_str( ), 1 } );

		if( state == "builtin" )
			open_named( "Crazy Box", true );
		if( state == "edit" ) {
			// a copy of Crazy Box's route, then a snap recorded from straight down to the shot.
			for( std::size_t row = 0; row < m_page.row_count( ); ++row ) {
				if( std::strcmp( m_page.rows( )[ row ].m_name, "Crazy Box" ) == 0 ) {
					m_page.copy( row );
					break;
				}
			}
			m_page.record( );
			m_pitch = -12.375f;
			m_yaw   = 134.25f;
			m_page.record( );
		}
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
