#include "sample_menu.h"

#include "clock.h"
#include "sandbox_common.h"
#include "text.h"
#include "ticks.h"

#include <chrono>
#include <cmath>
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

	// a chamber played until a new PB of pb ticks: resets part of the way
	// in, finishes slower than the old PB, then the PB at until. the
	// attempts are spread evenly from from; returns how many there were.
	std::uint32_t SampleMenu::grind( const char* map, std::int32_t pb, std::int32_t resets, std::int32_t slower,
	                                 std::int64_t from, std::int64_t until ) {
		const std::int32_t count = resets + slower + 1;
		const std::int32_t step  = count / ( slower + 1 );

		for( std::int32_t index = 0; index < count; ++index ) {
			const std::int64_t at = from + ( until - from ) * index / ( count - 1 );

			if( index == count - 1 ) {
				m_store.record_attempt( attempt( map, attempt_result_t::finished, pb, at ), nullptr, 0 );
				break;
			}

			// every few attempts a finish; the rest end somewhere in the run.
			const bool         finish = ( index + 1 ) % step == 0 && ( index + 1 ) / step <= slower;
			const double       share  = 0.25 + 0.7 * ( index * 0.618034 - std::floor( index * 0.618034 ) );
			const std::int32_t ticks = finish ? pb + 60 + 9 * ( index % 7 ) : static_cast< std::int32_t >( pb * share );
			m_store.record_attempt(
			    attempt( map, finish ? attempt_result_t::finished : attempt_result_t::reset, ticks, at ), nullptr, 0 );
		}

		return static_cast< std::uint32_t >( count );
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

	bool SampleMenu::start( const std::string& badge, bool invite, int import_offer ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );

		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// two days ago: the first PBs of Secret Panel, Smooth Jazz and Portal
		// Carousel. then this session, an hour and 20 minutes long: each of
		// the three ground until a new PB (1 h 10 min, 48 min and 2 min
		// ago), about 70 minutes of play in all.
		const std::int64_t now = unix_time( );
		m_store.record_attempt( attempt( "sp_a1_intro7", attempt_result_t::finished, 880, now - 2 * 86400 ), nullptr,
		                        0 );
		m_store.record_attempt( attempt( "sp_a1_intro4", attempt_result_t::finished, 1371, now - 2 * 86400 + 600 ),
		                        nullptr, 0 );
		m_store.record_attempt( attempt( "sp_a1_intro2", attempt_result_t::finished, 1548, now - 2 * 86400 + 1200 ),
		                        nullptr, 0 );
		m_store.begin_session( now - 4800 );
		std::uint32_t session_attempts{ };
		session_attempts += grind( "sp_a1_intro7", 852, 60, 6, now - 4800, now - 4200 );
		session_attempts += grind( "sp_a1_intro4", 1359, 70, 8, now - 4150, now - 2900 );
		session_attempts += grind( "sp_a1_intro2", 1527, 140, 12, now - 2850, now - 150 );

		// the store's writes land on its worker; its cache shows them once
		// it caught up (reopening would end the session).
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		session_stats_t session{ };
		while( std::chrono::steady_clock::now( ) < deadline &&
		       ( !m_store.session( session ) || session.m_attempts < session_attempts ) )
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

		if( import_offer ) {
			menu::import_offer_t offer;
			offer.m_sar        = import_offer == 1;
			offer.m_context    = this;
			offer.m_import_sar = []( void* context ) {
				static_cast< SampleMenu* >( context )->m_ui.toast( "The SAR setup import's review would open now",
				                                                   toast_t::success );
			};

			offer.m_import_livesplit = []( void* context ) {
				static_cast< SampleMenu* >( context )->m_ui.toast( "The system's file picker would open now",
				                                                   toast_t::success );
			};

			m_menu.offer_imports( offer );
		}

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
