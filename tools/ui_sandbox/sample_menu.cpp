#include "sample_menu.h"

#include "clock.h"
#include "sandbox_common.h"
#include "text.h"
#include "ticks.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace p2sr::sandbox {
	namespace {
		attempt_t attempt( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t started_at ) {
			attempt_t out{ };
			copy_text( out.m_map, map );
			std::snprintf( out.m_category, sizeof( out.m_category ), "cm" );
			out.m_result     = result;
			out.m_ticks      = ticks;
			out.m_started_at = started_at;
			return out;
		}
	}

	SampleMenu::SampleMenu( Ui& ui, Config& config, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_config( config ), m_settings( settings ) {
	}

	SampleMenu::~SampleMenu( ) {
		m_menu.remove( );
		m_store.close( );
		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleMenu::start( const std::string& badge, bool invite ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) / ( "p2sr_ui_sandbox_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// a short history: Portal Carousel (1527 ticks is 25.45) and two
		// older PBs, Secret Panel and Smooth Jazz.
		const std::int64_t now = unix_time( );
		m_store.begin_session( now - 4320 );
		m_store.record_attempt( attempt( "sp_a1_intro7", attempt_result_t::finished, 880, now - 4000 ), nullptr, 0 );
		m_store.record_attempt( attempt( "sp_a1_intro7", attempt_result_t::finished, 852, now - 3900 ), nullptr, 0 );
		m_store.record_attempt( attempt( "sp_a1_intro4", attempt_result_t::finished, 1371, now - 3000 ), nullptr, 0 );
		m_store.record_attempt( attempt( "sp_a1_intro4", attempt_result_t::finished, 1359, now - 2900 ), nullptr, 0 );
		for( int index = 0; index < 6; ++index )
			m_store.record_attempt( attempt( "sp_a1_intro2", attempt_result_t::reset, 400 + 90 * index, now - 600 + 60 * index ), nullptr, 0 );
		m_store.record_attempt( attempt( "sp_a1_intro2", attempt_result_t::finished, 1548, now - 300 ), nullptr, 0 );
		m_store.record_attempt( attempt( "sp_a1_intro2", attempt_result_t::finished, 1527, now - 120 ), nullptr, 0 );

		// the store's writes land on its worker; its cache shows them once
		// it caught up (reopening would end the session).
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 5 };
		session_stats_t session{ };
		while( std::chrono::steady_clock::now( ) < deadline && ( !m_store.session( session ) || session.m_attempts < 12 ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

		menu::MenuScreen::sources_t sources{ };
		sources.m_ui                     = &m_ui;
		sources.m_store                  = &m_store;
		sources.m_config                 = &m_config;
		sources.m_events                 = &m_events;
		sources.m_actions                = { &resume, &open, &set_mode, &quit, &world_record, nullptr, nullptr, this };
		sources.m_actions.m_open_chamber = []( void* context, const char* map ) {
			char text[ 160 ];
			std::snprintf( text, sizeof( text ), "The challenge mode browser would open at %s", map );
			static_cast< SampleMenu* >( context )->m_ui.toast( text, toast_t::success );
			return true;
		};
		sources.m_actions.m_open_setting = []( void* context, const char* label ) {
			char text[ 160 ];
			std::snprintf( text, sizeof( text ), "Settings would open at %s", label );
			static_cast< SampleMenu* >( context )->m_ui.toast( text, toast_t::success );
			return true;
		};
		sources.m_invite_card = &m_invite;
		if( invite )
			sample_invite( m_invite );
		if( !m_menu.install( sources ) )
			return false;

		// the client's status items: each is a Settings row's label.
		const char* status[]{ "Auto demos", "Split triggers" };
		const bool  on[]{ true, false };
		m_menu.set_status( status, on, 2 );
		m_badge = badge;
		set_mode( this, sample_mode( badge ) );

		// what the game will do: a CM map loads (remembered for Continue),
		// then the player goes back to the menu.
		m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ 1, 0.0f, &at_menu } );

		return m_menu.showing( );
	}

	void SampleMenu::frame( float seconds ) {
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ ++m_frame, seconds, &at_menu } );
	}

	bool SampleMenu::resume( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would load %s now", map );
		static_cast< SampleMenu* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleMenu::open( void* context, const char* screen ) {
		auto* sample = static_cast< SampleMenu* >( context );
		if( std::strcmp( screen, "settings" ) != 0 )
			return false;

		// the menu stays open behind it, as in the game.
		return sample->m_settings.open( );
	}

	// the client's set_mode switches, fires mode_changed and hands out the
	// badge; so does this.
	void SampleMenu::set_mode( void* context, run_mode_t mode ) {
		auto*            sample = static_cast< SampleMenu* >( context );
		const run_mode_t before = sample->m_mode;
		sample->m_mode          = mode;
		sample->m_events.dispatch( mode_changed_event_t{ mode, before } );

		const run_mode::badge_t badge = sample_badge( sample->m_badge, mode );
		sample->m_menu.set_badge( badge );
	}

	// Portal Carousel's WR on the public boards (2026-12), 23.63.
	bool SampleMenu::world_record( void*, const char* map, std::int32_t& ticks ) {
		if( std::strcmp( map, "sp_a1_intro2" ) != 0 )
			return false;

		ticks = ticks_from_centiseconds( 2363, default_interval_per_tick );
		return true;
	}

	void SampleMenu::quit( void* context ) {
		static_cast< SampleMenu* >( context )->m_ui.toast( "The game would quit now", toast_t::warning );
	}
}
