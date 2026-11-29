#include "sample_hud.h"

#include "sandbox_common.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::sandbox {
	SampleHud::SampleHud( Ui& ui, Config& config )
	    : m_ui( ui ), m_config( config ) {
	}

	SampleHud::~SampleHud( ) {
		m_hud.remove( );
		m_timer.remove( );
		m_store.close( );
		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleHud::start( const std::string& badge ) {
		std::error_code error;
		const auto      path = std::filesystem::temp_directory_path( error ) / ( "p2sr_ui_sandbox_hud_" + std::to_string( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// a PB of 9.42 (565 ticks) with Entry at 1.97 and Button at 5.02.
		attempt_t pb{ };
		std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_a1_intro2" );
		std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
		pb.m_result     = attempt_result_t::finished;
		pb.m_ticks      = 565;
		pb.m_started_at = 1;
		const split_t splits[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
		m_store.record_attempt( pb, splits, 3 );
		m_store.close( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		hud::hud_sources_t sources{ };
		sources.m_ui     = &m_ui;
		sources.m_config = &m_config;
		sources.m_events = &m_events;
		sources.m_store  = &m_store;
		sources.m_timer  = &m_timer;
		if( !m_timer.install( { &m_events, &m_store, nullptr } ) || !m_hud.install( sources ) )
			return false;

		const run_mode::badge_t shown = sample_badge( badge, sample_mode( badge ) );
		m_hud.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );

		// a run of Portal Carousel 7.31 in, two splits done, ahead of the PB.
		std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "sp_a1_intro2" );
		m_state.m_interval_per_tick = 1.0f / 60.0f;
		m_state.m_challenge_mode    = true;
		m_state.m_demo_recording    = true;
		m_state.m_player.m_known    = true;
		m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
		m_events.dispatch( cm_timer_start_event_t{ 1000 } );
		m_timer.split( "Entry", 1115 );
		m_timer.split( "Button", 1292 );
		m_state.m_tick = 1000 + 438;
		return true;
	}

	void SampleHud::tick( ) {
		// moving forward and to the right, firing; a slow wobble so the speed changes.
		++m_frame;
		const float wobble          = static_cast< float >( std::sin( static_cast< double >( m_frame ) * 0.05 ) ) * 10.0f;
		m_state.m_player.m_velocity = { 290.0f + wobble, 87.0f, 96.0f };
		m_state.m_player.m_buttons  = button_forward | button_move_right | button_attack;
		m_events.dispatch( frame_event_t{ m_frame, 1.0f / 60.0f, &m_state } );
	}
}
