#include "sample_fullgame.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace p2sr::sandbox {
	SampleFullgame::SampleFullgame( Ui& ui, Config& config ) : m_ui( ui ), m_config( config ) {
	}

	SampleFullgame::~SampleFullgame( ) {
		m_hud.remove( );
		m_registry.remove( );
		m_timer.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleFullgame::start( ) {
		// a store in a temp folder of its own.
		std::error_code error;
		const auto      path = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_fullgame_" +
		                    std::to_string( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) ) );
		std::filesystem::create_directories( path, error );

		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// a Single Player PB of 58:58.00 whose first two maps took 5:51.50
		// and 6:17.80, as a runner some way off the WR (54:54).
		attempt_t pb{ };
		std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_a1_intro1" );
		std::snprintf( pb.m_category, sizeof( pb.m_category ), "fullgame:sp" );
		pb.m_result     = attempt_result_t::finished;
		pb.m_ticks      = 212280;
		pb.m_started_at = 1;
		const split_t splits[]{ { "Container Ride", 21090 }, { "Portal Carousel", 22668 } };
		m_store.record_attempt( pb, splits, 2 );
		m_store.close( );

		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// the HUD layer is the HUD's to show in the game; here nothing else does.
		m_ui.set_hud_visible( true );
		m_registry.install( m_ui, &m_config );
		m_registry.select( hud::layout_id_t::fullgame, 0.0, false );

		if( !m_timer.install( { &m_events, &m_store, &m_config, nullptr } ) ||
		    !m_hud.install( m_ui, m_events, m_registry, m_timer ) )
			return false;

		// a run 2.32 behind after Portal Carousel, now in Portal Gun.
		m_state.m_interval_per_tick = default_interval_per_tick;
		play( "sp_a1_intro1", 100, 100 + 21150 );
		play( "sp_a1_intro2", 0, 1657 );
		std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "sp_a1_intro3" );
		m_events.dispatch( map_loaded_event_t{ m_state.m_map } );
		m_events.dispatch( level_start_event_t{ m_state.m_map, 0 } );
		m_state.m_tick = 0;

		return true;
	}

	void SampleFullgame::play( const char* map, std::int32_t from, std::int32_t to ) {
		// the map loads and the level starts.
		std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
		m_events.dispatch( map_loaded_event_t{ map } );
		m_events.dispatch( level_start_event_t{ map, from } );

		if( from > 0 )
			m_events.dispatch(
			    entity_input_event_t{ "camera_intro", "point_viewcontrol", "TeleportToView", "", from } );

		// then it is played to the end.
		m_state.m_tick = to;
		m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );
		m_events.dispatch( level_end_event_t{ map, to } );
	}

	void SampleFullgame::tick( ) {
		++m_state.m_tick;
		m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );
	}
}
